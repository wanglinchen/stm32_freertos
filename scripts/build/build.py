"""`build` / `update` / `clean` / `check` / `release`：驱动 make、生成构建描述与 DTS/DTB、
读体积、把四件套收进 `release/version/<日期>/`。

每次 `build` 先分配并编入固件版本号 `YYYYMMDD_VNN`（分配/落盘见本文件 `BuildVersion` 一节）：
版本号以 `-DFML_FW_*` 直接注入编译命令行，不生成任何头文件；两个档位共用一个号，
产物按版本命名。编完再从镜像 `.fw_version` 段读回版本做校验，
`flash.py readback` / `flash.py cube readback` 用镜像里读出的版本给回读文件命名
（那条读回解析按各入口所需，分别落在本文件与 `scripts/flash/flash.py`）。

本文件的工具链定位 / 环境注入 / 下载解压由 `scripts/common/toolchain_env.py` 提供，
`flash`、`scripts/common/capture` 直接复用同一模块，不再反向依赖本文件。
原 `build/verify.py` / `build/checks/` / `gate-selftest` 这套静态判据已于 2026-11-22 整体
移除：本文件只负责构建描述生成、编译驱动、产物读数与 release 拷贝。
CLI 另有 `python scripts/build/build.py install-toolchain` / `set-buildenv`。
`check` 是**只读盘查**（见 scripts/build/refcheck.py）：层边/环、DTB 与 elf 的一致性、关键符号在位、
功能模块链接根、体积预算；不注入破坏、不改文件，所以它不属于上面被删掉的判据体系——
但"只读"不等于"只报"：体积与链接根读到手就能判真假，越线直接给非零退出码。
"""
from __future__ import annotations

import argparse
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from dataclasses import dataclass
from datetime import datetime, timedelta
from pathlib import Path

_SCRIPT_DIR = Path(__file__).resolve().parent
_ROOT_DIR = _SCRIPT_DIR.parents[1]
for _dir in (_SCRIPT_DIR, _ROOT_DIR / "scripts", _ROOT_DIR / "project"):
    if str(_dir) not in sys.path:
        sys.path.insert(0, str(_dir))

from common.toolchain_env import (  # noqa: E402
    ENV_TOOLCHAIN_PREFIX,
    ENV_TOOLCHAIN_ROOT,
    TOOL,
    TOOLCHAIN,
    _path_for_env,
    _prepend_path,
    _print_bash,
    _print_powershell,
    apply,
    download_with_retries,
    extract_zip,
    find_toolchain_bin,
    find_toolchain_root,
    gcc_candidates,
    host_arch,
    host_os,
    host_toolchain_dirname,
    path_for_env,
    remove_msys_tmp,
    remove_stray_tool_tmp_dirs,
    resolve_gdb,
    resolve_gcc,
    resolve_make,
)

import generate
from generate import (  # noqa: E402,F401
    BUILD_VARIANTS,
    RELEASE_BUCKET_DAYS,
    RELEASE_DIR_NAME_RE,
    ROOT,
    VARIANT_MAKE_OPTS,
    set_build_variant,
)

ENV_GIT_USR_BIN = "STM32_GIT_USR_BIN"

DEFAULT_TOOLCHAIN_VERSION = "13.3.rel1"

MSYS2_MAKE_PKG = (
    "https://mirror.msys2.org/msys/x86_64/make-4.4.1-2-x86_64.pkg.tar.zst"
)

GIT_USR_BIN_COPY = (
    "sh.exe",
    "mkdir.exe",
    "rm.exe",
    "msys-2.0.dll",
    "msys-intl-8.dll",
    "msys-iconv-2.dll",
)


def extract_xz_tar(archive: Path, dest_dir: Path) -> None:
    dest_dir.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r:xz") as tar:
        tar.extractall(path=dest_dir)


def clear_canonical_except_gitkeep(canonical: Path) -> None:
    if not canonical.is_dir():
        canonical.mkdir(parents=True)
        return
    for child in canonical.iterdir():
        if child.name == ".gitkeep":
            continue
        if child.is_dir():
            shutil.rmtree(child)
        else:
            child.unlink()


def populate_tool_tree(extracted: Path, canonical: Path) -> None:
    clear_canonical_except_gitkeep(canonical)
    for child in extracted.iterdir():
        shutil.move(str(child), str(canonical / child.name))
    if extracted != canonical and extracted.is_dir():
        shutil.rmtree(extracted, ignore_errors=True)


def merge_tool_tree(extracted: Path, canonical: Path) -> None:
    """将解压结果并入 canonical（保留已有工具链等目录，合并 bin 等）。"""
    canonical.mkdir(parents=True, exist_ok=True)
    for child in extracted.iterdir():
        dest = canonical / child.name
        if child.is_dir():
            shutil.copytree(child, dest, dirs_exist_ok=True)
        else:
            shutil.copy2(child, dest)


def package_name(version: str) -> str:
    if host_os() == "win32":
        return f"arm-gnu-toolchain-{version}-mingw-w64-i686-arm-none-eabi"
    return f"arm-gnu-toolchain-{version}-{host_arch()}-arm-none-eabi"


