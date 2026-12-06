#!/usr/bin/env python3
"""宿主机单元测试的运行器：编译 + 执行 scripts/test/unit 下的纯逻辑用例。

为什么要有它：整机回归（scripts/test/test.py）要插板子、开串口，改动一个
解析分支的代价是"烧一次固件 + 人肉看串口"；而 fml_vfs / bsl_fdt / fml_at
这三处是纯逻辑，完全可以在 PC 上跑。这一段补的就是评测里"没有单元测试"那项。

设计取舍：
  · 编译器不自带 —— 仓库的 tool/ 只有 arm-none-eabi。按 HOST_CC、ziglang
    (pip install ziglang)、gcc、clang 的顺序找一个，找不到就打印 skipped 并
    返回 0（不阻塞别人构建）。
  · DTB 用仓库自带的 dtc 从 fixture.dts 现编，再 .incbin 进 .rodata，
    让 bsl_fdt.c 读到它原本就期望的 bsl_dtb_start/end —— 被测源码零改动。
  · 畸形输入单独编一个 UT_FDT_BAD 变体（截掉的 dtb 由本脚本生成）。
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

UNIT = Path(__file__).resolve().parent
ROOT = UNIT.parents[2]
OUT = ROOT / "out" / "tmp" / "unit"

INCLUDES = [
    ROOT / "bsl" / "core" / "inc",
    ROOT / "bsl" / "bus" / "inc",
    ROOT / "bsl" / "dev" / "inc",
    ROOT / "fml" / "storage" / "inc",
    ROOT / "fml" / "comm" / "inc",
    ROOT / "fml" / "core" / "inc",
    ROOT / "fml" / "hmi" / "inc",
    ROOT / "osl" / "core" / "inc",
    ROOT / "hal" / "periph" / "inc",
]

SOURCES = {
    "fml_vfs": [ROOT / "fml" / "storage" / "src" / "fml_vfs.c"],
    "fml_at": [ROOT / "fml" / "comm" / "src" / "fml_at.c"],
    "fml_log_ring": [ROOT / "fml" / "core" / "src" / "fml_log.c",
                     ROOT / "fml" / "storage" / "src" / "fml_vfs.c",
                     ROOT / "osl" / "core" / "src" / "osl_log.c"],
    "bsl_fdt": [ROOT / "bsl" / "core" / "src" / "bsl_fdt.c"],
    "fml_shell_io": [ROOT / "fml" / "comm" / "src" / "fml_shell_io.c"],
    "fml_shell_repl": [ROOT / "fml" / "comm" / "src" / "fml_shell.c",
                       ROOT / "fml" / "storage" / "src" / "fml_vfs.c"],
    "fml_shell_cmd": [ROOT / "fml" / "comm" / "src" / "fml_shell_cmd.c",
                      ROOT / "fml" / "comm" / "src" / "fml_shell_logcat.c",
                      ROOT / "fml" / "comm" / "src" / "fml_shell_io.c",
                      ROOT / "fml" / "storage" / "src" / "fml_vfs.c"],
    "fml_key": [ROOT / "fml" / "hmi" / "src" / "fml_key.c"],
    "fml_hmi": [ROOT / "fml" / "hmi" / "src" / "fml_led.c",
                ROOT / "fml" / "hmi" / "src" / "fml_beep.c",
                ROOT / "fml" / "core" / "src" / "fml_sn.c"],
    "bsl_uart": [ROOT / "bsl" / "bus" / "src" / "bsl_uart.c"],
}

# HAL 替身目录：只给 UART 组用，排在其它 -I 之前，让 "stm32f4xx_hal.h"
# 命中那份只有寄存器布局与掩码的替身，而不是 ARM 版 HAL。
SHIM = UNIT / "shim"


def find_cc() -> list[str] | None:
    env = os.environ.get("HOST_CC", "").strip()
    if env:
        return [env]
    probe = subprocess.run(
        [sys.executable, "-m", "ziglang", "version"],
        capture_output=True, text=True, check=False,
    )
    if probe.returncode == 0:
        return [sys.executable, "-m", "ziglang", "cc"]
    for name in ("gcc", "clang", "cc"):
        found = shutil.which(name)
        if found:
            return [found]
    return None


def find_dtc() -> Path | None:
    candidate = ROOT / "tool" / "build" / "win_x86_64" / "bin" / "dtc.exe"
    if candidate.exists():
        return candidate
    found = shutil.which("dtc")
    return Path(found) if found else None


def run(cmd: list[str], what: str) -> bool:
    proc = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if proc.returncode != 0:
        print(f"[失败] {what}（exit {proc.returncode}）")
        tail = (proc.stderr or proc.stdout or "").strip().splitlines()[-20:]
        for line in tail:
            print("    " + line)
        return False
    return True


def asm_source(dtb: Path) -> str:
    return (
        "    .section .rodata\n"
        "    .global bsl_dtb_start\n"
        "    .global bsl_dtb_end\n"
        "    .p2align 4\n"
        "bsl_dtb_start:\n"
        f'    .incbin "{dtb.as_posix()}"\n'
        "bsl_dtb_end:\n"
        "    .p2align 4\n"
    )


def build_variant(cc: list[str], name: str, units: list[str], defines: list[str],
                  dtb_asm: Path, exe: Path, shim: bool = False) -> bool:
    flags = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-g", "-O1"]
    if shim:
        flags += ["-I", str(SHIM)]
    for inc in INCLUDES:
        flags += ["-I", str(inc)]
    flags += defines

    sources = [str(UNIT / "ut_common.c"), str(UNIT / "ut_main.c"),
               str(UNIT / "ut_host_io.c")]
    sources += [str(UNIT / f"test_{u}.c") for u in units]
    for u in units:
        sources += [str(p) for p in SOURCES[u]]

    # dtb 走汇编器：.incbin 让 bsl_dtb_start/end 落在同一段，span 才成立
    dtb_obj = OUT / f"{name}_dtb.o"
    if not run([*cc, "-x", "assembler-with-cpp", "-c", str(dtb_asm), "-o", str(dtb_obj)],
               f"{name}: 汇编 dtb"):
        return False

    link = [*cc, *flags, *sources, str(dtb_obj), "-o", str(exe)]
    return run(link, f"{name}: 编译链接")


def main() -> int:
    OUT.mkdir(parents=True, exist_ok=True)
    dtc = find_dtc()
    cc = find_cc()
    if dtc is None:
        print("[跳过] 找不到 dtc（tool/build/win_x86_64/bin/dtc.exe）")
        return 0
    if cc is None:
        print("[跳过] 找不到宿主机 C 编译器（设 HOST_CC，或 pip install ziglang）")
        return 0

    good_dtb = OUT / "fixture.dtb"
    if not run([str(dtc), "-q", "-I", "dts", "-O", "dtb",
                "-o", str(good_dtb), str(UNIT / "fixture.dts")], "dtc 编译 fixture.dts"):
        return 1

    bad_dtb = OUT / "fixture_bad.dtb"
    blob = good_dtb.read_bytes()
    bad_dtb.write_bytes(blob[: len(blob) - 40])

    asm_good = OUT / "gen_dtb_good.S"
    asm_good.write_text(asm_source(good_dtb), encoding="utf-8")
    asm_bad = OUT / "gen_dtb_bad.S"
    asm_bad.write_text(asm_source(bad_dtb), encoding="utf-8")

    print(f"编译器：{' '.join(cc)}")
    print(f"DTB：{good_dtb}（{len(blob)} B）")

    exe = OUT / "unit_tests.exe"
    if not build_variant(cc, "good", ["fml_vfs", "fml_at", "bsl_fdt"], [], asm_good, exe):
        return 1

    print("\n== 正常输入 ==")
    proc = subprocess.run([str(exe)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    # shell 组单独编：fml_shell.c 的构造函数会往全局 vfs 表注册 3 个节点
    exe_shell = OUT / "unit_tests_shell.exe"
    if not build_variant(cc, "shell", ["fml_shell_io", "fml_shell_repl"],
                         ["-DUT_SHELL"], asm_good, exe_shell):
        return 1

    print("\n== shell ==")
    proc = subprocess.run([str(exe_shell)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_log = OUT / "unit_tests_log.exe"
    if not build_variant(cc, "log", ["fml_log_ring"], ["-DUT_LOG"],
                         asm_good, exe_log):
        return 1

    print("\n== log ring ==")
    proc = subprocess.run([str(exe_log)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_cmd = OUT / "unit_tests_cmd.exe"
    if not build_variant(cc, "cmd", ["fml_shell_cmd"], ["-DUT_CMD"],
                         asm_good, exe_cmd):
        return 1

    print("\n== shell cmd ==")
    proc = subprocess.run([str(exe_cmd)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_key = OUT / "unit_tests_key.exe"
    if not build_variant(cc, "key", ["fml_key"], ["-DUT_KEY"],
                         asm_good, exe_key):
        return 1

    print("\n== 按键状态机 ==")
    proc = subprocess.run([str(exe_key)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_hmi = OUT / "unit_tests_hmi.exe"
    if not build_variant(cc, "hmi", ["fml_hmi"], ["-DUT_HMI"],
                         asm_good, exe_hmi):
        return 1

    print("\n== LED 效果序列 + 板卡 SN ==")
    proc = subprocess.run([str(exe_hmi)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_uart = OUT / "unit_tests_uart.exe"
    if not build_variant(cc, "uart", ["bsl_uart"],
                         ["-DUT_UART", "-DBSL_UART_TXE_GUARD=8UL"],
                         asm_good, exe_uart, shim=True):
        return 1

    print("\n== UART TX 环 ==")
    proc = subprocess.run([str(exe_uart)], check=False)
    if proc.returncode != 0:
        return proc.returncode

    exe_bad = OUT / "unit_tests_bad_fdt.exe"
    if not build_variant(cc, "bad", ["bsl_fdt"], ["-DUT_FDT_BAD", "-DUT_ONLY_FDT"], asm_bad, exe_bad):
        return 1
    print("\n== 畸形输入 ==")
    proc = subprocess.run([str(exe_bad)], check=False)
    return proc.returncode


if __name__ == "__main__":
    sys.exit(main())