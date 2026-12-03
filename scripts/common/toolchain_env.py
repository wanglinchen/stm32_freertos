"""工具链定位、环境注入与下载/解压。

从 ``scripts/build/build.py`` 拆出，供 ``build``、``flash``、``debug`` 共用。
本模块只依赖标准库，不导入 ``build`` / ``generate``，避免刷机入口被构建链绑住。
"""
from __future__ import annotations

import os
import platform
import shutil
import sys
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tool"
TOOLCHAIN = TOOL / "build"

ENV_TOOLCHAIN_ROOT = "STM32_TOOLCHAIN_ROOT"
ENV_TOOLCHAIN_PREFIX = "STM32_TOOLCHAIN_PREFIX"

DOWNLOAD_RETRIES = 3

_HOST_DIR = {
    "win32": "win_x86_64",
    "linux": "linux_x86_64",
}


def host_os() -> str:
    return "win32" if sys.platform == "win32" else "linux"


def host_toolchain_dirname() -> str:
    return _HOST_DIR[host_os()]


def host_arch() -> str:
    machine = platform.machine().lower()
    if machine in ("x86_64", "amd64"):
        return "x86_64"
    if machine in ("aarch64", "arm64"):
        return "aarch64"
    raise SystemExit(f"不支持的 CPU 架构: {platform.machine()}")


def gcc_candidates(bin_dir: Path) -> tuple[Path, ...]:
    if host_os() == "win32":
        return (bin_dir / "arm-none-eabi-gcc.exe",)
    return (bin_dir / "arm-none-eabi-gcc",)


def _has_gcc(bin_dir: Path) -> bool:
    for gcc in gcc_candidates(bin_dir):
        if gcc.is_file():
            if host_os() == "win32":
                return True
            return os.access(gcc, os.X_OK)
    return False


def find_toolchain_root() -> Path | None:
    if not TOOLCHAIN.is_dir():
        return None
    candidates: list[Path] = [TOOLCHAIN / host_toolchain_dirname()]
    if host_os() == "win32":
        extras = sorted(
            (p for p in TOOLCHAIN.glob("arm-gnu-toolchain-*") if "mingw" in p.name),
            reverse=True,
        )
    else:
        extras = sorted(TOOLCHAIN.glob("arm-gnu-toolchain-*"), reverse=True)
    candidates.extend(extras)
    for root in candidates:
        if _has_gcc(root / "bin"):
            return root
    return None


def find_toolchain_bin() -> Path | None:
    root = find_toolchain_root()
    if root is None:
        return None
    return root / "bin"


def resolve_gcc() -> Path | None:
    bin_dir = find_toolchain_bin()
    if bin_dir is None:
        return None
    for gcc in gcc_candidates(bin_dir):
        if gcc.is_file():
            return gcc
    return None


def resolve_make() -> Path | None:
    if host_os() == "win32":
        bin_dir = find_toolchain_bin()
        if bin_dir is None:
            return None
        make = bin_dir / "make.exe"
        return make if make.is_file() else None
    which = shutil.which("make")
    return Path(which) if which else None


def path_for_env(path: Path) -> str:
    return path.resolve().as_posix()


_path_for_env = path_for_env


def msys_tmp_dir() -> Path:
    """MSYS 的 TMP 落在独立目录，不与人工工作区 `out/tmp/` 混用。

    以前两者共用 `out/tmp`：构建收尾的 remove_msys_tmp() 会把整个目录删掉，
    人手放在里面的验证脚本、预览图一并消失。TMP 只需要一个能随时清空的
    暂存处，没必要占着 `out/tmp` 这个名字。
    """
    return ROOT / "out" / "msys-tmp"


def ensure_msys_tmp() -> Path | None:
    if host_os() != "win32":
        return None
    tmp = msys_tmp_dir()
    tmp.mkdir(parents=True, exist_ok=True)
    return tmp


def remove_msys_tmp() -> None:
    if host_os() != "win32":
        return
    tmp = msys_tmp_dir()
    if tmp.is_dir():
        shutil.rmtree(tmp, ignore_errors=True)


def remove_stray_tool_tmp_dirs() -> None:
    """MSYS 在未注入 TMP=out/msys-tmp 时可能在 tool/ 下留下空 tmp/，构建收尾可安全删掉。"""
    for rel in (
        ("tool", "tmp"),
        ("tool", "build", "win_x86_64", "tmp"),
        ("tool", "build", "linux_x86_64", "tmp"),
    ):
        path = ROOT.joinpath(*rel)
        if not path.is_dir():
            continue
        try:
            if any(path.iterdir()):
                continue
            path.rmdir()
        except OSError:
            pass