def canonical_install_dir() -> Path:
    return TOOLCHAIN / host_toolchain_dirname()


def resolve_gcc_in_tree(root: Path) -> Path | None:
    bin_dir = root / "bin"
    for gcc in gcc_candidates(bin_dir):
        if gcc.is_file():
            return gcc
    return None


def download_urls(version: str, pkg: str) -> tuple[str, ...]:
    ext = ".zip" if host_os() == "win32" else ".tar.xz"
    rel = f"gnu/{version}/binrel/{pkg}{ext}"
    mirror = f"https://armkeil.blob.core.windows.net/developer/Files/downloads/{rel}"
    primary = f"https://developer.arm.com/-/media/Files/downloads/{rel}"
    return (mirror, primary)


def install_archive(version: str) -> tuple[tuple[str, ...], Path]:
    pkg = package_name(version)
    cache = ROOT / "tool" / ".cache"
    if host_os() == "win32":
        return download_urls(version, pkg), cache / f"{pkg}.zip"
    return download_urls(version, pkg), cache / f"{pkg}.tar.xz"


def populate_canonical(extracted: Path, canonical: Path) -> None:
    if resolve_gcc_in_tree(extracted) is None:
        raise SystemExit(f"解压后未找到 arm-none-eabi-gcc: {extracted / 'bin'}")
    populate_tool_tree(extracted, canonical)


def gcc_version_line(gcc: Path) -> str:
    result = subprocess.run(
        [str(gcc), "--version"],
        check=True,
        capture_output=True,
        text=True,
    )
    return result.stdout.splitlines()[0]


def win_tool_bin() -> Path:
    return TOOLCHAIN / "win_x86_64" / "bin"


def git_usr_bin_candidates() -> list[Path]:
    roots: list[Path] = []
    env = os.environ.get(ENV_GIT_USR_BIN)
    if env:
        roots.append(Path(env))
    for portable in (
        Path(r"D:/ExPrograms/DevelopTool/Git/usr/bin"),
        Path(r"D:/ExPrograms/DevelopTool/msys64/usr/bin"),
    ):
        if portable.is_dir():
            roots.append(portable)
    for key in ("ProgramFiles", "ProgramFiles(x86)"):
        base = os.environ.get(key)
        if base:
            roots.append(Path(base) / "Git" / "usr" / "bin")
    local = os.environ.get("LOCALAPPDATA")
    if local:
        roots.append(Path(local) / "Programs" / "Git" / "usr" / "bin")
    return roots


def find_git_usr_bin(explicit: Path | None) -> Path | None:
    if explicit is not None:
        explicit = explicit.resolve()
        if (explicit / "sh.exe").is_file():
            return explicit
        if explicit.name.lower() == "sh.exe" and explicit.is_file():
            return explicit.parent
        return None
    for directory in git_usr_bin_candidates():
        if (directory / "sh.exe").is_file():
            return directory
    return None


def fetch_msys_make(dest_bin: Path) -> None:
    try:
        import zstandard
    except ImportError:
        subprocess.run(
            [sys.executable, "-m", "pip", "install", "zstandard", "-q"],
            check=True,
        )
        import zstandard

    cache = ROOT / "tool" / ".cache" / "make-msys.pkg.tar.zst"
    cache.parent.mkdir(parents=True, exist_ok=True)
    if not cache.is_file() or cache.stat().st_size < 100_000:
        print("下载 MSYS make 包 …")
        download_with_retries((MSYS2_MAKE_PKG,), cache)
    with cache.open("rb") as handle:
        raw = zstandard.ZstdDecompressor().stream_reader(handle).read()
    tmpdir = Path(tempfile.mkdtemp())
    try:
        with tarfile.open(fileobj=io.BytesIO(raw), mode="r:") as tar:
            tar.extractall(tmpdir)
        shutil.copy2(tmpdir / "usr" / "bin" / "make.exe", dest_bin / "make.exe")
    finally:
        shutil.rmtree(tmpdir, ignore_errors=True)


def copy_from_git_usr_bin(git_bin: Path, dest_bin: Path) -> list[str]:
    copied: list[str] = []
    for name in GIT_USR_BIN_COPY:
        src = git_bin / name
        if src.is_file():
            shutil.copy2(src, dest_bin / name)
            copied.append(name)
    return copied


