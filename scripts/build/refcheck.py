"""只读盘查：层引用 / 环 / 产物一致性。

**不是门禁**。区别在三条：
  1. 只读 —— 不注入破坏、不模拟错误、不改任何一个文件；
  2. 不设基线数字 —— 层边处数变了不会失败，只打印并和 `LAYER_DEPENDENCIES` 的允许边对表；
  3. 可复现 —— 同一棵树跑两次输出一致，便于贴进分析记录。

判据：
  A. 层边：跨层 `#include` 的处数；越级（引用方不允许的层）直接判失败。
  B. 环：文件级 `#include` 图跑 Tarjan SCC；再把边折叠到层，查层级环。
     vendored（`osl/**/freertos/**`）内部引用不计入 —— 那是上游代码，改了会破坏整块升级。
  C. 产物：`out/dts/fire.dtb` 的 FDT magic、文件大小与 elf 里 `.dtb` 段跨度的 4 字节对齐、
     以及几个必须存在的公开符号。
  D. DTS 派生链：把 `gen_dts.py` 重跑到临时目录，与 `project/dts/` 的两份生成 dtsi 逐字节比；
     再用 `generate.build_dts_text()` 复算 `out/dts/fire.dts` 全文（含手写的
     `project/dts/fire_board.dtsi`）。抓的是「改了 pinmap 表 / 改了脚本或板级设备
     却没跑 update」——此时 dtsi、dts、dtb、elf 会一起停在旧坐标上，编译不报错。
  E. 头守卫：自研头（vendored 除外）必须有配对的 `#ifndef/#define`、末尾 `#endif`，且守卫名不重名。
     guard 重名时两个头互相屏蔽，症状是「明明 include 了却 undeclared」，且只在特定编译顺序下复现。
  F. 忽略规则双向：：`out/` 整目录（含 `out/<variant>/.config`）必须被
     `.gitignore` 覆盖；入库的只有源（defconfig、dtsi） —— 用
     `git check-ignore` 逐条问，不读 `.gitignore` 的字面形状。
  G. 公开命名：自研头声明/定义的函数与类型，层前缀只出现一次；`bsl_board_*`、`bsl_bsl_*` 判失败。
  H. API 面：自研头里的每条函数声明都必须在镜像 `nm` 里有符号（`--gc-sections` 会丢零调用函数）。

退出码：0 = 全部通过；1 = 有越级边 / 有环 / 产物不一致 / 派生链过期 / 守卫缺陷 / 命名前缀重复 / 忽略缺失 / 假 API。

用法：`python scripts/build/build.py check`（会先 ensure 工具链在 PATH；拿不到 nm 就跳过 C 的符号段）。
"""
from __future__ import annotations

import re
import struct
import subprocess
import sys
from pathlib import Path

_ROOT = Path(__file__).resolve().parents[2]
_PROJECT = _ROOT / "project"
if str(_PROJECT) not in sys.path:
    sys.path.insert(0, str(_PROJECT))
_SELF_LAYERS = ("apl", "fml", "bsl", "osl")
_REF_LAYERS = ("apl", "fml", "bsl", "osl", "hal")
_VENDORED = "freertos"


def _target_elf(variant: str = "userdebug") -> Path:
    """优先找带版本号的最新 ELF；没有时回退到无版本号的直编产物。"""
    import generate

    project_name = str(generate.load_info().get("project_name", generate.ROOT.name)).strip() or generate.ROOT.name
    target = _ROOT / "out" / variant / "objects" / "target"
    candidates = sorted(
        target.glob(f"{project_name}_*.elf"),
        key=lambda path: path.stat().st_mtime,
    )
    if candidates:
        return candidates[-1]
    return target / f"{project_name}.elf"

_INCLUDE_RE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')

_FDT_MAGIC = 0xd00dfeed

# 必须出现在镜像里的符号（各自代表一条已经修过的机制，少一个就说明那次修复被回退了）。
_REQUIRED_SYMBOLS = (
    "bsl_fdt_init",          # DTB 解析层被链进来
    "bsl_fdt_prop_flag",     # 极性按值判
    "bsl_core_init",         # bsl 核心节点链表/板级初始化入口
    "bsl_led_handle_init",   # LED 句柄初始化 + DTB 解析
    "fml_core_init",         # fml 核心节点链表入口，串 bsl core
    "fml_led_handle_init",   # fml 颜色控制入口
    "apl_core_init",         # apl 核心节点链表入口，串 fml
    "apl_led_register_task", # apl LED 组合入口：只注册任务，能力在 fml
    "fml_beep_init",         # fml 蜂鸣器能力入口
    "g_panic_record",        # panic 记录在 .noinit
    "g_fml_version_record",  # 版本回读记录在 .fw_version（回读命名靠它）
    "osl_panic_report",      # 故障播报唯一入口
)


