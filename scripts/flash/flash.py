"""OpenOCD 刷机/回读/GDB + STM32CubeProgrammer(`cube`) 包装。CLI：`python scripts/flash/flash.py <子命令>`。"""
from __future__ import annotations

import argparse
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path

_ROOT = Path(__file__).resolve().parents[2]
_SCRIPTS = Path(__file__).resolve().parent.parent
_PROJECT = _ROOT / "project"
for _dir in (_SCRIPTS, _PROJECT):
    if str(_dir) not in sys.path:
        sys.path.insert(0, str(_dir))

from common.toolchain_env import (  # noqa: E402
    ENV_TOOLCHAIN_PREFIX,
    ENV_TOOLCHAIN_ROOT,
    _prepend_path,
    _print_bash,
    _print_powershell,
    apply,
    download_with_retries,
    extract_zip,
    find_toolchain_root,
    host_os,
    host_toolchain_dirname,
    path_for_env,
    resolve_gcc,
    resolve_gdb,
    resolve_make,
)

ROOT = _ROOT
FLASH_ROOT = ROOT / "tool" / "flash"
CACHE = ROOT / "tool" / ".cache"
ENV_OPENOCD_ROOT = "STM32_OPENOCD_ROOT"
OPENOCD_XPACK_VERSION = "0.12.0-7"
OPENOCD_TOOL_PLATFORMS = frozenset({"win_x86_64", "linux_x86_64"})

def _print_bash_flash(env: dict[str, str]) -> None:
    _print_bash(env)
    ocd = env.get(ENV_OPENOCD_ROOT)
    if ocd:
        print(f'export {ENV_OPENOCD_ROOT}="{ocd}"')

def _print_powershell_flash(env: dict[str, str]) -> None:
    _print_powershell(env)
    ocd = env.get(ENV_OPENOCD_ROOT)
    if ocd:
        print(f'$env:{ENV_OPENOCD_ROOT}="{ocd}"')

def openocd_platform_os(platform_dir: str) -> str:
    if platform_dir == "win_x86_64":
        return "win32"
    if platform_dir == "linux_x86_64":
        return "linux"
    raise SystemExit(f"未知 OpenOCD 平台目录: {platform_dir}")

def _openocd_platform_dir_checked(platform_dir: str) -> Path:
    if platform_dir not in OPENOCD_TOOL_PLATFORMS:
        raise SystemExit(f"不支持的平台: {platform_dir}（可选: {', '.join(sorted(OPENOCD_TOOL_PLATFORMS))}）")
    return FLASH_ROOT / platform_dir / "openocd"

def openocd_install_dir(platform_dir: str) -> Path:
    """新布局的安装根：tool/flash/<平台>/openocd（与 STM32CubeProgrammer 同级）。"""
    return _openocd_platform_dir_checked(platform_dir)

def openocd_platform_dir(platform_dir: str) -> Path:
    """解析现存的 OpenOCD 根：优先新布局，兼容旧的 tool/flash/openocd/<平台>。"""
    expected = openocd_install_dir(platform_dir)
    legacy = FLASH_ROOT / "openocd" / platform_dir
    if expected.is_dir() or not legacy.is_dir():
        return expected
    return legacy

def openocd_host_dir() -> Path:
    return openocd_platform_dir(host_toolchain_dirname())

def resolve_openocd_in(root: Path) -> Path | None:
    for name in ("openocd.exe", "openocd"):
        candidate = root / "bin" / name
        if candidate.is_file():
            return candidate
    return None

def resolve_openocd() -> Path | None:
    return resolve_openocd_in(openocd_host_dir())

def openocd_scripts_dir() -> Path:
    return openocd_host_dir() / "scripts"

def find_openocd_root() -> Path | None:
    if resolve_openocd() is None:
        return None
    return openocd_host_dir()

def apply_flash(env: dict[str, str] | None = None) -> dict[str, str]:
    """在 apply 基础上追加 OpenOCD 根目录与 bin 到 PATH（刷机/GDB 用）。"""
    merged = apply(env)
    root = find_openocd_root()
    if root is None:
        return merged
    merged[ENV_OPENOCD_ROOT] = path_for_env(root)
    _prepend_path(merged, root / "bin")
    return merged

def default_firmware_elf() -> Path:
    from generate import OUT_ARTIFACT_DIR, load_info

    name = str(load_info().get("project_name", ROOT.name)).strip() or ROOT.name
    candidates = sorted(
        OUT_ARTIFACT_DIR.glob(f"{name}_*.elf"),
        key=lambda path: path.stat().st_mtime,
    )
    if candidates:
        return candidates[-1]
    return OUT_ARTIFACT_DIR / f"{name}.elf"

def openocd_program_argv(
    elf: Path,
    *,
    interface_cfg: str = "interface/stlink_swd.cfg",
    target_cfg: str = "target/stm32f4x.cfg",
    transport: str | None = None,
) -> list[str]:
    exe = resolve_openocd()
    if exe is None:
        raise SystemExit(
            "未找到 OpenOCD。请先运行: python scripts/flash/flash.py install-openocd"
        )
    scripts = openocd_scripts_dir()
    if not scripts.is_dir():
        raise SystemExit(f"OpenOCD 脚本目录不存在: {scripts}")

    elf_posix = path_for_env(elf.resolve())
    cmd = f'program "{elf_posix}" verify reset exit'

    argv = [str(exe), "-s", path_for_env(scripts), "-f", interface_cfg]
    if transport:
        argv += ["-c", f"transport select {transport}"]
    argv += ["-f", target_cfg, "-c", cmd]
    return argv