def install_win_host_tools(from_dir: Path | None) -> None:
    if host_os() != "win32":
        raise SystemExit("install_win_host_tools 仅适用于 Windows")
    dest_bin = win_tool_bin()
    if resolve_gcc_in_tree(canonical_install_dir()) is None:
        print(
            "提示: 尚未检测到 arm-none-eabi-gcc，建议先完成: python scripts/build/build.py install-toolchain",
            file=sys.stderr,
        )
    dest_bin.mkdir(parents=True, exist_ok=True)
    git_bin = find_git_usr_bin(from_dir)
    if git_bin is None:
        raise SystemExit(
            f"未找到 Git usr\\bin（需 sh.exe）。设置 {ENV_GIT_USR_BIN} 或使用:\n"
            '  python scripts/build/build.py install-toolchain --make-only --from "D:\\ExPrograms\\DevelopTool\\Git\\usr\\bin"'
        )
    if not (dest_bin / "make.exe").is_file():
        print("安装 make.exe 到 tool/build/win_x86_64/bin/ …")
        fetch_msys_make(dest_bin)
    copied = copy_from_git_usr_bin(git_bin, dest_bin)
    print(f"已从 {git_bin} 复制到 {dest_bin}（未修改 Git 目录）:")
    for name in copied:
        print(f"  {name}")
    print("  make.exe")
    if not (dest_bin / "sh.exe").is_file():
        raise SystemExit(f"缺少 sh.exe，请检查 Git usr\\bin: {git_bin}")


def install_make_only(from_dir: Path | None) -> None:
    install_win_host_tools(from_dir)


def try_install_host_make(from_dir: Path | None) -> None:
    dest_bin = win_tool_bin()
    if (dest_bin / "make.exe").is_file() and (dest_bin / "sh.exe").is_file():
        return
    git_bin = find_git_usr_bin(from_dir)
    if git_bin is None:
        print(
            f'提示: 运行 python scripts/build/build.py install-toolchain --make-only --from "<Git>\\usr\\bin"\n'
            f"  或设置 {ENV_GIT_USR_BIN}",
            file=sys.stderr,
        )
        return
    print("安装 Windows 本机构建工具到 tool/build/win_x86_64/bin/ …")
    install_win_host_tools(from_dir)


def install_toolchain(version: str) -> None:
    canonical = canonical_install_dir()
    existing = resolve_gcc_in_tree(canonical)
    if existing is not None:
        if host_os() != "win32" and not os.access(existing, os.X_OK):
            print(f"工具链存在但不可执行（权限/挂载问题），重新安装: {canonical}")
        else:
            print(f"工具链已存在: {canonical}")
            print(gcc_version_line(existing))
            if host_os() == "win32":
                try_install_host_make(None)
            return

    pkg = package_name(version)
    install_dir = TOOLCHAIN / pkg
    urls, archive = install_archive(version)

    if (gcc := resolve_gcc_in_tree(install_dir)) is not None:
        populate_canonical(install_dir, canonical)
        gcc = resolve_gcc_in_tree(canonical)
        assert gcc is not None
        print("安装完成:")
        print(gcc_version_line(gcc))
        print(f"编译: python scripts/build/build.py build（使用 tool/build/{canonical.name}/）")
        if host_os() == "win32":
            try_install_host_make(None)
        return

    if not archive.is_file():
        download_with_retries(urls, archive)

    print(f"解压到 {TOOLCHAIN}/")
    if archive.suffix == ".zip":
        extract_zip(archive, TOOLCHAIN)
    else:
        extract_xz_tar(archive, TOOLCHAIN)

    if not install_dir.is_dir():
        raise SystemExit(f"解压后未找到 {install_dir}")

    populate_canonical(install_dir, canonical)
    gcc = resolve_gcc_in_tree(canonical)
    if gcc is None:
        raise SystemExit(f"安装后未找到 {canonical / 'bin'}")

    print("安装完成:")
    print(gcc_version_line(gcc))
    print(f"编译: python scripts/build/build.py build（使用 tool/build/{canonical.name}/）")
    if host_os() == "win32":
        try_install_host_make(None)