def _is_vendored(path: Path) -> bool:
    return _VENDORED in path.parts


def _layer_of(path: Path) -> str | None:
    rel = path.relative_to(_ROOT)
    return rel.parts[0] if rel.parts[0] in _REF_LAYERS else None


def _collect_sources() -> list[Path]:
    out: list[Path] = []
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for p in base.rglob("*"):
            if p.suffix not in (".c", ".h") or not p.is_file():
                continue
            if _is_vendored(p):
                continue
            out.append(p)
    return out


def _header_owner_map() -> dict[str, str]:
    """头文件名 → 所属层。同层平时按 -I 直取，跨层时靠这张表判归属。"""
    owners: dict[str, str] = {}
    for layer in _REF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for p in base.rglob("*.h"):
            if not p.is_file() or _is_vendored(p):
                continue
            # 后写的覆盖同名前面的：hal 的 inc 在深层，不影响层归属判断
            owners.setdefault(p.name, layer)
    return owners


def _build_graph(sources: list[Path], owners: dict[str, str]):
    """返回 (层边计数, 文件级邻接表, 无法归属的头名)。"""
    by_name = {p.name: p for p in sources}
    edges: dict[tuple[str, str], int] = {}
    adj: dict[Path, set[Path]] = {p: set() for p in sources}
    unknown: list[str] = []

    for src in sources:
        layer = _layer_of(src)
        if layer is None:
            continue
        text = src.read_text(encoding="utf-8", errors="ignore")
        for line in text.splitlines():
            m = _INCLUDE_RE.match(line)
            if not m:
                continue
            inc = m.group(1)
            name = Path(inc).name
            if _VENDORED in Path(inc).parts:
                continue
            dst_layer = owners.get(name)
            if dst_layer is None:
                # 编译期 -I 能取到，但没有层归属（如 stdint.h / HAL 顶层头）
                if name in by_name:
                    dst = by_name[name]
                    if dst != src:
                        adj[src].add(dst)
                continue
            if dst_layer == layer:
                dst = by_name.get(name)
                if dst is not None and dst != src:
                    adj[src].add(dst)
                continue
            edges[(layer, dst_layer)] = edges.get((layer, dst_layer), 0) + 1
            dst = by_name.get(name)
            if dst is not None and dst != src:
                adj[src].add(dst)
    return edges, adj, unknown


def _tarjan_scc(adj: dict[Path, set[Path]]) -> list[list[Path]]:
    index: dict[Path, int] = {}
    low: dict[Path, int] = {}
    on_stack: dict[Path, bool] = {}
    stack: list[Path] = []
    counter = 0
    sccs: list[list[Path]] = []

    def strong(v: Path) -> None:
        nonlocal counter
        index[v] = counter
        low[v] = counter
        counter += 1
        stack.append(v)
        on_stack[v] = True
        for w in adj.get(v, ()):
            if w not in index:
                strong(w)
                low[v] = min(low[v], low[w])
            elif on_stack.get(w):
                low[v] = min(low[v], index[w])
        if low[v] == index[v]:
            comp: list[Path] = []
            while True:
                w = stack.pop()
                on_stack[w] = False
                comp.append(w)
                if w == v:
                    break
            sccs.append(comp)

    for v in adj:
        if v not in index:
            strong(v)
    return sccs


def _check_test_contract(problems: list[str], notes: list[str]) -> None:
    """H. 测试脚本引用的符号/硬件地址必须与当前镜像一致。

    `test.py` 的 `SYMS` 是运行态契约：符号不存在时 resolve_syms() 会直接退出，
    但 build/check 以前完全看不到，直到接上串口才暴露。`capture.py` 的 GPIO 地址
    同理：旧 GPIOB/PB0/PB1 报告会在当前 LED 硬件上给出错误结论。
    """
    test_py = _ROOT / "scripts" / "test" / "test.py"
    if not test_py.is_file():
        notes.append("跳过测试契约：test.py 不存在")
        return

    text = test_py.read_text(encoding="utf-8", errors="ignore")
    m = re.search(r"SYMS\s*:\s*dict\[str,\s*int\]\s*=\s*\{(.*?)\n\}", text, re.S)
    if m is None:
        problems.append("test.py 里找不到 SYMS 字典，无法校验运行态符号契约")
        return

    names = re.findall(r'"([A-Za-z_]\w*)"\s*:\s*\d+', m.group(1))
    if not names:
        problems.append("test.py 的 SYMS 为空或格式无法解析")
        return
    elf = _target_elf()
    defined = _nm_defs(elf) if elf.is_file() else None
    if defined is None:
        notes.append("跳过测试符号校验：userdebug ELF 或 arm-none-eabi-nm 不可用")
    else:
        missing = [n for n in names if n not in defined]
        if missing:
            problems.append(
                "test.py SYMS 引用了镜像里不存在的符号："
                + ", ".join(sorted(missing))
                + "；接上串口后 resolve_syms() 会在读符号阶段直接退出"
            )

    capture_py = _ROOT / "scripts" / "debug" / "capture.py"
    if capture_py.is_file():
        cap_text = capture_py.read_text(encoding="utf-8", errors="ignore")
        if "0x40020414" in cap_text:
            problems.append("capture.py 仍在采样 GPIOB 0x40020414；当前 LED 是 GPIOH 0x40021C14")
        if "0x40021C14" not in cap_text:
            problems.append("capture.py 没有使用 GPIOH ODR 0x40021C14，现场灯态会读错")