def openocd_readback_argv(
    output: Path,
    *,
    address: str = "0x08000000",
    size: str = "0x100000",
    interface_cfg: str = "interface/stlink_swd.cfg",
    target_cfg: str = "target/stm32f4x.cfg",
    transport: str | None = None,
) -> list[str]:
    """用 OpenOCD 把目标 Flash 读回成 bin；不依赖 CubeProgrammer。"""
    exe = resolve_openocd()
    if exe is None:
        raise SystemExit(
            "未找到 OpenOCD。请先运行: python scripts/flash/flash.py install-openocd"
        )
    scripts = openocd_scripts_dir()
    if not scripts.is_dir():
        raise SystemExit(f"OpenOCD 脚本目录不存在: {scripts}")

    out_posix = path_for_env(output.resolve())
    cmd = (
        f'init; reset halt; dump_image "{out_posix}" {address} {size}; '
        "reset run; shutdown"
    )

    argv = [str(exe), "-s", path_for_env(scripts), "-f", interface_cfg]
    if transport:
        argv += ["-c", f"transport select {transport}"]
    argv += ["-f", target_cfg, "-c", cmd]
    return argv


def looks_like_number(text: str) -> bool:
    """判断位置参数是地址/长度（0x… 或十进制），而不是输出文件名。"""
    s = str(text).strip().lower()
    if s.startswith("0x"):
        return bool(s[2:]) and all(ch in "0123456789abcdef" for ch in s[2:])
    return s.isdigit()

def openocd_server_argv(
    *,
    interface_cfg: str = "interface/stlink_swd.cfg",
    target_cfg: str = "target/stm32f4x.cfg",
    transport: str | None = None,
) -> list[str]:
    exe = resolve_openocd()
    if exe is None:
        raise SystemExit(
            "未找到 OpenOCD。请先运行: python scripts/flash/flash.py install-openocd"
        )
    scripts = openocd_scripts_dir()
    if not scripts.is_dir():
        raise SystemExit(f"OpenOCD 脚本目录不存在: {scripts}")
    argv = [str(exe), "-s", path_for_env(scripts), "-f", interface_cfg]
    if transport:
        argv += ["-c", f"transport select {transport}"]
    argv += ["-f", target_cfg]
    return argv

def stlink_driver_pack() -> Path:
    return openocd_host_dir() / "Drivers" / "stsw-link009_v3"

def stlink_linux_udev_pack() -> Path:
    return openocd_host_dir() / "Drivers" / "stlink_udev"

def openocd_udev_rules_src() -> Path:
    rules = openocd_host_dir() / "contrib" / "60-openocd.rules"
    if not rules.is_file():
        raise SystemExit(
            f"未找到 udev 规则: {rules}\n请先运行: python scripts/flash/flash.py install-openocd"
        )
    return rules

def program_firmware(
    elf: Path | None = None,
    *,
    interface_cfg: str = "interface/stlink_swd.cfg",
    target_cfg: str = "target/stm32f4x.cfg",
    transport: str | None = None,
) -> None:
    target = default_firmware_elf() if elf is None else elf
    if not target.is_file():
        raise SystemExit(f"固件不存在: {target}（请先 python scripts/build/build.py build）")
    argv = openocd_program_argv(
        target, interface_cfg=interface_cfg, target_cfg=target_cfg, transport=transport
    )
    print("刷写:", " ".join(argv))
    result = subprocess.run(argv, check=False, env=apply_flash())
    if result.returncode != 0:
        raise SystemExit(result.returncode)

def run_openocd_server(
    *,
    interface_cfg: str = "interface/stlink_swd.cfg",
    target_cfg: str = "target/stm32f4x.cfg",
    transport: str | None = None,
) -> None:
    argv = openocd_server_argv(
        interface_cfg=interface_cfg, target_cfg=target_cfg, transport=transport
    )
    gdb = resolve_gdb()
    elf = default_firmware_elf()
    print("GDB 服务器:", " ".join(argv))
    print("默认端口: GDB 3333，telnet 4444")
    if gdb is not None and elf.is_file():
        print(f"另一终端: {path_for_env(gdb)} {path_for_env(elf)}")
        print("  (gdb) target extended-remote :3333")
        print("  (gdb) monitor reset halt")
    result = subprocess.run(argv, check=False, env=apply_flash())
    if result.returncode != 0:
        raise SystemExit(result.returncode)

def win_disable_case_sensitive_tree(root: Path) -> None:
    """将 root 及子目录的「目录区分大小写」设为关闭（dpinst 会小写化路径段）。"""
    if host_os() != "win32" or not root.is_dir():
        return
    dirs = sorted(
        (p for p in root.rglob("*") if p.is_dir()),
        key=lambda p: len(p.parts),
        reverse=True,
    )
    targets = [root, *dirs]
    fsutil = shutil.which("fsutil") or "fsutil"
    for directory in targets:
        subprocess.run(
            [fsutil, "file", "setCaseSensitiveInfo", path_for_env(directory), "disable"],
            check=False,
            capture_output=True,
        )