def _prepend_path(merged: dict[str, str], bin_dir: Path) -> None:
    path_key = "Path" if host_os() == "win32" and "Path" in merged else "PATH"
    if path_key not in merged and host_os() == "win32":
        path_key = "PATH"
    merged[path_key] = path_for_env(bin_dir) + os.pathsep + merged.get(path_key, "")


def apply(env: dict[str, str] | None = None) -> dict[str, str]:
    """在 env 上写入 STM32_TOOLCHAIN_* 并将工具链 bin 置于 PATH 最前。"""
    merged = dict(os.environ if env is None else env)
    root = find_toolchain_root()
    if root is None:
        return merged
    bin_dir = root / "bin"
    merged[ENV_TOOLCHAIN_ROOT] = path_for_env(root)
    merged[ENV_TOOLCHAIN_PREFIX] = path_for_env(bin_dir / "arm-none-eabi-")
    _prepend_path(merged, bin_dir)
    if host_os() == "win32":
        sh = bin_dir / "sh.exe"
        if sh.is_file():
            merged["SHELL"] = path_for_env(sh)
        merged.setdefault("MSYS2_ARG_CONV_EXCL", "*")
        merged.setdefault("MSYS2_ENV_CONV_EXCL", "*")
        tmp = ensure_msys_tmp()
        if tmp is not None:
            tmp_s = path_for_env(tmp)
            merged["TMP"] = tmp_s
            merged["TEMP"] = tmp_s
    return merged


def resolve_gdb() -> Path | None:
    bin_dir = find_toolchain_bin()
    if bin_dir is None:
        return None
    name = "arm-none-eabi-gdb.exe" if host_os() == "win32" else "arm-none-eabi-gdb"
    candidate = bin_dir / name
    return candidate if candidate.is_file() else None


def _print_bash(env: dict[str, str]) -> None:
    root = env.get(ENV_TOOLCHAIN_ROOT)
    prefix = env.get(ENV_TOOLCHAIN_PREFIX)
    path = env.get("PATH", "")
    if root:
        print(f'export {ENV_TOOLCHAIN_ROOT}="{root}"')
        print(f'export {ENV_TOOLCHAIN_PREFIX}="{prefix}"')
    if path:
        print(f'export PATH="{path}"')


def _print_powershell(env: dict[str, str]) -> None:
    root = env.get(ENV_TOOLCHAIN_ROOT)
    prefix = env.get(ENV_TOOLCHAIN_PREFIX)
    path = env.get("PATH", "")
    if root:
        print(f'$env:{ENV_TOOLCHAIN_ROOT}="{root}"')
        print(f'$env:{ENV_TOOLCHAIN_PREFIX}="{prefix}"')
    if path:
        print(f'$env:PATH="{path}"')


def download(url: str, dest: Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(dest.suffix + ".part")
    req = urllib.request.Request(
        url,
        headers={"User-Agent": "stm32f429-build/1.0"},
    )
    with urllib.request.urlopen(req, timeout=300) as response:
        total = int(response.headers.get("Content-Length", 0))
        done = 0
        chunk = 1024 * 1024
        with tmp.open("wb") as out:
            while True:
                block = response.read(chunk)
                if not block:
                    break
                out.write(block)
                done += len(block)
                if total:
                    pct = done * 100 // total
                    print(
                        f"\r  已下载 {done // (1024 * 1024)} / {total // (1024 * 1024)} MiB ({pct}%)",
                        end="",
                        flush=True,
                    )
        print()
    tmp.replace(dest)


def download_with_retries(urls: tuple[str, ...], dest: Path) -> None:
    last_error: Exception | None = None
    for url in urls:
        for attempt in range(1, DOWNLOAD_RETRIES + 1):
            try:
                print(f"下载 {url}" + (f"（第 {attempt} 次）" if attempt > 1 else ""))
                download(url, dest)
                return
            except (urllib.error.URLError, TimeoutError, OSError) as exc:
                last_error = exc
    raise SystemExit(f"下载失败: {last_error}") from last_error


def extract_zip(archive: Path, dest_dir: Path) -> None:
    dest_dir.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as zf:
        zf.extractall(path=dest_dir)