def _check_artifacts(problems: list[str]) -> list[str]:
    notes: list[str] = []
    dtb = _ROOT / "out" / "dts" / "fire.dtb"
    dts = _ROOT / "out" / "dts" / "fire.dts"
    if not dts.is_file():
        problems.append("缺 out/dts/fire.dts（先运行 python scripts/build/build.py update）")
    if not dtb.is_file():
        problems.append("缺 out/dts/fire.dtb（先运行 python scripts/build/build.py update）")
        return notes

    data = dtb.read_bytes()
    magic = struct.unpack(">I", data[:4])[0] if len(data) >= 4 else 0
    if magic != _FDT_MAGIC:
        problems.append(f"out/dts/fire.dtb 头部 magic={magic:#x}，不是 FDT（应为 {_FDT_MAGIC:#x}）")
    else:
        notes.append(f"out/dts/fire.dtb {len(data)} B，FDT magic 正确")

    elf = _target_elf()
    if not elf.is_file():
        notes.append("跳过 elf 校验：还没编过 userdebug")
        return notes
    syms = _nm_symbols(elf)
    if syms is None:
        notes.append("跳过派生物校验：PATH 里没有 arm-none-eabi-nm")
        return notes

    span = None
    if "_sdtb" in syms and "_edtb" in syms:
        span = syms["_edtb"] - syms["_sdtb"]

    # 内容边界必须精确等于文件大小：bsl_dtb_start/end 由 .incbin 两侧的标号定义，
    # 中间没有填充。段跨度 _sdtb/_edtb 含对齐填充，**不能**拿它直接对拍文件大小
    # （fire_dtb.s 里 `.align 4` 在 ARM as 语义下是 2^4 = 16 B，会把段尾推到 16 对齐）。
    if "bsl_dtb_start" not in syms or "bsl_dtb_end" not in syms:
        problems.append("elf 里找不到 bsl_dtb_start/bsl_dtb_end：DTB 没被 .incbin 链进来")
    else:
        content = syms["bsl_dtb_end"] - syms["bsl_dtb_start"]
        if content != len(data):
            problems.append(
                f"内嵌 DTB 内容 {content} B 与 out/dts/fire.dtb {len(data)} B 不一致"
            )
        else:
            pad = (span - content) if span is not None else 0
            notes.append(
                f"内嵌 DTB 内容 {content} B，与文件逐字节等长"
                + (f"；段跨度 {span} B = 内容 + {pad} B 对齐填充" if span else "")
            )

    missing = [s for s in _REQUIRED_SYMBOLS if s not in syms]
    if missing:
        problems.append("镜像缺关键符号：" + ", ".join(missing))
    else:
        notes.append(f"关键符号 {len(_REQUIRED_SYMBOLS)} 个全部在镜像")
    return notes