def win_run_elevated_dpinst(pack: Path) -> int:
    pack_win = path_for_env(pack)
    dpinst_win = path_for_env(pack / "dpinst_amd64.exe")
    with tempfile.NamedTemporaryFile(
        mode="w",
        suffix=".bat",
        delete=False,
        encoding="utf-8",
        newline="\r\n",
    ) as bat:
        bat.write(f'@echo off\r\ncd /d "{pack_win}"\r\n')
        bat.write(f'"{dpinst_win}" /SW /PATH "{pack_win}" /LM\r\n')
        bat.write("exit /b %ERRORLEVEL%\r\n")
        bat_path = bat.name
    try:
        ps = (
            f"$p = Start-Process -FilePath '{bat_path}' -Wait -PassThru -Verb RunAs; "
            f"exit $p.ExitCode"
        )
        result = subprocess.run(
            ["powershell", "-NoProfile", "-Command", ps],
            check=False,
        )
        return int(result.returncode)
    finally:
        Path(bat_path).unlink(missing_ok=True)

def install_stlink_driver_linux() -> None:
    openocd_udev_rules_src()
    pack = stlink_linux_udev_pack()
    script = pack / "install_udev.sh"
    if not script.is_file():
        raise SystemExit(
            f"未找到 Linux ST-Link 安装脚本: {script}\n"
            "请确认仓库含 tool/flash/<平台>/openocd/Drivers/stlink_udev/"
        )
    print(f"安装 ST-Link / OpenOCD udev 规则（需 sudo）: {script}")
    result = subprocess.run(["bash", str(script)], check=False)
    if result.returncode != 0:
        raise SystemExit(
            f"udev 安装返回 {result.returncode}；可手动: sudo bash {script}"
        )

def install_stlink_driver() -> None:
    if host_os() == "linux":
        install_stlink_driver_linux()
        return
    if host_os() != "win32":
        raise SystemExit("install-stlink-driver 仅支持 Windows 与 Linux")
    host_root = openocd_host_dir()
    win_disable_case_sensitive_tree(host_root)
    pack = stlink_driver_pack()
    if not (pack / "dpinst_amd64.exe").is_file():
        raise SystemExit(
            f"未找到 ST-Link 驱动包: {pack}\n"
            "请将 Drivers/stsw-link009_v3 放到 tool/flash/<平台>/openocd/Drivers/ 下"
        )
    print(f"安装 ST-Link 驱动（WinUSB）: {pack}")
    print("若弹出 UAC，请确认管理员安装。")
    code = win_run_elevated_dpinst(pack)
    if code != 0:
        raise SystemExit(
            f"驱动安装返回 {code}；请在 {pack} 以管理员运行 "
            f"dpinst_amd64.exe /SW /PATH . /LM，或查看 C:\\Windows\\DPINST.LOG"
        )

def openocd_package_name_for(platform_dir: str) -> str:
    if openocd_platform_os(platform_dir) == "win32":
        return f"xpack-openocd-{OPENOCD_XPACK_VERSION}-win32-x64"
    arch = "arm64" if platform_dir == "linux_aarch64" else "x64"
    return f"xpack-openocd-{OPENOCD_XPACK_VERSION}-linux-{arch}"

def openocd_archive_path_for(platform_dir: str) -> Path:
    pkg = openocd_package_name_for(platform_dir)
    ext = ".zip" if openocd_platform_os(platform_dir) == "win32" else ".tar.gz"
    return CACHE / f"{pkg}{ext}"

def openocd_download_url_for(platform_dir: str) -> str:
    pkg = openocd_package_name_for(platform_dir)
    ext = ".zip" if openocd_platform_os(platform_dir) == "win32" else ".tar.gz"
    return (
        f"https://github.com/xpack-dev-tools/openocd-xpack/releases/download/"
        f"v{OPENOCD_XPACK_VERSION}/{pkg}{ext}"
    )

def extract_openocd_archive(archive: Path, dest_dir: Path) -> None:
    dest_dir.mkdir(parents=True, exist_ok=True)
    if archive.suffix.lower() == ".zip":
        extract_zip(archive, dest_dir)
        return
    with tarfile.open(archive, "r:gz") as tar:
        tar.extractall(path=dest_dir)

def openocd_extracted_root(staging: Path) -> Path:
    children = [p for p in staging.iterdir() if p.name != ".gitkeep"]
    if len(children) == 1 and children[0].is_dir():
        return children[0]
    if (staging / "bin").is_dir():
        return staging
    raise SystemExit(f"无法识别 OpenOCD 解压布局: {staging}")

def merge_openocd_tree(extracted: Path, dest: Path) -> None:
    """把 xPack 包里的 OpenOCD 部件并进 tool/flash/<平台>/openocd。

    只搬 OpenOCD 自身：bin 下的可执行与运行期 DLL/SO、openocd/ 脚本树（scripts/contrib/…）、
    Linux 的 libexec（二进制靠 `$ORIGIN/../libexec` 找 libusb/libftdi）。
    仓库自带的 Drivers/（stsw-link009_v3、stlink_udev、jlink_*）不在包里，不会被覆盖或删除。
    """
    dest.mkdir(parents=True, exist_ok=True)

    bin_dst = dest / "bin"
    bin_dst.mkdir(parents=True, exist_ok=True)
    src_bin = extracted / "bin"
    if src_bin.is_dir():
        for item in src_bin.iterdir():
            if not item.is_file():
                continue
            if item.name in ("openocd", "openocd.exe") or ".so" in item.name or item.suffix.lower() == ".dll":
                shutil.copy2(item, bin_dst / item.name)

    src_tree = extracted / "openocd"
    if src_tree.is_dir():
        for item in src_tree.iterdir():
            target = dest / item.name
            if item.is_dir():
                shutil.copytree(item, target, dirs_exist_ok=True)
            elif item.is_file():
                shutil.copy2(item, target)

    # 上游两份原版接口脚本已在本仓库删除，重新解包时不要让它们复活
    for obsolete in ("jlink.cfg", "stlink.cfg"):
        (dest / "scripts" / "interface" / obsolete).unlink(missing_ok=True)

    src_libexec = extracted / "libexec"
    if src_libexec.is_dir():
        libexec_dst = dest / "libexec"
        libexec_dst.mkdir(parents=True, exist_ok=True)
        for item in src_libexec.iterdir():
            if item.is_file():
                shutil.copy2(item, libexec_dst / item.name)

    readme = extracted / "README.md"
    if readme.is_file():
        shutil.copy2(readme, dest / "README.md")
    src_distro = extracted / "distro-info"
    if src_distro.is_dir():
        shutil.copytree(src_distro, dest / "distro-info", dirs_exist_ok=True)

