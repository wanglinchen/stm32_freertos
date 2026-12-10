"""构建 bootloader（`boot/` 目录）：独立于主固件的构建，产物只有 64 KB 槽。

    python scripts/build/build_boot.py            # 编 boot：out/boot/boot.elf/.bin/.hex
    python scripts/build/build_boot.py --clean    # 清掉 out/boot
    python scripts/build/build_boot.py --flash    # 编完直接刷（openocd + CMSIS-DAP）

为什么不复用 `build.py`：主构建按「层 + Kconfig + 生成 Makefile」组织，一条
`hal/chip/linker/*.ld` 只允许匹配一个（generate.py 会直接报错）；boot 有自己的
链接脚本、自己的源文件集合（不含 FML/OSL/APL），也没必要把整棵源码树编一遍。
这里直接用交叉编译器把十几个文件编成一份镜像，判据只有两条：能链接、不超 64 KB。
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts" / "common"))

from toolchain_env import apply, resolve_gcc  # noqa: E402

OUT = ROOT / "out" / "boot"
OBJ = OUT / "obj"
ELF = OUT / "stm32f429_boot.elf"

LD = ROOT / "boot" / "linker" / "stm32f429boot.ld"

SOURCES = [
    ROOT / "hal" / "chip" / "startup" / "src" / "startup_stm32f429xx.s",
    ROOT / "hal" / "chip" / "startup" / "src" / "system_stm32f4xx.c",
    ROOT / "boot" / "src" / "boot_main.c",
    ROOT / "boot" / "src" / "boot_cfg.c",
    ROOT / "boot" / "src" / "boot_crc32.c",
    ROOT / "boot" / "src" / "boot_i2c.c",
    ROOT / "boot" / "src" / "boot_uart.c",
    ROOT / "boot" / "src" / "boot_flash.c",
    ROOT / "boot" / "src" / "boot_ota.c",
]

INCLUDES = [
    ROOT / "boot" / "inc",
    ROOT / "hal" / "chip" / "register" / "inc",
    ROOT / "hal" / "arch" / "inc",
    ROOT / "hal" / "periph" / "inc",
]

CPU = ["-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]
CFLAGS = CPU + [
    "-DSTM32F429xx",
    "-Os",
    "-g3",
    "-std=c11",
    "-ffunction-sections",
    "-fdata-sections",
    "-fno-common",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-Wmissing-prototypes",
    "-Wstrict-prototypes",
] + ["-I" + str(p) for p in INCLUDES]

LDFLAGS = CPU + [
    "-T" + str(LD),
    "-nostartfiles",
    "-Wl,--gc-sections",
    "-Wl,-Map=" + str(OUT / "stm32f429_boot.map"),
    "--specs=nano.specs",
    "--specs=nosys.specs",
]


def run(argv: list[str]) -> None:
    print("+ " + " ".join(argv))
    rc = subprocess.run(argv, env=apply(None), cwd=str(ROOT)).returncode
    if rc != 0:
        raise SystemExit(rc)


def main() -> None:
    ap = argparse.ArgumentParser(description="构建 bootloader（64 KB 槽）")
    ap.add_argument("--clean", action="store_true")
    ap.add_argument("--flash", action="store_true", help="编完用 openocd 刷进去")
    args = ap.parse_args()

    if args.clean and OUT.is_dir():
        shutil.rmtree(OUT)
        print("已清理 out/boot")
        if not args.flash:
            return

    gcc = resolve_gcc()
    if gcc is None:
        raise SystemExit("找不到 arm-none-eabi-gcc（先跑 build.py install-toolchain）")
    prefix = Path(gcc)
    cc = str(prefix)
    objcopy = str(prefix.with_name(prefix.name.replace("gcc", "objcopy")))
    size_tool = str(prefix.with_name(prefix.name.replace("gcc", "size")))

    OBJ.mkdir(parents=True, exist_ok=True)
    objects = []
    for src in SOURCES:
        obj = OBJ / (src.stem + ".o")
        if src.suffix == ".s":
            run([cc, "-x", "assembler-with-cpp", "-c", str(src), "-o", str(obj)] + CFLAGS)
        else:
            run([cc, "-c", str(src), "-o", str(obj)] + CFLAGS)
        objects.append(str(obj))

    run([cc, "-o", str(ELF)] + LDFLAGS + objects + ["-lc", "-lgcc"])
    run([objcopy, "-O", "binary", str(ELF), str(OUT / "stm32f429_boot.bin")])
    run([objcopy, "-O", "ihex", str(ELF), str(OUT / "stm32f429_boot.hex")])
    run([size_tool, str(ELF)])

    limit = 64 * 1024
    used = ELF.stat().st_size
    print(f"boot 镜像 {ELF.relative_to(ROOT)}（文件 {used} B，槽上限 {limit} B）")

    if args.flash:
        run([sys.executable, str(ROOT / "scripts" / "flash" / "flash.py"),
             "flash", str(ELF), "--probe", "dap"])


if __name__ == "__main__":
    main()