def _check_dts_chain(problems: list[str], notes: list[str]) -> None:
    """D. 派生链：xlsx → dtsi → fire.dts。

    gen_dts.py 重跑到临时目录（临时目录在系统 temp，不在树里），只做字节比较。
    跑不起来（缺 xlsx / 缺 openpyxl / 脚本失败）就跳过并说明，不判失败 —— 那是环境问题，
    不是树的问题。
    """
    import tempfile

    import generate

    here_dtsi = _ROOT / "project" / "dts"
    default_name = generate.PINMAP_DEFAULT_DTSI
    overlay_name = generate.PINMAP_OVERLAY_DTSI
    board_name = generate.BOARD_DTSI
    script = _ROOT / generate.PINMAP_SCRIPT

    if not here_dtsi.is_dir():
        problems.append("缺 project/dts 目录")
    else:
        try:
            with tempfile.TemporaryDirectory() as td:
                proc = subprocess.run(
                    [sys.executable, str(script), "--out", td],
                    capture_output=True,
                    text=True,
                    timeout=180,
                )
                if proc.returncode != 0:
                    raise RuntimeError(
                        (proc.stderr or proc.stdout).strip().splitlines()[-1:] or ["未知"]
                    )
                fresh = {n: (Path(td) / n).read_bytes() for n in (default_name, overlay_name)}
        except Exception as exc:  # noqa: BLE001 —— 任何打不开都只跳过
            notes.append(f"跳过 dtsi 新鲜度：gen_dts.py 未能重跑（{exc}）")
        else:
            stale = []
            for name, data in fresh.items():
                kept = here_dtsi / name
                if not kept.is_file():
                    problems.append(f"缺 project/dts/{name}")
                elif kept.read_bytes() != data:
                    stale.append(name)
            if stale:
                problems.append(
                    "dtsi 与 pinmap 表不同步：" + ", ".join(stale)
                    + "（改了 xlsx 或 gen_dts.py 后没跑 python scripts/build/build.py update）"
                )
            else:
                notes.append(f"两份生成 dtsi 与 pinmap 表逐字节一致（{len(fresh)} 个）")

    dts = _ROOT / "out" / "dts" / "fire.dts"
    if not dts.is_file():
        return  # 缺 dts 已在 C 里报过
    try:
        want = generate.build_dts_text(
            (here_dtsi / default_name).read_text(encoding="utf-8"),
            (here_dtsi / overlay_name).read_text(encoding="utf-8"),
            (here_dtsi / board_name).read_text(encoding="utf-8"),
        )
    except Exception as exc:  # noqa: BLE001
        notes.append(f"跳过 fire.dts 复算（{exc}）")
        return
    if want != dts.read_text(encoding="utf-8"):
        problems.append("out/dts/fire.dts 过期：与当前三份 dtsi 复算的结果不同（重跑 update）")
    else:
        notes.append("out/dts/fire.dts 由当前三份 dtsi（含 fire_board.dtsi）精确派生")


_GUARD_IFNDEF_RE = re.compile(r"^\s*#\s*ifndef\s+([A-Za-z_][A-Za-z0-9_]*)", re.MULTILINE)
_GUARD_DEFINE_RE = re.compile(r"^\s*#\s*define\s+([A-Za-z_][A-Za-z0-9_]*)", re.MULTILINE)


def _check_header_guards(problems: list[str], notes: list[str]) -> None:
    """E. 自研头的包含守卫。"""
    seen: dict[str, list[str]] = {}
    bad: list[str] = []
    count = 0
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for p in base.rglob("*.h"):
            if not p.is_file() or _is_vendored(p):
                continue
            count += 1
            text = p.read_text(encoding="utf-8", errors="ignore")
            m_if = _GUARD_IFNDEF_RE.search(text)
            m_def = _GUARD_DEFINE_RE.search(text)
            rel = p.relative_to(_ROOT).as_posix()
            if not m_if or not m_def or m_if.group(1) != m_def.group(1):
                bad.append(f"{rel}：没有配对的 #ifndef/#define 守卫")
                continue
            name = m_if.group(1)
            body = [ln.strip() for ln in text.splitlines() if ln.strip()]
            if not any(ln.startswith("#endif") for ln in body[-3:]):
                bad.append(f"{rel}：末尾三行内没有 #endif（守卫没闭合）")
            seen.setdefault(name, []).append(rel)
    dups = {k: v for k, v in seen.items() if len(v) > 1}
    for name, files in dups.items():
        bad.append(f"守卫名 {name} 重名：{', '.join(files)}")
    if bad:
        problems.extend(bad[:6])
        if len(bad) > 6:
            problems.append(f"…另有 {len(bad) - 6} 处守卫缺陷")
    else:
        notes.append(f"自研头 {count} 个守卫齐全且不重名")


_LOG_TAG_RE = re.compile(r'"\[(APL|FML|BSL|OSL|HAL)\]\["')
_LAYER_TAGS = {"apl": "APL", "fml": "FML", "bsl": "BSL", "osl": "OSL", "hal": "HAL"}


def _check_log_tags(problems: list[str], notes: list[str]) -> None:
    """H. 日志标签归属：`[层][` 字面量只能出现在本层目录。

    标签是给人看的"这行是谁打的"。跨层出现（比如 bsl 里写 `[APL][`）不会
    改动任何 include，层边查不出来，但会把人引到错误的目录去翻代码。既然
    四层前端都是"本层拼前缀"，就让这条约定变成可验证的：按目录查字面量。
    """
    bad: list[str] = []
    count = 0
    for layer, tag in _LAYER_TAGS.items():
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for p in base.rglob("*.c"):
            if not p.is_file() or _is_vendored(p):
                continue
            text = p.read_text(encoding="utf-8", errors="ignore")
            for m in _LOG_TAG_RE.finditer(text):
                count += 1
                if m.group(1) == tag:
                    continue
                line = text.count("\n", 0, m.start()) + 1
                rel = p.relative_to(_ROOT).as_posix()
                bad.append(
                    f"{rel}:{line} 打 [{m.group(1)}] 标签，但文件在 {layer}/（应为 [{tag}]）"
                )
    if bad:
        problems.extend(bad[:6])
        if len(bad) > 6:
            problems.append(f"…另有 {len(bad) - 6} 处标签归属不符")
    else:
        notes.append(f"日志标签 {count} 处，全部落在各自层目录")