def install_toolchain_main(argv: list[str] | None = None) -> None:
    default_version = os.environ.get("TOOLCHAIN_VERSION", DEFAULT_TOOLCHAIN_VERSION)
    host_dir = host_toolchain_dirname()
    parser = argparse.ArgumentParser(
        description="安装 Arm GNU 交叉工具链；Windows 可将 make.exe 装入 tool/build/win_x86_64/bin/。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=f"""\
说明:
  安装包缓存: tool/.cache/
  安装目录:   tool/build/{host_dir}/（bin/arm-none-eabi-gcc[.exe]）
  Linux 包:   .tar.xz（x86_64 / aarch64 等）
  Windows 包: .zip（mingw-w64-i686）
  Windows make: MSYS 包 + 自 Git usr\\bin 只读复制 sh/mkdir 等（--make-only --from）
  默认版本:   {DEFAULT_TOOLCHAIN_VERSION}（环境变量 TOOLCHAIN_VERSION 或 --version）

示例:
  python scripts/build/build.py install-toolchain
  python scripts/build/build.py install-toolchain --version 13.3.rel1
  python scripts/build/build.py install-toolchain --make-only
  python scripts/build/build.py install-toolchain --make-only --from "D:\\ExPrograms\\DevelopTool\\Git\\usr\\bin"

安装完成后: python scripts/build/build.py build
""",
    )
    parser.add_argument(
        "--version",
        default=default_version,
        help=f"Arm GNU 工具链版本（默认: {default_version}）",
    )
    parser.add_argument(
        "--make-only",
        action="store_true",
        help="仅安装 make.exe 到 tool/build/win_x86_64/bin/（Windows）",
    )
    parser.add_argument(
        "--from",
        dest="from_dir",
        type=Path,
        help=f"Git usr\\bin（含 sh.exe，只读复制；默认查 {ENV_GIT_USR_BIN} 与常见路径）",
    )
    args = parser.parse_args([] if argv is None else argv)
    if args.make_only:
        install_make_only(args.from_dir)
        return
    if args.from_dir is not None and host_os() == "win32":
        install_toolchain(args.version)
        try_install_host_make(args.from_dir)
        return
    install_toolchain(args.version)


def set_buildenv_main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="检测并导出工程内 Arm GNU 工具链环境变量。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
目录约定:
  Linux x86_64:  tool/build/linux_x86_64/bin/arm-none-eabi-gcc
  Windows x86_64: tool/build/win_x86_64/bin/arm-none-eabi-gcc(.exe)
  Windows 本机 make: tool/build/win_x86_64/bin/make.exe（python scripts/build/build.py install-toolchain --make-only）

环境变量:
  STM32_TOOLCHAIN_ROOT    工具链根目录
  STM32_TOOLCHAIN_PREFIX  bin/arm-none-eabi- 前缀（供脚本使用）
  PATH                    前置工具链 bin

示例:
  eval "$(python3 scripts/build/build.py set-buildenv --print bash)"
  python3 scripts/build/build.py set-buildenv --print powershell | Invoke-Expression
  python3 scripts/build/build.py build            # 编译时会自动 apply 相同变量

含 OpenOCD 的环境见: python scripts/flash/flash.py set-buildenv --flash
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

    env = apply()
    if args.print == "json":
        payload = {
            "host": host_os(),
            "toolchain_dir": host_toolchain_dirname(),
            ENV_TOOLCHAIN_ROOT: env.get(ENV_TOOLCHAIN_ROOT),
            ENV_TOOLCHAIN_PREFIX: env.get(ENV_TOOLCHAIN_PREFIX),
        }
        print(json.dumps(payload, indent=2))
        return
    if args.print == "powershell":
        _print_powershell(env)
        return
    if args.print == "bash":
        _print_bash(env)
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

def select_release_bucket(now: datetime | None = None) -> Path:
    """选择本次 build 写入的 `out/<variant>/release/` 子目录。

    目录名形如 `2026_11_12-22_50_30`。距当前最新桶已满 RELEASE_BUCKET_DAYS 天则新建，
    否则覆写写入该桶（同 5 日窗口内不堆新目录）。
    """
    now = now or datetime.now()
    generate.OUT_RELEASE_DIR.mkdir(parents=True, exist_ok=True)
    buckets: list[tuple[datetime, Path]] = []
    for child in generate.OUT_RELEASE_DIR.iterdir():
        if not child.is_dir() or not RELEASE_DIR_NAME_RE.match(child.name):
            continue
        try:
            started = datetime.strptime(child.name, "%Y_%m_%d-%H_%M_%S")
        except ValueError:
            continue
        buckets.append((started, child))
    if buckets:
        buckets.sort(key=lambda item: item[0], reverse=True)
        latest_start, latest_dir = buckets[0]
        if now - latest_start < timedelta(days=RELEASE_BUCKET_DAYS):
            return latest_dir
    dest = generate.OUT_RELEASE_DIR / now.strftime("%Y_%m_%d-%H_%M_%S")
    dest.mkdir(parents=True)
    return dest
def copy_outputs() -> None:
    """复制镜像四文件到当前档位的 `out/<variant>/release/<时间戳>/`。

    静态库（尤其带 -g3 的 libhal.a / libosl.a）属于构建中间物，体积近百 MB，
    不进 release/，避免发布目录变成工程垃圾场。
    """
    release = select_release_bucket()
    expected = set(release_artifacts())
    artifacts = [
        path
        for path in generate.OUT_ARTIFACT_DIR.iterdir()
        if path.is_file()
        and path.suffix in {".bin", ".hex", ".elf", ".map"}
        and path.name in expected
    ]
    if not artifacts:
        raise SystemExit(
            f"编译结束，但 {generate.OUT_ARTIFACT_DIR.relative_to(ROOT)}/ 下没有 .elf/.hex/.bin/.map 可复制"
        )
    for path in sorted(artifacts):
        dest = release / path.name
        shutil.copy2(path, dest)
        if dest.suffix == ".map":
            fold_root_in_map(dest)
        print(f"复制 {path.relative_to(ROOT)} -> {dest.relative_to(ROOT)} → {dest.stat().st_size} 字节")
def fold_root_in_map(dest: Path) -> None:
    """把 .map 里的工程根绝对路径折成 "."，让产物在别的目录/机器上也一致。

    链接器只记录它收到的路径，-ffile-prefix-map 管不到 map 文件：实测同一提交
    Windows 266831 B、Linux 325007 B、GitHub runner 304955 B，差异全是根路径长度。
    map 不参与镜像，这里只做文本归一化，保证 artifact 里四个文件都可复现。
    """
    text = dest.read_text(encoding="utf-8", errors="replace")
    for prefix in (
        ROOT.as_posix(),
        str(ROOT),
        ROOT.as_posix().upper(),
        str(ROOT).upper(),
    ):
        text = text.replace(prefix, ".")
    dest.write_text(text, encoding="utf-8", newline="\n")


# --- 归档四件套（原 build/release.py，2026-11-28 合并进本文件）---
def release_artifacts() -> tuple[str, ...]:
    """按工程名 + 最近一次成功编译的版本号派生四件套名。"""
    project_name = str(generate.load_info().get("project_name", ROOT.name)).strip() or ROOT.name
    last = latest_version()
    stem = f"{project_name}_{last.text}" if last is not None else project_name
    return tuple(f"{stem}.{ext}" for ext in ("elf", "hex", "bin", "map"))


def _latest_variant_release(variant: str) -> Path | None:
    """`out/<variant>/release/` 下按目录名（时间戳）排序取最新的一个。"""
    root = ROOT / "out" / variant / "release"
    if not root.is_dir():
        return None
    buckets = [
        p for p in root.iterdir() if p.is_dir() and RELEASE_DIR_NAME_RE.match(p.name)
    ]
    if not buckets:
        return None
    buckets.sort(key=lambda p: datetime.strptime(p.name, "%Y_%m_%d-%H_%M_%S"))
    return buckets[-1]


def make_release(date: str | None = None) -> int:
    """把最近一次构建的四件套收进 `release/version/<日期>/<档位>/`，返回退出码。

    `release/` 的归档是**入库**的（`.gitignore` 只挡 `out/`（含 `out/logs/`）、`tool/.cache/`、`.vscode/`），
    归档后随代码一起提交并双远端推送。判据是四件套齐全且非空，任一档缺文件返回 1，
    方便直接看退出码。
    """
    date = date or datetime.now().date().isoformat()
    artifacts = release_artifacts()
    lines: list[str] = []
    problems: list[str] = []

    for variant in BUILD_VARIANTS:
        src = _latest_variant_release(variant)
        if src is None:
            problems.append(f"{variant}: 没有 out/{variant}/release/<时间戳>/，先跑 build")
            continue
        missing = [
            name
            for name in artifacts
            if not (src / name).is_file() or (src / name).stat().st_size == 0
        ]
        if missing:
            problems.append(f"{variant}: {src.name} 里缺 {', '.join(missing)}")
            continue

        dst = ROOT / "release" / "version" / date / variant
        dst.mkdir(parents=True, exist_ok=True)
        for name in artifacts:
            shutil.copy2(src / name, dst / name)
            # .hex / .map 在 `.gitattributes` 里是 `text eol=lf`：objcopy 与链接器在 Windows
            # 上写出 CRLF，直接入库会让每次归档都显示"改了行尾"。这里统一改成 LF，
            # 让工作区与库里的字节一致（其余属性不动，时间戳仍保留）。
            if name.endswith((".hex", ".map")):
                text = (dst / name).read_text(encoding="utf-8")
                (dst / name).write_text(
                    text.replace("\r\n", "\n"), encoding="utf-8", newline="\n"
                )
            size = (dst / name).stat().st_size
            print(f"[release] {variant}/{name} -> release/version/{date}/{variant}/{name} ({size} B)")
            lines.append(f"{variant}/{name}\t{size}\t{src.name}")

    if problems:
        for problem in problems:
            print(f"[release] FAIL {problem}", file=sys.stderr)
        return 1

    note = ROOT / "release" / "version" / date / "RELEASE.txt"
    version_line = ""
    last = latest_version()
    if last is not None:
        project_name = str(generate.load_info().get("project_name", ROOT.name))
        version_line = f"version: {project_name}_{last.text}\n"
    note.write_text(
        f"date: {date}\ncopied_at: {datetime.now().isoformat(timespec='seconds')}\n"
        f"{version_line}source: out/<variant>/release/<时间戳>/\n\n"
        + "\n".join(lines) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(f"[release] copy done -> release/version/{date}/（RELEASE.txt 已写）")
    return 0
def build_env() -> dict[str, str]:
    return apply(os.environ)
def resolve_compiler() -> str | None:
    gcc = resolve_gcc()
    if gcc is not None:
        return str(gcc)
    return shutil.which("arm-none-eabi-gcc")
def require_dtb() -> None:
    """`--no-update` 不会重生成 DTB。缺了就在编译前明确报错 ——
    否则失败会出现在汇编期的 .incbin，报错信息是一行 .s 里的 "cannot open"。
    """
    dtb = ROOT / "out" / "dts" / "fire.dtb"
    if not dtb.is_file():
        raise SystemExit(
            f"缺少 {dtb.relative_to(ROOT).as_posix()}："
            "DTB 是构建产物，先运行 python scripts/build/build.py update"
        )


# --- 固件版本号（原 scripts/common/build_version.py，2026-12-03 合并进本文件）---
# `NN` 是跨日连续的本机编译序号，至少两位：首编 `V00`，此后每次 `build` 成功
# （无论编一档还是两档）加 1。计数器在 `project/.build-version.json`，不进 `out/`，
# 所以 `build` 清理产物或 `clean` 都不会清掉；它也不入库，换机器即从 0 开始。
VERSION_STATE_PATH = ROOT / "project" / ".build-version.json"


@dataclass(frozen=True)
class BuildVersion:
    """`YYYYMMDD_VNN` 版本值对象。"""

    date: str
    id: int

    @property
    def text(self) -> str:
        return f"{self.date}_V{self.id:02d}"


def _read_version_state() -> dict:
    try:
        return json.loads(VERSION_STATE_PATH.read_text(encoding="utf-8"))
    except (OSError, ValueError, TypeError):
        return {}


def latest_version() -> BuildVersion | None:
    """最近一次成功编译的版本；没有记录时返回 None。"""
    state = _read_version_state()
    date = state.get("date")
    last_id = state.get("last_id")
    if not isinstance(date, str) or not isinstance(last_id, int) or last_id < 0:
        return None
    return BuildVersion(date, last_id)


def allocate_next_version(now: datetime | None = None) -> BuildVersion:
    """分配下一次编译的版本号，但不落盘；编译成功后再 `commit_version()`。"""
    now = now or datetime.now()
    last = latest_version()
    return BuildVersion(now.strftime("%Y%m%d"), 0 if last is None else last.id + 1)


def commit_version(version: BuildVersion) -> None:
    """记录已经成功产出的版本号，供下一次自增与 release 命名使用。"""
    VERSION_STATE_PATH.parent.mkdir(parents=True, exist_ok=True)
    VERSION_STATE_PATH.write_text(
        json.dumps(
            {"date": version.date, "last_id": version.id},
            ensure_ascii=False,
            indent=2,
        )
        + "\n",
        encoding="utf-8",
        newline="\n",
    )


# --- 镜像内版本记录（原 scripts/common/fw_image.py 的只读解析，分拆到本文件）---
# `fml/core/src/fml_version.c` 在 `.fw_version` 段放一条 `FMLVER:<项目名>|<YYYYMMDD_VNN>|<YYYYMMDD>\0`，
# 这里只认这个前缀，扫描整幅镜像字节；旧镜像没有记录时返回 None，由调用方决定报错还是退化。
FMLVER_MAGIC = b"FMLVER:"
FMLVER_MAX_RECORD_BYTES = 64
_FMLVER_VERSION_RE = re.compile(r"\d{8}_V\d{2,}")
_FMLVER_DATE_RE = re.compile(r"\d{8}")


@dataclass(frozen=True)
class ImageVersion:
    """镜像里的版本事实；`offset` 是记录在文件中的字节偏移（排查用）。"""

    project: str
    version: str
    date: str
    offset: int


def find_version(data: bytes) -> ImageVersion | None:
    """在整幅镜像字节里找第一条合法的 `FMLVER:` 记录。"""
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
    """读取镜像文件（.bin/.elf）里的版本记录；没有则返回 None。"""
    return find_version(Path(path).read_bytes())


_VERSION_TOKEN_RE = re.compile(r"[A-Za-z0-9_]+")


def require_version_token(project_name: str) -> None:
    """项目名会作为 `-DFML_FW_PROJECT=<token>` 直接进编译命令行。

    字符串由 C 侧的 `#x` 展开，token 必须是字母/数字/下划线；
    否则（例如带连字符）会被拆成多个 token，固件里读出的项目名就带空格。
    """
    if not _VERSION_TOKEN_RE.fullmatch(project_name):
        raise SystemExit(
            f"项目名 {project_name!r} 不能作为编译期版本宏 token："
            "只允许字母、数字与下划线（改 project/project-info.json）"
        )


def drop_stale_version_objects(build_variant: str) -> None:
    """删掉上一轮编出的版本对象，保证本次 `-DFML_FW_*` 一定重新编进镜像。

    `VERSION_DEFS` 走命令行/环境变量，不在 make 的依赖图里；增量编译时
    `fml_version.o` 不会因为版本号变化自动重编，这里显式作废旧对象。

    对象路径跟着源码目录走（`fml/<分类>/src/fml_version.c` 对应
    `out/<variant>/objects/fml/<分类>/src/fml_version.o`），所以按名字递归找，
    不写死某一层路径 —— 写死过一次，路径对不上就 FileNotFoundError 静默放过，
    版本号变化时编出的是上一次的对象。
    """
    root = ROOT / "out" / build_variant / "objects"
    if not root.is_dir():
        return
    for obj in root.rglob("fml_version.o"):
        try:
            obj.unlink()
        except FileNotFoundError:
            pass


def require_version_in_image(image: Path, expected: str) -> None:
    """编完立刻从 .bin 里读回 `.fw_version` 记录，版本不符就是失败构建。"""
    record = read_version_record(image)
    if record is None:
        raise SystemExit(
            f"{image} 里没有 FMLVER 版本记录：检查 fml/core/src/fml_version.c 的 .fw_version 段"
            "与链接脚本 KEEP 是否还在"
        )
    if record.version != expected:
        raise SystemExit(
            f"{image} 里的版本是 {record.version}，本次分配的是 {expected}："
            "旧对象没被重编，或链接拿错了版本宏"
        )
    print(f"版本校验 {record.version}（{image.name}）")


def reset_build_outputs() -> None:
    """全量重建前清掉 out 下的编译产物，保留日志、测试报告与临时工作区。

    `logs/` 与 `tests/` 是排查证据；`tmp/` 是人工放验证脚本、预览图的地方，
    从不参与链接。三者都不属于编译中间物，删掉只会让人重新造一遍。
    其余 `user*/`、`dts/` 以及误落在 `out/` 根目录的文件都删掉，避免旧产物
    参与本次构建。
    """
    out = ROOT / "out"
    if not out.is_dir():
        return
    print("清理 out 编译产物（保留 out/logs、out/tests、out/tmp）")
    for child in out.iterdir():
        if child.name in {"logs", "tests", "tmp"}:
            continue
        if child.is_dir() and not child.is_symlink():
            shutil.rmtree(child)
        else:
            child.unlink()


def build(
    *,
    skip_update: bool = False,
    variants: list[str] | None = None,
    slot: str = "a",
) -> None:
    if not skip_update:
        reset_build_outputs()
        generate.update()
    else:
        require_dtb()
    compiler = resolve_compiler()
    if compiler is None:
        raise SystemExit(
            "未找到 arm-none-eabi-gcc。请先运行: python3 scripts/build/build.py install-toolchain\n"
            "或安装系统包: sudo apt install gcc-arm-none-eabi binutils-arm-none-eabi"
        )
    info = generate.load_info()
    project_name = str(info.get("project_name", ROOT.name))
    require_version_token(project_name)
    version = allocate_next_version()
    print(f"固件版本 {project_name}_{version.text}")
    make_cmd = "make"
    make_argv: list[str] = []
    if host_os() == "win32":
        make_path = resolve_make()
        if make_path is None:
            raise SystemExit(
                "未找到 tool/build/win_x86_64/bin/make.exe。"
                "请运行: python scripts/build/build.py install-toolchain --make-only --from \"<Git>\\usr\\bin\""
            )
        make_cmd = str(make_path)
        tool_bin = find_toolchain_bin()
        make_argv.append(f"PROJECT_ROOT={ROOT.resolve().as_posix()}")
        if tool_bin is not None:
            sh = tool_bin / "sh.exe"
            if sh.is_file():
                make_argv.append(f"SHELL={_path_for_env(sh)}")
        make_argv.append(f"PYTHON={Path(sys.executable).as_posix()}")
    make_argv.append(f"FW_VERSION={version.text}")
    # Slot B 镜像：ld 用 DEFINED(__slot_origin) 兜底，make 里 SLOT=b 会补两个 --defsym。
    make_argv.append(f"SLOT={slot}")
    build_variants = list(variants) if variants else list(BUILD_VARIANTS)
    version_committed = False
    for variant in build_variants:
        opts = VARIANT_MAKE_OPTS[variant]
        print(f"编译 {variant}（OPT={opts['OPT']} DEBUG={opts['DEBUG']}）")
        drop_stale_version_objects(variant)
        result = subprocess.run(
            [
                make_cmd,
                "-C",
                str(ROOT),
                *make_argv,
                f"BUILD_VARIANT={variant}",
                f"OPT={opts['OPT']}",
                f"DEBUG={opts['DEBUG']}",
                "all",
            ],
            check=False,
            env=build_env(),
        )
        if result.returncode != 0:
            raise SystemExit(result.returncode)
        require_version_in_image(
            ROOT
            / "out"
            / variant
            / "objects"
            / "target"
            / f"{project_name}_{version.text}.bin",
            version.text,
        )
        if not version_committed:
            # 版本号按“成功产出”计数：第一档编过就落盘，避免第二档失败时
            # 这次已有镜像的版本号被下一次 build 重复使用。
            commit_version(version)
            version_committed = True
        set_build_variant(variant)
        copy_outputs()
    remove_msys_tmp()
    remove_stray_tool_tmp_dirs()
def clean() -> None:
    print("清理编译产物")
    makefile = ROOT / "Makefile"
    make_cmd = resolve_make() if host_os() == "win32" else shutil.which("make")
    if makefile.is_file() and make_cmd is not None:
        # 直接写 "make" 在 Windows 会抛 FileNotFoundError 并让 clean 半途而废（out/ 反而没删）。
        subprocess.run([str(make_cmd), "-C", str(ROOT), "clean"], check=False, env=build_env())
    out = ROOT / "out"
    if out.exists():
        shutil.rmtree(out)
    remove_stray_tool_tmp_dirs()
    print("已删除 out/")


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(
        description="生成 STM32 工程描述并编译。",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""\
子命令说明:
  update  扫描源码树，生成 Kconfig、Makefile、分档 defconfig 与 out/<variant>/.config；
          并由 docs/hardware/pinmap/gen_dts.py 生成 default / overlay dtsi，dtc 编成 fire.dtb
  build   默认先 update，再编译 userdebug + user；可加 --fast / --variant
  clean   删除 out/；并移除空的 tool/**/tmp（MSYS 副作用，正式临时目录为 out/msys-tmp）
  check   只读盘查：层边与环、DTB 与 elf .dtb 段一致性、关键符号是否在位（不改任何文件）
  status  打印唯一口径的工程读数（层边/节点/头/符号/API/两档尺寸），文档引用它而不是抄数字
  release 把最近一次 out/<档位>/release/<时间戳>/ 的四件套拷进 release/version/<日期>/<档位>/，
          并写 release/version/<日期>/RELEASE.txt（.hex/.map 转 LF；可加 --date YYYY-MM-DD）

示例:
  python3 scripts/build/build.py update
  python3 scripts/build/build.py build
  python3 scripts/build/build.py build --fast --variant userdebug
  python3 scripts/build/build.py clean
  python3 scripts/build/build.py check
  python3 scripts/build/build.py status
  python3 scripts/build/build.py release --date 2026-11-28

工具链环境: python3 scripts/build/build.py install-toolchain / set-buildenv
刷机环境见: python3 scripts/flash/flash.py
""",
    )
    parser.add_argument(
        "option",
        choices=(
            "build",
            "update",
            "clean",
            "check",
            "status",
            "release",
        ),
        metavar="{build|update|clean|check|status|release}",
        help="build 会先 update；update 只刷新 Kconfig / Makefile / defconfig 与 DTS 产物；"
             "check 只读盘查层引用/环与产物一致性；release 归档四件套",
    )
    parser.add_argument(
        "--fast",
        "--no-update",
        action="store_true",
        dest="fast",
        help="build 时跳过 update（仅改源码增量编译；改 Kconfig/defconfig/Makefile 勿用）",
    )
    parser.add_argument(
        "--variant",
        choices=BUILD_VARIANTS,
        metavar="VARIANT",
        help="build 时只编译指定档位（userdebug 或 user）；默认两档都编",
    )
    if argv is None:
        argv = sys.argv[1:]
    if not argv or argv[0] in ("-h", "--help"):
        parser.print_help()
        raise SystemExit(0 if argv and argv[0] in ("-h", "--help") else 2)
    env_dispatch = {
        "install-toolchain": install_toolchain_main,
        "set-buildenv": set_buildenv_main,
    }
    if argv[0] in env_dispatch:
        env_dispatch[argv[0]](argv[1:])
        return
    option = argv[0]
    rest = argv[1:]
    if option not in ("build", "update", "clean", "check", "status", "release"):
        parser.error(f"未知子命令: {option}")
    allowed = {
        "build": {"--fast", "--no-update", "--variant", "--slot"},
        "update": set(),
        "clean": set(),
        "check": set(),
        "status": set(),
        "release": {"--date"},
    }[option]
    skip_next = False
    for token in rest:
        if skip_next:
            skip_next = False
            continue
        if token in allowed:
            skip_next = token in ("--variant", "--date", "--slot")
            continue
        parser.error(f"{option} 不认识参数: {token}（可用: {' '.join(sorted(allowed)) or '无'}）")
    class Args:
        pass
    args = Args()
    args.option = option
    args.fast = "--fast" in rest or "--no-update" in rest
    variant = None
    if "--variant" in rest:
        idx = rest.index("--variant")
        if idx + 1 >= len(rest):
            parser.error("--variant 需要参数 userdebug 或 user")
        variant = rest[idx + 1]
        if variant not in BUILD_VARIANTS:
            parser.error(f"未知档位: {variant!r}")
    release_date = None
    if "--date" in rest:
        idx = rest.index("--date")
        if idx + 1 >= len(rest):
            parser.error("--date 需要参数 YYYY-MM-DD")
        release_date = rest[idx + 1]
    slot = "a"
    if "--slot" in rest:
        idx = rest.index("--slot")
        if idx + 1 >= len(rest):
            parser.error("--slot 需要参数 a 或 b")
        slot = rest[idx + 1]
        if slot not in ("a", "b"):
            parser.error(f"未知槽位: {slot!r}（可用 a / b）")
    if args.option == "build":
        build(
            skip_update=args.fast,
            variants=[variant] if variant else None,
            slot=slot,
        )
    elif args.option == "update":
        generate.update()
    elif args.option == "clean":
        clean()
    elif args.option == "check":
        import refcheck

        raise SystemExit(refcheck.run())
    elif args.option == "status":
        import refcheck

        raise SystemExit(refcheck.status())
    elif args.option == "release":
        raise SystemExit(make_release(release_date))
    else:
        parser.error(f"未知子命令: {args.option}")


if __name__ == "__main__":
    main()