def install_openocd(platform_dir: str | None = None) -> None:
    target = platform_dir or host_toolchain_dirname()
    dest = openocd_install_dir(target)
    existing = resolve_openocd_in(dest)
    if existing is not None:
        print(f"OpenOCD 已存在 ({target}): {existing}")
        if openocd_platform_os(target) == host_os():
            result = subprocess.run(
                [str(existing), "--version"],
                check=True,
                capture_output=True,
                text=True,
            )
            print(result.stdout.splitlines()[0] if result.stdout else result.stderr.splitlines()[0])
        return

    archive = openocd_archive_path_for(target)
    if not archive.is_file() or archive.stat().st_size < 100_000:
        print(f"下载 OpenOCD xPack {OPENOCD_XPACK_VERSION} ({target}) …")
        download_with_retries((openocd_download_url_for(target),), archive)

    staging = CACHE / f"_openocd_extract_{target}"
    if staging.exists():
        shutil.rmtree(staging)
    staging.mkdir(parents=True)
    print(f"解压到 {staging} …")
    extract_openocd_archive(archive, staging)
    extracted = openocd_extracted_root(staging)
    bin_name = "openocd.exe" if openocd_platform_os(target) == "win32" else "openocd"
    if (extracted / "bin" / bin_name).is_file() is False:
        raise SystemExit(f"解压后未找到 openocd 可执行文件: {extracted / 'bin'}")
    merge_openocd_tree(extracted, dest)
    shutil.rmtree(staging, ignore_errors=True)
    exe = resolve_openocd_in(dest)
    if exe is None:
        raise SystemExit(f"安装失败: {dest / 'bin'}")
    print(f"OpenOCD 已安装到 {dest}")
    if openocd_platform_os(target) == host_os():
        subprocess.run([str(exe), "--version"], check=True)
    else:
        print(f"（{target} 为 {openocd_platform_os(target)} 包，请在对应系统/WSL 下使用 {exe.name}）")

def set_buildenv_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="导出刷机/GDB 用环境（工具链 + OpenOCD）。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
目录约定:
  Linux x86_64:  tool/build/linux_x86_64/bin/arm-none-eabi-gcc
  Windows x86_64: tool/build/win_x86_64/bin/arm-none-eabi-gcc(.exe)
  Windows 本机 make: tool/build/win_x86_64/bin/make.exe（python scripts/flash/flash.py install-toolchain --make-only）
  OpenOCD: tool/flash/<host>/openocd/bin/openocd[.exe]

环境变量:
  STM32_TOOLCHAIN_ROOT    工具链根目录
  STM32_TOOLCHAIN_PREFIX  bin/arm-none-eabi- 前缀（供脚本使用）
  STM32_OPENOCD_ROOT      OpenOCD 安装根（已 install-openocd 时）
  PATH                    前置工具链与 OpenOCD bin

示例:
  eval "$(python3 scripts/flash/flash.py set-buildenv --print bash)"
  python3 scripts/flash/flash.py set-buildenv --print powershell | Invoke-Expression
  python3 scripts/build/build.py build            # 编译时会自动 apply 相同变量