# RCC_CSR 的 7 个复位标志 → osl_reset_cause_t 的枚举后缀（手册 RM0090 §6.3.21）。
# 少判一位、两位映射到同一个枚举、或顺序判反，都会让 panic 记录里的 reset=
# 说假话，而静态检查与复位回归都看不出来：复位回归只比 banner 与 RAM 不变量，
# 复位原因字段它不参与。
_RCC_RSTF_EXPECT: dict[str, str] = {
    "PORRSTF": "POWER_ON",
    "BORRSTF": "BOR",
    "PINRSTF": "PIN",
    "SFTRSTF": "SOFTWARE",
    "IWDGRSTF": "IWDG",
    "WWDGRSTF": "WWDG",
    "LPWRRSTF": "LOW_POWER",
}


def _strip_c_comments(text: str) -> str:
    """去掉 /* */ 与 //，保留字符串/字符字面量：按代码匹配，不按注释匹配。

    注释里逐条写着 `RCC_CSR_PORRSTF` 这些名字（解释为什么这么判），不剥就会
    把注释当成代码，漏判反而变成"通过"。
    """
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
            out.append(" ")
        elif text.startswith("//", i):
            j = text.find("\n", i + 2)
            i = n if j < 0 else j
            out.append(" ")
        elif text[i] in "\"'":
            quote = text[i]
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == quote:
                    j += 1
                    break
                j += 1
            out.append(text[i:j])
            i = j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def _check_reset_cause(problems: list[str], notes: list[str]) -> None:
    """I. 复位原因映射：`RCC->CSR` 的 7 个标志 ↔ `osl_reset_cause_t` 一一对应。

    三件事只有静态检查能守住：

    1. **七位齐全**。漏一位（比如 IWDGRSTF）时，看门狗复位会被记成
       `OSL_RESET_UNKNOWN`，panic 现场就失去"这次是谁咬的"这条信息；
    2. **一位一因**。两位映射到同一个枚举，后一条分支永远到不了；
    3. **判定顺序**。上电/欠压会同时置 PINRSTF（NRST 被拉低），POR 判在 PIN
       之后，上电就被记成"按了复位键"——顺序错了不会报错，只是答案静默变假。

    另加一条历史坑：`RCC_CSR_RMVF` 必须在所有判定之后才写。写在前面，标志被
    提前清掉，同一函数第二次进来（HAL_RCC_ClockConfig 还会再调一次
    HAL_InitTick）读到全零，`g_reset_cause` 被覆写成 UNKNOWN。
    """
    src = _ROOT / "osl" / "core" / "src" / "osl_boot.c"
    hdr = _ROOT / "osl" / "core" / "inc" / "osl_boot.h"
    if not src.is_file() or not hdr.is_file():
        notes.append("跳过复位原因校验：osl_boot.c/.h 不存在")
        return

    htext = _strip_c_comments(hdr.read_text(encoding="utf-8", errors="ignore"))
    enum_names = set(re.findall(r"\bOSL_RESET_([A-Z][A-Z0-9_]*)\s*=\s*\d+", htext))

    ctext = _strip_c_comments(src.read_text(encoding="utf-8", errors="ignore"))
    m = re.search(
        r"void\s+osl_reset_cause_capture\s*\(\s*void\s*\)\s*\{(.*?)\n\}",
        ctext,
        re.S,
    )
    if m is None:
        problems.append(
            "osl_boot.c 里找不到 osl_reset_cause_capture() 的函数体，"
            "复位原因映射无法校验（函数改名或定义形态变化时同步这里）"
        )
        return
    body = m.group(1)

    pairs = re.findall(
        r"csr\s*&\s*RCC_CSR_([A-Z]+)\s*\)\s*!=\s*0U\s*\)\s*\{\s*"
        r"g_reset_cause\s*=\s*OSL_RESET_([A-Z][A-Z0-9_]*)\s*;",
        body,
    )

    local: list[str] = []
    seen: dict[str, str] = {}
    for rsts, cause in pairs:
        if rsts in seen:
            local.append(
                f"复位原因映射重复：RCC_CSR_{rsts} 判了两次"
                f"（OSL_RESET_{seen[rsts]} 与 OSL_RESET_{cause}），后一条到不了"
            )
            continue
        seen[rsts] = cause
        expected = _RCC_RSTF_EXPECT.get(rsts)
        if expected is None:
            local.append(f"未知的复位标志 RCC_CSR_{rsts}：手册里没有这一位，或拼写错")
        elif cause != expected:
            local.append(
                f"RCC_CSR_{rsts} 映射到 OSL_RESET_{cause}，应为 OSL_RESET_{expected}"
            )

    missing = [k for k in _RCC_RSTF_EXPECT if k not in seen]
    if missing:
        local.append(
            "复位原因漏判："
            + "、".join(f"RCC_CSR_{k}" for k in missing)
            + "；这些位置位时会被记成 OSL_RESET_UNKNOWN"
        )
    cause_count: dict[str, int] = {}
    for _, cause in pairs:
        cause_count[cause] = cause_count.get(cause, 0) + 1
    for cause, cnt in cause_count.items():
        if cnt > 1:
            local.append(
                f"{cnt} 个复位标志都映射到 OSL_RESET_{cause}："
                f"至少有一个来源永远读不出来"
            )
    absent = [k for k in _RCC_RSTF_EXPECT.values() if k not in enum_names]
    if absent:
        local.append("枚举里缺复位来源：" + "、".join(f"OSL_RESET_{k}" for k in absent))
    if "UNKNOWN" not in enum_names:
        local.append("枚举里缺 OSL_RESET_UNKNOWN（复位标志全零时的兜底值）")

    order = [k for k, _ in pairs]
    for first, second, why in (
        ("PORRSTF", "PINRSTF", "上电会同时置 PINRSTF（NRST 被拉低）"),
        ("BORRSTF", "PINRSTF", "欠压掉电会同时置 PINRSTF"),
    ):
        if first in order and second in order and order.index(first) > order.index(second):
            local.append(
                f"复位原因判定顺序反了：{second} 判在 {first} 之前；{why}，"
                f"会把它记成按键复位"
            )

    rmvf = body.find("RCC_CSR_RMVF")
    if rmvf < 0:
        local.append(
            "osl_reset_cause_capture() 没有写 RCC_CSR_RMVF：旧标志会留到下一次复位，"
            "读不出新增的那一位"
        )
    else:
        last_rstf = max((body.rfind(f"RCC_CSR_{k}") for k in seen), default=-1)
        last_assign = body.rfind("g_reset_cause")
        if rmvf < last_rstf:
            local.append(
                "RCC_CSR_RMVF 写在复位标志判定之前：标志被提前清掉，后面判的都是零"
            )
        if rmvf < last_assign:
            local.append(
                "RCC_CSR_RMVF 写在 g_reset_cause 赋值之前：第二次进来读到全零 CSR，"
                "复位原因会被覆写成 UNKNOWN"
            )

    if local:
        problems.extend(local[:6])
        if len(local) > 6:
            problems.append(f"…另有 {len(local) - 6} 处复位原因问题")
    else:
        notes.append(
            f"复位原因映射 {len(seen)} 位与枚举一一对应，POR/BOR 先于 PIN，"
            f"RMVF 在判定之后（IWDGRSTF→OSL_RESET_IWDG）"
        )


_MUST_IGNORE = (
    "out/dts/fire.dts",       # 由 dtsi 合成，可随时重生成
    "out/dts/fire.dtb",       # 由 dtc 编译，且已 .incbin 进镜像
    "out/user/objects/",
    "out/userdebug/objects/",
    "out/tmp/",
    "out/msys-tmp/",            # MSYS 的 TMP，构建收尾删除，与人工工作区 out/tmp 分开
    "out/user/release/",        # 每次 build 的本地拷贝，按时间戳堆
    "out/userdebug/release/",
    "out/user/.config",         # 由 defconfig 生成，update 随时可再造
    "out/userdebug/.config",
)
# `out/` 整目录不入库（含定版配置）：它是纯本地产物区，入库的只有源
# （project/config/*_defconfig_*、project/dts/*.dtsi）。clone 后先跑一遍
# `python scripts/build/build.py update` 就再造出 .config 与 fire.dtb。


def _git_ignored(path: str) -> bool | None:
    """按 `.gitignore` 判定一条路径是否被忽略（路径不需要真实存在）。git 不可用返回 None。"""
    try:
        proc = subprocess.run(
            ["git", "check-ignore", "-q", path],
            cwd=str(_ROOT),
            capture_output=True,
            text=True,
            timeout=20,
        )
    except (FileNotFoundError, subprocess.SubprocessError):
        return None
    if proc.returncode == 0:
        return True
    if proc.returncode == 1:
        return False
    return None


_DECL_RE = re.compile(
    r"^(?!typedef\b)(?:extern\s+)?(?:const\s+|volatile\s+|static\s+|inline\s+)*"
    r"[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\([^;{]*?\)\s*;",
    re.M,
)

# 留在头里却允许不进镜像的名字。空 = 一条都不允许：声明了就得有符号，
# 否则 `nm` 查不到、调用方却以为能链上（`bsl_device_get` 第八轮就是这么删掉的）。
_API_ALLOWLIST: tuple[str, ...] = ()