""",
    )
    parser.add_argument(
        "--print",
        choices=("bash", "powershell", "json"),
        help="输出可 eval 的 shell 设置或 JSON",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="检查工具链；Windows 另需 tool/build/win_x86_64/bin/make.exe",
    )
    args = parser.parse_args([] if argv is None else argv)

    root = find_toolchain_root()
    if args.check:
        if root is None:
            print(
                f"未找到 {host_toolchain_dirname()} 下的 arm-none-eabi-gcc",
                file=sys.stderr,
            )
            raise SystemExit(1)
        if host_os() == "win32":
            win_bin = (root / "bin") if root else None
            missing = []
            if resolve_make() is None:
                missing.append("make.exe")
            if win_bin is not None and not (win_bin / "sh.exe").is_file():
                missing.append("sh.exe")
            if missing:
                print(
                    f"缺少 tool/build/win_x86_64/bin/{'、'.join(missing)}。"
                    '请运行: python scripts/build/build.py install-toolchain --make-only --from "<Git>\\usr\\bin"',
                    file=sys.stderr,
                )
                raise SystemExit(1)
        print(root)
        return

    env = apply_flash()
    if args.print == "json":
        payload = {
            "host": host_os(),
            "toolchain_dir": host_toolchain_dirname(),
            ENV_TOOLCHAIN_ROOT: env.get(ENV_TOOLCHAIN_ROOT),
            ENV_TOOLCHAIN_PREFIX: env.get(ENV_TOOLCHAIN_PREFIX),
            ENV_OPENOCD_ROOT: env.get(ENV_OPENOCD_ROOT),
        }
        print(json.dumps(payload, indent=2))
        return
    if args.print == "powershell":
        _print_powershell_flash(env)
        return
    if args.print == "bash":
        _print_bash_flash(env)
        return

    if root is None:
        print(
            f"当前为 {host_os()}，未在 tool/{host_toolchain_dirname()}/ 找到工具链。",
            file=sys.stderr,
        )
        raise SystemExit(1)
    gcc = resolve_gcc()
    print(f"host={host_os()} toolchain={root}")
    if gcc is not None:
        print(f"gcc={gcc}")
    ocd = resolve_openocd()
    if ocd is not None:
        print(f"openocd={ocd}")

def _interface_target_args(parser: argparse.ArgumentParser) -> None:
    parser.add_argument(
        "--probe",
        choices=("stlink", "dap"),
        default="stlink",
        help="调试探针：stlink（默认，interface/stlink_swd.cfg）或 dap（CMSIS-DAP，interface/cmsis-dap.cfg）",
    )
    parser.add_argument(
        "--interface",
        default=None,
        help="覆盖 --probe 的 OpenOCD 接口脚本（相对 scripts 目录）",
    )
    parser.add_argument(
        "--target",
        default="target/stm32f4x.cfg",
        help="OpenOCD 目标脚本",
    )

def _resolve_probe(args: argparse.Namespace) -> tuple[str, str | None]:
    """返回 (接口脚本, 需要额外选择的 transport)。显式 --interface 优先。"""
    if args.interface:
        interface = args.interface
    else:
        interface = (
            "interface/cmsis-dap.cfg"
            if args.probe == "dap"
            else "interface/stlink_swd.cfg"
        )
    transport = "swd" if "cmsis-dap" in Path(interface).name.lower() else None
    return interface, transport

def install_openocd_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="下载并解压 xPack OpenOCD 到 tool/flash/<host>/openocd/（与工具链分开）。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
目录约定:
  Windows: tool/flash/win_x86_64/openocd/bin/openocd.exe
  Linux:   tool/flash/linux_x86_64/openocd/bin/openocd

示例:
  python scripts/flash/flash.py install-openocd
  python scripts/flash/flash.py install-openocd --platform linux_x86_64
  python scripts/flash/flash.py install-openocd --all-platforms
""",
    )
    parser.add_argument(
        "--platform",
        choices=sorted(OPENOCD_TOOL_PLATFORMS),
        action="append",
        dest="platforms",
        metavar="DIR",
        help="安装到 tool/flash/<DIR>/openocd/（可多次指定；默认仅当前系统目录）",
    )
    parser.add_argument(
        "--all-platforms",
        action="store_true",
        help="安装 win_x86_64 与 linux_x86_64 两套 xPack",
    )
    args = parser.parse_args([] if argv is None else argv)
    if host_os() not in ("win32", "linux"):
        raise SystemExit("install-openocd 仅支持 Windows 与 Linux")
    if args.all_platforms:
        targets = sorted(OPENOCD_TOOL_PLATFORMS)
    elif args.platforms:
        targets = args.platforms
    else:
        targets = [host_toolchain_dirname()]
    for name in targets:
        install_openocd(name)

def flash_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="用工程内 OpenOCD 刷写 ELF（verify reset exit）。默认 ST-Link，可选 CMSIS-DAP。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
示例:
  python scripts/flash/flash.py flash
  python scripts/flash/flash.py flash --probe dap
  python scripts/flash/flash.py flash out/userdebug/objects/target/stm32f429_20261130_V18.elf
  python scripts/flash/flash.py flash --interface interface/stlink-v2-1.cfg

其他入口:
  python scripts/flash/flash.py cube --help      # STM32CubeProgrammer（仅 ST-Link 等）