def _nm_defs(elf: Path) -> set[str] | None:
    """镜像里**有定义**的符号名（排除 U = 未定义引用）。"""
    for exe in ("arm-none-eabi-nm", "arm-none-eabi-nm.exe"):
        try:
            out = subprocess.run(
                [exe, str(elf)], capture_output=True, text=True, timeout=30
            )
        except (FileNotFoundError, subprocess.SubprocessError):
            continue
        if out.returncode != 0:
            continue
        names: set[str] = set()
        for line in out.stdout.splitlines():
            parts = line.split()
            if len(parts) >= 3 and parts[1] in "TtDdBbRrWwVv":
                names.add(parts[2])
        return names
    return None


def _check_public_naming(problems: list[str], notes: list[str]) -> None:
    """公开符号的层前缀只能出现一次：bsl 后不再接 bsl_/board_。"""
    names: set[str] = set()
    bad: list[tuple[str, str]] = []

    def repeated_prefix(name: str, layer: str) -> bool:
        parts = name.split("_")
        if len(parts) < 2:
            return False
        if parts[1] == layer:
            return True
        return layer == "bsl" and parts[1] == "board"

    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        # 头不一定平铺在 <层>/inc 下：fml 按 core/hmi/storage 分类，各自带 inc。
        # 这里递归扫整层（vendored 除外），否则分层后 fml 会静默漏检。
        for h in sorted(base.rglob("*.h")):
            if not h.is_file() or _is_vendored(h):
                continue
            rel = h.relative_to(_ROOT).as_posix()
            text = h.read_text(encoding="utf-8", errors="ignore")
            text = re.sub(r"/\*[\s\S]*?\*/", "", text)
            for name in re.findall(r"\b((?:bsl|fml|apl|osl)_[a-z0-9_]+)(?=\s*\()", text):
                names.add(name)
                if repeated_prefix(name, layer):
                    bad.append((rel, name))
            for name in re.findall(r"\b((?:bsl|fml|apl|osl)_[a-z0-9_]+_t)\b", text):
                names.add(name)
                if repeated_prefix(name, layer):
                    bad.append((rel, name))
    # 源码里也扫一遍：防止只有定义、没进公开头的符号漏网。
    forbidden = ("bsl_board_", "bsl_bsl_", "fml_fml_", "apl_apl_", "osl_osl_")
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for src in sorted(base.rglob("*.c")):
            if not src.is_file() or _is_vendored(src):
                continue
            text = src.read_text(encoding="utf-8", errors="ignore")
            text = re.sub(r"/\*[\s\S]*?\*/", "", text)
            for token in forbidden:
                if token in text:
                    bad.append((src.name, token.rstrip("_")))
    if bad:
        seen = sorted(set(bad))
        problems.append("公开命名前缀重复：" + ", ".join(f"{n}（{h}）" for h, n in seen[:8]))
        if len(seen) > 8:
            problems.append(f"…另有 {len(seen) - 8} 个前缀重复符号")
    else:
        notes.append(f"公开命名前缀一致（{len(names)} 个函数/类型，层前缀只出现一次）")


def _check_api_surface(problems: list[str], notes: list[str]) -> None:
    """G. 头里声明的函数必须在镜像里有符号。

    `--gc-sections` 会把零调用的函数直接丢掉，而头文件仍然声明它 —— 编译、链接、
    `-Wmissing-prototypes` 全都沉默，只有 `nm` 查不到。这种"假 API"会让下一个人
    以为能力还在（`bsl_device_get` 就是这样：声明在 `bsl_device.h:46`，镜像里没有
    任何符号，第八轮删除）。
    """
    elf = _target_elf()
    if not elf.is_file():
        notes.append("跳过 API 面：还没编过 userdebug")
        return
    defined = _nm_defs(elf)
    if defined is None:
        notes.append("跳过 API 面：PATH 里没有 arm-none-eabi-nm")
        return

    # HAL / libc / FreeRTOS 回调不归自研头管，按前缀排除
    vendor_prefix = ("HAL_", "System", "osDelay", "osThread", "osKernel", "xTask",
                     "vApplication", "fault_entry", "assert_failed", "__", "_")
    declared: dict[str, str] = {}
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for h in base.rglob("*.h"):
            if not h.is_file() or _is_vendored(h):
                continue
            rel = h.relative_to(_ROOT).as_posix()
            text = h.read_text(encoding="utf-8", errors="ignore")
            for m in _DECL_RE.finditer(text):
                name = m.group(1)
                if name == "void" or name.startswith(vendor_prefix):
                    continue
                declared.setdefault(name, rel)

    missing = [n for n in declared if n not in defined and n not in _API_ALLOWLIST]
    if missing:
        for n in sorted(missing)[:8]:
            problems.append(f"头里声明但镜像无符号：{n}（{declared[n]}）；零调用请删声明，别留假 API")
        if len(missing) > 8:
            problems.append(f"…另有 {len(missing) - 8} 个")
    else:
        notes.append(f"API 面一致：自研头声明 {len(declared)} 个函数，全部在镜像里有符号")