""",
    )
    parser.add_argument(
        "elf",
        nargs="?",
        type=Path,
        help="固件 ELF（默认 out/userdebug/objects/target/<项目名>_<版本号>.elf）",
    )
    _interface_target_args(parser)
    args = parser.parse_args([] if argv is None else argv)
    interface, transport = _resolve_probe(args)
    program_firmware(
        args.elf,
        interface_cfg=interface,
        target_cfg=args.target,
        transport=transport,
    )

def readback_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description=(
            "用 OpenOCD 读回目标 Flash，并按镜像内 FMLVER 版本记录命名。"
            "默认 ST-Link，可选 CMSIS-DAP。"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
示例:
  python scripts/flash/flash.py readback --probe dap
  python scripts/flash/flash.py readback --probe dap --size 0x20000
  python scripts/flash/flash.py readback --probe dap 0x08000000 0x20000
  python scripts/flash/flash.py readback release/readback/2026-12-01/stm32f429_20261130_V18.bin
""",
    )
    parser.add_argument(
        "output",
        nargs="?",
        type=str,
        help="输出文件（可选；第一个位置参数不是数字时按输出文件处理）",
    )
    parser.add_argument(
        "address_pos", nargs="?", default=None, help="起始地址（第一个位置参数是数字时）"
    )
    parser.add_argument(
        "size_pos", nargs="?", default=None, help="读取长度（第二个位置参数）"
    )
    parser.add_argument("--address", dest="address_opt", default=None, help="起始地址")
    parser.add_argument("--size", dest="size_opt", default=None, help="读取长度")
    _interface_target_args(parser)
    parser.add_argument("--dry-run", action="store_true", help="只打印 OpenOCD 命令")
    args = parser.parse_args([] if argv is None else argv)

    # 位置参数兼容：第一个 token 是数字就当地址，否则当输出文件。
    positionals: list[str] = []
    if args.output is not None:
        positionals.append(args.output)
    if args.address_pos is not None:
        positionals.append(args.address_pos)
    if args.size_pos is not None:
        positionals.append(args.size_pos)

    explicit = bool(positionals) and not looks_like_number(positionals[0])
    output: Path | None = None
    address = args.address_opt
    size = args.size_opt
    if explicit:
        output = Path(positionals.pop(0))
    if positionals:
        address = address or positionals.pop(0)
    if positionals:
        size = size or positionals.pop(0)
    address = address or CUBE_DEFAULT_ADDRESS
    size = size or CUBE_DEFAULT_SIZE

    if output is None:
        output = ROOT / "out" / "tmp" / datetime.now().strftime("readback_%H%M%S.bin")
        output.parent.mkdir(parents=True, exist_ok=True)
    interface, transport = _resolve_probe(args)
    argv_list = openocd_readback_argv(
        output,
        address=address,
        size=size,
        interface_cfg=interface,
        target_cfg=args.target,
        transport=transport,
    )
    print("回读:", " ".join(argv_list))
    if args.dry_run:
        print("[readback] dry-run 不执行；正式运行会按镜像内版本号命名")
        return 0
    result = subprocess.run(argv_list, check=False, env=apply_flash())
    if result.returncode != 0:
        raise SystemExit(result.returncode)
    finalize_readback(output, explicit=explicit)


def debug_server_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="前台启动 OpenOCD GDB 服务器（端口 3333）。默认 ST-Link，可选 CMSIS-DAP。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
示例:
  python scripts/flash/flash.py debug-server
  python scripts/flash/flash.py debug-server --probe dap
  python scripts/flash/flash.py debug-server --interface interface/stlink-v2-1.cfg
""",
    )
    _interface_target_args(parser)
    args = parser.parse_args([] if argv is None else argv)
    interface, transport = _resolve_probe(args)
    run_openocd_server(
        interface_cfg=interface, target_cfg=args.target, transport=transport
    )

def install_stlink_driver_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description=(
            "ST-Link 设备访问：Windows 安装 WinUSB（Drivers/stsw-link009_v3）；"
            "Linux 安装 udev（Drivers/stlink_udev + contrib/60-openocd.rules）。"
        ),
    )
    parser.parse_args([] if argv is None else argv)
    install_stlink_driver()


# --- CubeProgrammer（ST-Link / J-Link / UART / DFU；不支持 CMSIS-DAP）---

CUBE_CLI_NAME = "STM32_Programmer_CLI"
CUBE_DEFAULT_ADDRESS = "0x08000000"
CUBE_DEFAULT_SIZE = "0x100000"


def cube_host_platform() -> str:
    system = platform.system().lower()
    machine = platform.machine().lower()
    if system == "windows":
        return "win_x86_64" if machine in ("amd64", "x86_64") else "win_x86"
    if system == "linux":
        return "linux_x86_64" if machine in ("x86_64", "amd64") else "linux_x86"
    raise SystemExit(f"暂不支持当前系统: {platform.system()} {platform.machine()}")


def cube_cli_candidates() -> list[Path]:
    exe = CUBE_CLI_NAME + (".exe" if os.name == "nt" else "")
    candidates: list[Path] = []

    env_root = os.environ.get("STM32_CUBEPROG_ROOT")
    if env_root:
        candidates.append(Path(env_root) / "bin" / exe)

    env_cli = os.environ.get("STM32_PROGRAMMER_CLI")
    if env_cli:
        candidates.append(Path(env_cli))

    candidates.append(
        ROOT
        / "tool"
        / "flash"
        / cube_host_platform()
        / "STM32CubeProgrammer"
        / "bin"
        / exe
    )

    home = Path.home()
    candidates += [
        home / "STMicroelectronics" / "STM32Cube" / "STM32CubeProgrammer" / "bin" / exe,
        home / "STMicroelectronics" / "STM32CubeProgrammer" / "bin" / exe,
        Path("/opt/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin") / exe,
        Path("/opt/st/stm32cube_programmer/bin") / exe,
    ]

    found = shutil.which(CUBE_CLI_NAME)
    if found:
        candidates.append(Path(found))
    return candidates


def cube_find_cli() -> Path:
    for candidate in cube_cli_candidates():
        if candidate.is_file():
            return candidate
    searched = "\n".join(f"  {p}" for p in cube_cli_candidates())
    raise SystemExit(
        "未找到 STM32_Programmer_CLI。\n"
        "已查找:\n"
        f"{searched}\n\n"
        "Linux 安装步骤:\n"
        "  1) 下载并解压 en.stm32cubeprg-lin-vX.Y.Z.zip\n"
        "  2) chmod +x SetupSTM32CubeProgrammer-X.Y.Z.linux && ./SetupSTM32CubeProgrammer-X.Y.Z.linux\n"
        "  3) 安装目录选 tool/flash/linux_x86_64/STM32CubeProgrammer\n"
        "  4) sudo cp Drivers/rules/*.rules /etc/udev/rules.d/ && sudo udevadm control --reload\n"
        "也可设置 STM32_CUBEPROG_ROOT 指向安装根目录。"
    )


def cube_base(args: argparse.Namespace) -> list[str]:
    exe = str(cube_find_cli())
    connection = f"port={args.port}"
    if args.mode:
        connection += f" mode={args.mode}"
    if args.reset:
        connection += f" reset={args.reset}"
    return [exe, "-c", connection]


def cube_run(argv: list[str], *, dry_run: bool) -> int:
    shown = subprocess.list2cmdline(argv) if os.name == "nt" else " ".join(argv)
    print("执行:", shown)
    if dry_run:
        return 0
    return subprocess.run(argv, check=False).returncode


def cube_add_connection_args(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--port", default="SWD", help="连接端口，默认 SWD（ST-Link）")
    parser.add_argument("--mode", default="UR", help="连接模式，默认 UR（under reset）")
    parser.add_argument(
        "--reset", default="HWrst", help="复位方式，默认 HWrst；可用 SWrst / Crst"
    )


def cube_format_number(text: str) -> str:
    try:
        value = int(text, 0)
    except ValueError:
        raise SystemExit(f"不是合法数字: {text}") from None
    return hex(value)


def cube_cmd_version(args: argparse.Namespace) -> int:
    return cube_run([str(cube_find_cli()), "--version"], dry_run=args.dry_run)


def cube_cmd_list(args: argparse.Namespace) -> int:
    return cube_run([str(cube_find_cli()), "-l"], dry_run=args.dry_run)


def cube_cmd_flash(args: argparse.Namespace) -> int:
    image = Path(args.image)
    if not image.is_file():
        raise SystemExit(f"镜像不存在: {image}")

    argv = cube_base(args) + ["-d", str(image)]
    if image.suffix.lower() == ".bin":
        if not args.address:
            raise SystemExit("写入 .bin 必须给地址，例如: cube flash app.bin 0x08000000")
        argv.append(cube_format_number(args.address))
    elif args.address:
        argv.append(cube_format_number(args.address))
    argv += ["-v"]
    if args.reset_after:
        argv.append("-rst")
    return cube_run(argv, dry_run=args.dry_run)


# --- 镜像内版本记录（原 scripts/common/fw_image.py 的只读解析，分拆到本文件）---
# `fml/core/src/fml_version.c` 在 `.fw_version` 段放一条
# `FMLVER:<项目名>|<YYYYMMDD_VNN>|<YYYYMMDD>\0`，这里只认这个前缀，扫描整幅回读字节；
# 旧镜像没有记录时返回 None，由调用方决定报错（未给输出路径）还是保留原名（显式给了路径）。
FMLVER_MAGIC = b"FMLVER:"
FMLVER_MAX_RECORD_BYTES = 64
_FMLVER_VERSION_RE = re.compile(r"\d{8}_V\d{2,}")
_FMLVER_DATE_RE = re.compile(r"\d{8}")


@dataclass(frozen=True)
class ImageVersion:
    """回读镜像里的版本事实；`offset` 是记录在文件中的字节偏移（排查用）。"""

    project: str
    version: str
    date: str
    offset: int


def find_version(data: bytes) -> ImageVersion | None:
    """在整幅回读字节里找第一条合法的 `FMLVER:` 记录。"""
    start = 0
    while True:
        index = data.find(FMLVER_MAGIC, start)
        if index < 0:
            return None
        begin = index + len(FMLVER_MAGIC)
        payload = data[begin : begin + FMLVER_MAX_RECORD_BYTES]
        for terminator in (b"\x00", b"\n"):
            cut = payload.find(terminator)
            if cut >= 0:
                payload = payload[:cut]
        try:
            text = payload.decode("ascii")
        except UnicodeDecodeError:
            start = index + 1
            continue
        fields = text.split("|")
        if len(fields) == 3:
            project, version, date = fields
            if _FMLVER_VERSION_RE.fullmatch(version) and _FMLVER_DATE_RE.fullmatch(date):
                return ImageVersion(project, version, date, index)
        start = index + 1


def read_version_record(path: str | Path) -> ImageVersion | None:
    """读取回读文件（.bin/.elf）里的版本记录；没有则返回 None。"""
    return find_version(Path(path).read_bytes())


def readback_output_dir() -> Path:
    return ROOT / "release" / "readback" / datetime.now().strftime("%Y-%m-%d")


def safe_file_stem(text: str) -> str:
    stem = "".join(ch if (ch.isalnum() or ch in "._-") else "_" for ch in text).strip("_.-")
    return stem or "image"


def name_readback_image(staging: Path) -> Path:
    """按镜像内 `.fw_version` 记录，把回读临时文件改名到 release/readback/。"""
    record = read_version_record(staging)
    if record is None:
        raise SystemExit(
            f"{staging} 里读不到 FMLVER 版本记录：旧镜像或未按当前方案编译。"
            "请显式给出输出路径后重试"
        )
    target = readback_output_dir() / f"{safe_file_stem(record.project)}_{record.version}.bin"
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.exists():
        target.unlink()
    shutil.move(str(staging), str(target))
    return target


def finalize_readback(output: Path, *, explicit: bool) -> int:
    """解析回读文件里的 FMLVER 记录；省略输出路径时按记录改名。"""
    record = read_version_record(output)
    if record is None:
        if explicit:
            print(
                f"[readback] {output}：读不到 FMLVER 版本记录（旧镜像？），保留原文件名",
                file=sys.stderr,
            )
            return 0
        raise SystemExit(
            f"[readback] {output}：读不到 FMLVER 版本记录（旧镜像？），"
            "无法按版本命名；请显式给出输出路径后重试"
        )
    print(f"[readback] 镜像内版本 {record.version}（{record.project} / {record.date}）")
    if explicit:
        print(f"[readback] {output}")
        return 0
    target = name_readback_image(output)
    print(f"[readback] {target.relative_to(ROOT)}")
    return 0


def cube_cmd_readback(args: argparse.Namespace) -> int:
    """回读目标内存；省略输出路径时，按**镜像里读出的版本号**命名。

    先写到 `out/tmp/` 下的临时文件，再用本文件的 `read_version_record()` 解析 `.fw_version`
    段里的 `FMLVER:<项目名>|<版本号>|<日期>`，最后 rename 成
    `release/readback/<回读日期>/<项目名>_<版本号>.bin`。
    显式给了输出路径就保留该路径，只把读到的版本打印出来。
    """
    explicit = args.output is not None
    if explicit:
        output = Path(args.output)
    else:
        output = ROOT / "out" / "tmp" / datetime.now().strftime("readback_%Y%m%d-%H%M%S.bin")
    if not args.dry_run:
        output.parent.mkdir(parents=True, exist_ok=True)
    argv = cube_base(args) + [
        "-r",
        cube_format_number(args.address),
        cube_format_number(args.size),
        str(output),
    ]
    rc = cube_run(argv, dry_run=args.dry_run)
    if rc != 0:
        return rc
    if args.dry_run:
        if not explicit:
            print("[readback] dry-run 不回读；正式运行会按镜像内版本号命名")
        return 0
    return finalize_readback(output, explicit=explicit)



def cube_cmd_erase(args: argparse.Namespace) -> int:
    target = "all" if args.all else args.sectors
    if not target:
        raise SystemExit("请指定 --all 或 --sectors，例如: cube erase --all")
    if not args.yes and not args.dry_run:
        raise SystemExit("擦除不可逆，确认请加 --yes")
    return cube_run(cube_base(args) + ["-e", target], dry_run=args.dry_run)


def cube_build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="STM32CubeProgrammer CLI 包装器（Linux/Windows，ST-Link）。不支持 CMSIS-DAP。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
注意:
  STM32CubeProgrammer 不支持 CMSIS-DAP / 野火 DAP；DAP 刷机请用:
    python scripts/flash/flash.py flash --probe dap

Linux 首次使用:
  sudo cp <CubeProgrammer>/Drivers/rules/*.rules /etc/udev/rules.d/
  sudo udevadm control --reload
""",
    )
    parser.add_argument("--dry-run", action="store_true", help="只打印命令，不执行")
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("version", help="显示 CubeProgrammer 版本")
    p.set_defaults(func=cube_cmd_version)

    p = sub.add_parser("list", help="列出可用通信接口/探针")
    p.set_defaults(func=cube_cmd_list)

    p = sub.add_parser("flash", help="下载并校验镜像")
    p.add_argument("image", help=".elf/.hex/.srec/.bin")
    p.add_argument("address", nargs="?", default=None, help=".bin 的起始地址；其他格式可省略")
    p.add_argument(
        "--no-reset", dest="reset_after", action="store_false", help="写完后不复位"
    )
    cube_add_connection_args(p)
    p.set_defaults(func=cube_cmd_flash, reset_after=True)

    p = sub.add_parser("readback", help="把目标内存读回文件")
    p.add_argument(
        "output",
        nargs="?",
        default=None,
        help="输出文件；省略时先读到 out/tmp 临时文件，再按镜像内版本号命名为 "
        "release/readback/<YYYY-MM-DD>/<项目名>_<版本号>.bin",
    )
    p.add_argument(
        "address",
        nargs="?",
        default=CUBE_DEFAULT_ADDRESS,
        help=f"起始地址，默认 {CUBE_DEFAULT_ADDRESS}",
    )
    p.add_argument(
        "size",
        nargs="?",
        default=CUBE_DEFAULT_SIZE,
        help=f"读取长度，默认 {CUBE_DEFAULT_SIZE}",
    )
    cube_add_connection_args(p)
    p.set_defaults(func=cube_cmd_readback)

    p = sub.add_parser("erase", help="擦除整片或指定扇区（不可逆）")
    group = p.add_mutually_exclusive_group(required=True)
    group.add_argument("--all", action="store_true", help="擦除整片 Flash")
    group.add_argument("--sectors", help="扇区号，例如 0,1,2")
    p.add_argument("--yes", action="store_true", help="确认执行擦除")
    cube_add_connection_args(p)
    p.set_defaults(func=cube_cmd_erase)

    return parser


def cube_main(argv: list[str] | None = None) -> int:
    args = cube_build_parser().parse_args(sys.argv[1:] if argv is None else argv)
    return args.func(args)


def main(argv: list[str] | None = None) -> int:
    if argv is None:
        argv = sys.argv[1:]
    if not argv:
        flash_main([])
        return 0
    cmd = argv[0]
    rest = argv[1:]
    dispatch = {
        "install-openocd": install_openocd_main,
        "install-stlink-driver": install_stlink_driver_main,
        "set-buildenv": set_buildenv_main,
        "flash": flash_main,
        "program": flash_main,
        "readback": readback_main,
        "debug-server": debug_server_main,
        "debug": debug_server_main,
        "cube": cube_main,
    }
    handler = dispatch.get(cmd)
    if handler is None:
        flash_main(argv)
        return 0
    return handler(rest) or 0


if __name__ == "__main__":
    sys.exit(main())