def _check_ignore_rules(problems: list[str], notes: list[str]) -> None:
    """F. 忽略规则：`out/` 整目录（含 `out/<variant>/.config`）必须被 `.gitignore` 覆盖。

    `out/` 是纯本地产物区：objects/、release/<时间戳>/、tmp/、dts/、tests/、<档位>/.config
    全都不入库，clone 后跑一次 `python scripts/build/build.py update` 即可再造。这里逐条问
    `git check-ignore` 的真相，不问 `.gitignore` 长什么样。
    """
    probe = _git_ignored(_MUST_IGNORE[0])
    if probe is None:
        notes.append("跳过忽略规则校验：git 不可用")
        return

    leaked = [p for p in _MUST_IGNORE if _git_ignored(p) is False]
    for p in leaked:
        problems.append(f"{p} 没有被忽略：out/ 的产物会被提交")
    if not leaked:
        notes.append(f"忽略规则正确：out/ 的 {len(_MUST_IGNORE)} 条产物路径全部被忽略")


def _nm_symbols(elf: Path) -> dict[str, int] | None:
    for exe in ("arm-none-eabi-nm", "arm-none-eabi-nm.exe"):
        try:
            out = subprocess.run(
                [exe, str(elf)], capture_output=True, text=True, timeout=30
            )
        except (FileNotFoundError, subprocess.SubprocessError):
            continue
        if out.returncode != 0:
            continue
        syms: dict[str, int] = {}
        for line in out.stdout.splitlines():
            parts = line.split()
            if len(parts) >= 3:
                try:
                    syms[parts[2]] = int(parts[0], 16)
                except ValueError:
                    continue
        return syms
    return None


def run() -> int:
    import generate

    problems: list[str] = []
    notes: list[str] = []

    sources = _collect_sources()
    owners = _header_owner_map()
    edges, adj, _ = _build_graph(sources, owners)

    # A. 层边 + 越级
    total = sum(edges.values())
    order = sorted(edges.items(), key=lambda kv: (-kv[1], kv[0]))
    notes.append(f"层边 {total} 处：" + "，".join(f"{a}→{b} {n}" for (a, b), n in order))

    allowed = {k: tuple(v) for k, v in generate.LAYER_DEPENDENCIES.items()}
    for (src, dst), n in order:
        if dst not in allowed.get(src, ()):
            problems.append(
                f"越级引用 {src}→{dst} {n} 处（{src} 只允许 {', '.join(allowed.get(src, ()))}）"
            )

    # B. 环
    folded: dict[str, set[str]] = {}
    for (src, dst) in edges:
        folded.setdefault(src, set()).add(dst)
    sccs = _tarjan_scc(adj)
    real_scc = [c for c in sccs if len(c) > 1]
    if real_scc:
        names = [" <-> ".join(sorted(p.name for p in comp[:4])) for comp in real_scc[:3]]
        problems.append(f"文件级有环：{len(real_scc)} 组，例如 {names}")
    else:
        notes.append(f"文件级无环（{len(adj)} 个节点，{len(sccs)} 个强连通分量）")

    # 层级环：从 folded 上做一次 DFS 找回到自身
    def has_layer_cycle() -> list[str]:
        state: dict[str, int] = {}
        path: list[str] = []
        found: list[str] = []

        def visit(u: str) -> None:
            state[u] = 1
            path.append(u)
            for v in folded.get(u, ()):
                if state.get(v) == 1:
                    found.append(" → ".join(path[path.index(v):] + [v]))
                elif state.get(v, 0) == 0:
                    visit(v)
            path.pop()
            state[u] = 2

        for u in folded:
            if state.get(u, 0) == 0:
                visit(u)
        return found

    cycles = has_layer_cycle()
    if cycles:
        problems.append("层间有环：" + "；".join(cycles))
    else:
        notes.append("层间无环（允许边构成 DAG）")

    # C. 产物
    notes.extend(_check_artifacts(problems))

    # D / E / F / G
    _check_dts_chain(problems, notes)
    _check_header_guards(problems, notes)
    _check_public_naming(problems, notes)
    _check_ignore_rules(problems, notes)
    _check_api_surface(problems, notes)
    _check_log_tags(problems, notes)
    _check_reset_cause(problems, notes)
    _check_test_contract(problems, notes)

    print("== 只读盘查（不是门禁，不改任何文件） ==")
    for n in notes:
        print(f"  · {n}")
    if problems:
        print("== 不通过 ==")
        for p in problems:
            print(f"  ! {p}")
        return 1
    print("== 通过 ==")
    return 0


if __name__ == "__main__":
    sys.exit(run())
