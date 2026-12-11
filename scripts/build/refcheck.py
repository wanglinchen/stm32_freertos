"""只读盘查：层引用 / 环 / 产物一致性 / 体积预算。

**只读门禁**：不对源码注入破坏、不模拟错误、不改任何文件；但读数一类越线就判失败。三条性质：
  1. 只读 —— 不写工作树（临时文件都在 `out/`）；
  2. 结构数字不设基线 —— 层边处数变了不会失败，只打印并与 `LAYER_DEPENDENCIES` 的允许边对表；
     体积则相反：上限只在 `project/config/size_budget.json` 一处，涨体积必须同时抬预算（O 段），
     于是 review 一定看得见"这次从哪块余量里拿的"；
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
  O. 体积预算：`userdebug` / `user` 两档的 text/data/bss 与 `out/dts/fire.dtb` 各自不超过
     `project/config/size_budget.json` 的上限；只编一档时另一档按"未构建"跳过，不算问题。

退出码：0 = 全部通过；1 = 有越级边 / 有环 / 产物不一致 / 派生链过期 / 守卫缺陷 / 命名前缀重复 / 忽略缺失 / 假 API / 功能模块链接根缺失 / 体积超预算。

用法：`python scripts/build/build.py check`（会先 ensure 工具链在 PATH；拿不到 nm 就跳过 C 的符号段）。
"""
from __future__ import annotations

import json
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


def _check_board_silence(problems: list[str], notes: list[str]) -> None:
    """蜂鸣器两条机制都只有一处实现，改回去不会编译报错，只能源码级兜住。"""
    sys_init = _ROOT / "hal" / "chip" / "startup" / "src" / "system_stm32f4xx.c"
    panic = _ROOT / "osl" / "panic" / "src" / "osl_panic.c"
    for path in (sys_init, panic):
        if not path.is_file():
            problems.append(f"缺 {path.relative_to(_ROOT).as_posix()}（蜂鸣器判据无法核对）")
            return

    sys_text = _strip_c_comments(sys_init.read_text(encoding="utf-8", errors="ignore"))
    if "board_early_beep_quiet" not in sys_text or "GPIOI->BSRR" not in sys_text:
        problems.append("SystemInit 里没有把 PI11 压成输出低（board_early_beep_quiet 被删/被改）")
    elif sys_text.count("board_early_beep_quiet") < 2:
        problems.append("board_early_beep_quiet 只有定义、没有被 SystemInit 调用")
    else:
        notes.append("上电静默：SystemInit 最早处把 PI11 写成输出低")

    panic_text = _strip_c_comments(panic.read_text(encoding="utf-8", errors="ignore"))
    if "PANIC_BEEP_BEATS" not in panic_text or "beat < PANIC_BEEP_BEATS" not in panic_text:
        problems.append("panic 停机环的蜂鸣没有上限（PANIC_BEEP_BEATS 判据缺失）")
    elif re.search(r"for\s*\(\s*;\s*;\s*\)\s*\{\s*panic_beep_on", panic_text):
        problems.append("panic 停机环里仍有无限 1 Hz 蜂鸣（for(;;) 直接 panic_beep_on）")
    else:
        notes.append(f"故障蜂鸣有上限：PANIC_BEEP_BEATS 声后只闪灯")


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


_DTS_QUOTED_RE = re.compile(r'"([^"]*)"')

# 顶层"容器节点"：只用来装子节点，本身不是设备事实，不要求有消费者。
# soc（simple-bus）下面的 gpio/tim/usart 控制器属于芯片层，子节点按需被
# phandle 引用（<&gpioh ...>），不在本判据的"顶层"范围内。
_DTS_CONTAINER_COMPAT = {"simple-bus"}


def _dts_top_nodes(text: str) -> list[dict]:
    """解析 **根节点下一层** 的设备节点：返回 [{name, label, compat}]。

    只做这个深度是刻意的：顶层节点是"板级事实"的入口（换板就换这几段），
    而子节点（led-r / key-key1 / at24c02）是父节点的内部结构，被父驱动按
    子节点顺序/名称读取，不单独要求 compatible 字面量出现在 .c 里
    （否则 "brd,gpio-led" 会被 "brd,gpio-leds" 的前缀关系弄成假阳性）。

    解析方式是最小状态机而不是正则套正则：DTS 里节点/属性/注释混排，
    按 '{' '}' ';' 走一遍深度，比一堆贪婪正则更不容易错。注释先剥掉
    （注释里出现花括号会让深度全错）。
    """
    text = re.sub(r"//[^\n]*", "", text)
    text = re.sub(r"/\*[\s\S]*?\*/", "", text)
    root = re.search(r"/\s*{", text)
    if root is None:
        return []

    nodes: list[dict] = []
    depth = 1
    buf = ""
    cur: dict | None = None
    for ch in text[root.end():]:
        if ch == "{":
            header = buf.strip()
            if depth == 1:
                label = None
                name = header
                if ":" in header:
                    label, name = (x.strip() for x in header.split(":", 1))
                cur = {"name": name, "label": label, "compat": []}
                nodes.append(cur)
            depth += 1
            buf = ""
        elif ch == "}":
            depth -= 1
            buf = ""
            cur = None
            if depth == 0:
                break
        elif ch == ";":
            stmt = buf.strip()
            # 只收顶层节点自己这一层的属性（depth 2 = 刚进节点体）。
            if cur is not None and depth == 2 and stmt.startswith("compatible"):
                cur["compat"].extend(_DTS_QUOTED_RE.findall(stmt))
            buf = ""
        else:
            buf += ch
    return nodes


def _check_dts_consumption(problems: list[str], notes: list[str], dts_text: str) -> None:
    """D1. 顶层设备节点必须有消费者。

    `brd,board-clocks` 这个先例：节点写在 DTS 里、生成 DTB、进镜像，但没有任何
    .c 读它——换板改 clocks 节点不会改变任何行为，而"改引脚只改 DTS"的说法
    在时钟这一格是假的。这条判据把"节点存在但没人读"变成 check 失败，
    而不是等换板后上板才发现频率不对。
    """
    nodes = _dts_top_nodes(dts_text)
    if not nodes:
        problems.append("out/dts/fire.dts 里解析不出根节点下的设备节点")
        return

    literals: set[str] = set()
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for p in base.rglob("*.c"):
            if not p.is_file() or _is_vendored(p):
                continue
            text = p.read_text(encoding="utf-8", errors="ignore")
            text = re.sub(r"/\*[\s\S]*?\*/", "", text)
            literals.update(_DTS_QUOTED_RE.findall(text))

    orphans: list[str] = []
    checked = 0
    for node in nodes:
        compat = [c for c in node["compat"] if c not in _DTS_CONTAINER_COMPAT]
        if not compat:
            continue
        checked += 1
        if any(c in literals for c in compat):
            continue
        label = node["label"]
        if label is not None and f"<&{label}>" in dts_text:
            continue
        orphans.append(f"{node['name']}（{', '.join(compat)}）")

    if orphans:
        problems.append(
            "顶层设备节点没有消费者：" + "，".join(orphans[:6])
            + f"（.c 里没有该 compatible 字符串，也没有 <&label> 引用；"
              f"节点进了 DTB 却没人读，换板时这条事实静默失效）"
        )
    else:
        notes.append(
            f"顶层设备节点 {checked} 个全部有消费者"
            "（compatible 字符串或 <&label> 的 phandle 引用）"
        )


def _check_dts_clock_match(problems: list[str], notes: list[str], dts_text: str) -> None:
    """D2. 时钟事实的两份来源必须相等：DTB clocks 节点 ↔ HAL 编译期常量。

    晶振频率是全工程唯一"必须编译期可知、又写在 DTS 里"的事实：HSE_VALUE 被
    hal_rcc 用来算 PLL，不能挪到 DTB；而 DTS 那份是换板时唯一会被改的。
    两份对不上时，编译、链接、check、体积全绿，上板整机跑在错频率——
    所以这条判据只看这一对数，且必须逐字节相等。
    """
    hal_conf = _ROOT / "hal" / "periph" / "inc" / "stm32f4xx_hal_conf.h"
    if not hal_conf.is_file():
        problems.append("缺 hal/periph/inc/stm32f4xx_hal_conf.h，无法核对 HSE_VALUE/LSE_VALUE")
        return
    conf = hal_conf.read_text(encoding="utf-8", errors="ignore")

    pairs = (
        ("hse-frequency", "HSE_VALUE"),
        ("lse-frequency", "LSE_VALUE"),
    )
    bad: list[str] = []
    read: list[str] = []
    for dts_name, macro in pairs:
        m_dts = re.search(rf"{dts_name}\s*=\s*<(\d+)>", dts_text)
        m_hal = re.search(
            rf"^\s*#\s*define\s+{macro}\s+(\d+)U?\b", conf, re.MULTILINE
        )
        if m_dts is None:
            bad.append(f"fire.dts 里没有 {dts_name}（clocks 节点缺属性）")
            continue
        if m_hal is None:
            bad.append(f"stm32f4xx_hal_conf.h 里找不到 {macro} 的数值")
            continue
        dts_hz = int(m_dts.group(1))
        hal_hz = int(m_hal.group(1))
        if dts_hz != hal_hz:
            bad.append(f"{dts_name}={dts_hz} 与 {macro}={hal_hz} 不一致")
        else:
            read.append(f"{dts_name}={dts_hz}")

    if bad:
        problems.append(
            "板级时钟事实两份不一致：" + "；".join(bad)
            + "（改板要同时改 project/dts 的 clocks 节点与 stm32f4xx_hal_conf.h，"
              "上板还会被 bsl_clock_check() 拦成 boot_stage=2）"
        )
    else:
        notes.append("板级时钟事实一致：" + "，".join(read) + "（DTB ↔ stm32f4xx_hal_conf.h）")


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
    dts_text = dts.read_text(encoding="utf-8")
    if want != dts_text:
        problems.append("out/dts/fire.dts 过期：与当前三份 dtsi 复算的结果不同（重跑 update）")
    else:
        notes.append("out/dts/fire.dts 由当前三份 dtsi（含 fire_board.dtsi）精确派生")

    # 节点↔消费者的对应关系与时钟事实的两份一致性：两者都只依赖 fire.dts 文本，
    # 放在派生链之后立刻核（此刻文本已经确认是最新的）。
    _check_dts_consumption(problems, notes, dts_text)
    _check_dts_clock_match(problems, notes, dts_text)

    # panic 播报常量头同样由 fire.dts 派生，而且它躺在源树里（入库保存）——
    # 过期最难发现：改板后忘了 update，编译照样通过，只是 panic 会点亮旧引脚。
    # 所以这里按生成器的同一份函数复算，逐字节比对。
    panic_hw = _ROOT / "osl" / "panic" / "inc" / "board_panic_hw.h"
    if not panic_hw.is_file():
        problems.append(
            "缺 osl/panic/inc/board_panic_hw.h（python scripts/build/build.py update 生成）"
        )
    elif panic_hw.read_text(encoding="utf-8") != generate.panic_hw_header_text(
        dts.read_text(encoding="utf-8")
    ):
        problems.append(
            "osl/panic/inc/board_panic_hw.h 过期：与 fire.dts 复算的 panic 常量不同（重跑 update）"
        )
    else:
        notes.append("board_panic_hw.h 与 fire.dts 的 leds / beep 节点逐字节一致")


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


# 纯头白名单：允许"只有头、没有同名 .c"的自研头，每一条都要写清理由。
# 判据是「谁在用」：要么是跨模块共用的内联小工具，要么是列举式常量，要么是
# 被工具链 -include 注入的守卫，要么是「接口与唯一实现同在入口 TU」——其余头
# 都必须能对上同名源文件。
_HEADER_ONLY_OK = {
    "fml/storage/inc/fml_vfs_util.h": "跨模块共用的 /dev 节点读写内联工具",
    "bsl/core/inc/bsl_err.h": "错误码枚举，没有实现",
    "osl/core/inc/FreeRTOSConfig.h": "FreeRTOS 约定的配置头名",
    "osl/core/inc/osl_alloc_guard.h": "靠 -include 注入的 poison 守卫",
    "osl/panic/inc/board_panic_hw.h": (
        "生成物（update 从 fire.dts 的 leds/beep 算出来，refcheck F 段复算比对），"
        "只有宏与一张 static const 引脚表，没有实现"
    ),
}

# 源文件白名单：允许"只有 .c、没有同名 .h"。
_SOURCE_ONLY_OK: dict[str, str] = {}

# 大文件判定：> _BIG_FILE_LINES 只是"该看一眼"的信号，不是"必须拆"。
# 拆不拆的判据是「同一文件里有没有两条以上互不共用状态的职责」——拆开要把
# 游标、错误码这类共享状态外置成新结构体时，行数降了、内聚性也降了，属于为了
# 凑数字改代码。所以超阈值文件只有两条合法出路：拆掉，或在这里登记"已判定不拆"
# 的理由。机器只能保证"每个超阈值文件都被判过一次"，判得对不对写在理由里。
_BIG_FILE_LINES = 600
_BIG_FILE_OK = {
    "bsl/bus/src/bsl_sd.c": (
        "SD 记忆卡与 SDIO 功能卡（AP6181）共用同一个 SDIO 外设、同一套寄存器与同一条"
        "命令引擎：sd_cmd / sd_wait_flag / sd_parse_gpio 是两者唯一的底座，"
        "卡的识别流程（CMD0/CMD5/CMD3/CMD7）也要在同一份状态机上跑，"
        "中间还有「CMD0 归还总线」的时序约定（探测必须跑在 sd 卡初始化之前）。"
        "拆成 bsl_sd.c + bsl_sd_io.c 就要把这三段静态底层连同板级常量一起外置，"
        "再把「谁先谁后」写成注释之外的约定，属于拿可读性换行数。"
        "若将来真接上 BCM43362 的固件下载与 F2 数据通路，再按「命令引擎 / 存储卡 / IO 卡」三段拆。"
    ),
    "fml/comm/src/fml_shell.c": (
        "shell 是缩微 /dev 控制台：IO 底座 → 路径底座 → Tab 补全 → logcat → "
        "命令集 → REPL 六段单向依赖，合起来约 1.3 k 行、一个人一次能读完。"
        "拆开时同一份「目录是合成出来的」语义曾在 cmd 与 complete 两处各写一遍，"
        "每段还要一对头文件与 include 判定；新增命令只改「命令集」那一段，"
        "边界成本高于拆分的收益。若未来命令数翻倍或多路 UART 各要一个 shell 实例，"
        "再按「命令集 / 编辑器」两段拆。"
    ),
    "bsl/core/src/bsl_fdt.c": (
        "DTB 头/结构体校验 → 节点遍历 → 属性查找是同一条链，三段共用校验后的指针"
        "游标与同一个错误码出口；拆开要把游标与错误码外置成新结构体，只换来行数达标。"
        "未来加 overlay 或 phandle 缓存时再按「解析 / 查询」两段拆。"
    ),
    "fml/comm/src/fml_sd_fat.c": (
        "FAT32 只读：MBR/BPB 解析 → 簇链游标 → 目录遍历 → 文件 CRC32 → 节点回调，"
        "五段共用同一个 mount 结构、同一块 512 B 缓冲和同一套板上偏移常量；"
        "拆开就得把 s_fat、缓冲地址与六个内部函数提升成头里的伪 API，"
        "等于把「卡上布局只有一处定义」这个唯一优点拆散。"
        "未来若加 FAT32 写入或 exFAT，再按「只读解析 / 写入」两段拆。"
    ),
}


def _check_file_shape(problems: list[str], notes: list[str], allowed: dict) -> None:
    """L. 文件形状：.c/.h 一一对应、自己的头先包含、公共头不向上层伸手。

    一对一不是洁癖。同名头让"这个文件对外给什么"一眼可见，也让 include 顺序里
    第一行永远是自己 —— 头里漏了依赖时，编译错误会报在它自己身上，而不是报在
    某个恰好先 include 了别人的 .c 里（那种报错会把人引去改错的文件）。
    公共头是给上层看的门面，所以只准伸手到"本层允许依赖"的方向；反过来把下层
    类型透传给上层，会让上层被迫跟着下层的头一起改。
    """
    sources = _collect_sources()
    by_name: dict[str, Path] = {}
    for p in sources:
        by_name.setdefault(p.name, p)
    owners = _header_owner_map()

    bad: list[str] = []
    pairs = 0
    for p in sources:
        rel = p.relative_to(_ROOT).as_posix()
        if p.suffix == ".c":
            if rel in _SOURCE_ONLY_OK:
                continue
            h = by_name.get(p.stem + ".h")
            if h is None:
                bad.append(f"{rel}：没有同名头（补 {p.stem}.h，或加进 _SOURCE_ONLY_OK 并写明理由）")
                continue
            pairs += 1
            first = None
            for line in p.read_text(encoding="utf-8", errors="ignore").splitlines():
                m = _INCLUDE_RE.match(line)
                if m:
                    first = Path(m.group(1)).name
                    break
            if first != h.name:
                bad.append(f"{rel}：第一个 #include 不是自己的 {h.name}（实际 {first or '无'}）")
            continue
        if rel in _HEADER_ONLY_OK:
            continue
        if p.stem + ".c" not in by_name:
            bad.append(f"{rel}：没有同名源（纯头请加进 _HEADER_ONLY_OK 并写明理由）")

    # 职责注释：每个自研源的第一行必须是 `/* <职责一句话>：<文件名>`。
    # 文件名写进注释，是为了 `grep` 一句职责就能落到实现；职责在前，是为了
    # 打开文件先看到"它为什么存在"，而不是先看到 include 清单。M 组的文档路径判据
    # 只保证"文档里写的路径存在"，管不了"这行描述是否还诚实"，这条补的就是后者。
    for p in sources:
        if p.suffix != ".c":
            continue
        rel = p.relative_to(_ROOT).as_posix()
        head = p.read_text(encoding="utf-8", errors="ignore").splitlines()
        first = head[0].strip() if head else ""
        if not first.startswith("/*") or first.startswith("/**"):
            bad.append(
                f"{rel}：第一行不是职责注释（补 `/* <职责一句话>：{p.name} */`，"
                f"不写 Doxygen 的 `/**`）"
            )
            continue
        duty = first[2:].split("：")[0].strip()
        if not duty or f"：{p.name}" not in first:
            bad.append(
                f"{rel}：职责注释缺文件名或职责为空（写成 `/* <职责一句话>：{p.name} */`，"
                f"让 grep 一把能找到实现）"
            )

    # 公共头（<层>/<类>/inc/*.h）只能 include 本层、允许的下层，或 osl 这类共享库头。
    for p in sources:
        if p.suffix != ".h" or "/inc/" not in p.relative_to(_ROOT).as_posix():
            continue
        layer = _layer_of(p)
        if layer is None:
            continue
        for line in p.read_text(encoding="utf-8", errors="ignore").splitlines():
            m = _INCLUDE_RE.match(line)
            if not m:
                continue
            name = Path(m.group(1)).name
            dst_layer = owners.get(name)
            if dst_layer is None or dst_layer == layer:
                continue
            if dst_layer not in allowed.get(layer, ()):
                rel = p.relative_to(_ROOT).as_posix()
                bad.append(f"{rel}：公共头 include 了 {name}（{layer} 只允许 {', '.join(allowed.get(layer, ()))}）")

    # 公共头的"越级标识符"：把**够不到的层**的符号名写进公共头（注释也算），等于
    # 在文档层造一条不存在的依赖——读者会以为这层能调那层。可达层的符号名照旧允许
    # （osl 写 HAL_*、fml 写 BSL_* 都合法，它们本来就是允许边）。
    own = {"apl": "APL", "fml": "FML", "bsl": "BSL", "osl": "OSL", "hal": "HAL"}
    foreign = re.compile(r"\b(APL|FML|BSL|OSL|HAL)_[A-Z0-9_]{2,}\b")
    for p in sources:
        if p.suffix != ".h" or "/inc/" not in p.relative_to(_ROOT).as_posix():
            continue
        layer = _layer_of(p)
        if layer is None:
            continue
        reachable = set(allowed.get(layer, ())) | {layer}
        text = p.read_text(encoding="utf-8", errors="ignore")
        for m in foreign.finditer(text):
            token_layer = {v: k for k, v in own.items()}.get(m.group(1))
            if token_layer is None or token_layer in reachable:
                continue
            rel = p.relative_to(_ROOT).as_posix()
            bad.append(
                f"{rel}：公共头出现够不到的层标识符 {m.group(0)}"
                f"（{layer} 只到 {', '.join(sorted(reachable - {layer})) or '本层'}）"
            )
            break

    # 大文件：行数只触发"必须被判一次"，判据看 _BIG_FILE_OK。
    for p in sources:
        if p.suffix != ".c":
            continue
        rel = p.relative_to(_ROOT).as_posix()
        lines = _count_lines(p)
        if lines > _BIG_FILE_LINES:
            if rel not in _BIG_FILE_OK:
                bad.append(
                    f"{rel}：{lines} 行超过 {_BIG_FILE_LINES}（拆掉，或加进 _BIG_FILE_OK 写明"
                    f"「为什么两条以上职责不存在 / 为什么拆了更差」）"
                )
        elif rel in _BIG_FILE_OK:
            bad.append(f"{rel}：已不在 {_BIG_FILE_LINES} 行以上，删掉 _BIG_FILE_OK 里的过期登记")

    if bad:
        problems.extend(bad[:6])
        if len(bad) > 6:
            problems.append(f"…另有 {len(bad) - 6} 处文件形状缺陷")
    else:
        notes.append(
            f"文件形状 {pairs} 对 .c/.h 一一对应（自带头先包含），"
            f"纯头 {len(_HEADER_ONLY_OK)} 个有理由，公共头无越级 include，"
            f"超 {_BIG_FILE_LINES} 行文件 {len(_BIG_FILE_OK)} 个均已判定"
        )


_LOG_TAG_RE = re.compile(r'"\[(APL|FML|BSL|OSL|HAL)\]\["')
# 2026-12-07：日志行装配下沉到 `osl_log_line_build()` 之后，各层前端不再拼
# `"[层]["` 字面量，而是把层名当参数传进去（`..., "BSL", mod, s`）。只认老
# 字面量会让这条判据变成"0 处、全部合规"的空转——负测注入也永远找不到注入点。
# 两种写法都收：老前端（hal 等仍自己拼前缀）走上面那条，新前端走这条。
_LOG_TAG_CALL_RE = re.compile(r'osl_log_line_build\([^;]*?"(APL|FML|BSL|OSL|HAL)"')
_LAYER_TAGS = {"apl": "APL", "fml": "FML", "bsl": "BSL", "osl": "OSL", "hal": "HAL"}


def _check_log_tags(problems: list[str], notes: list[str]) -> None:
    """H. 日志标签归属：日志层名只能出现在本层目录。

    标签是给人看的"这行是谁打的"。跨层出现（比如 bsl 里写 `[APL]`）不会
    改动任何 include，层边查不出来，但会把人引到错误的目录去翻代码。既然
    各层前端都是"本层拼前缀"，就让这条约定变成可验证的：按目录查字面量
    与 `osl_log_line_build()` 的层名实参。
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
            for regex in (_LOG_TAG_RE, _LOG_TAG_CALL_RE):
                for m in regex.finditer(text):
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
_LOG_SUBMOD_CALL_RE = re.compile(
    r"\b(APL|BSL|FML|OSL|HAL)_LOG_(?:CRITICAL|ERROR|WARN|INFO|DEBUG|CRIT|ERR|INF|DBG)"
    r"\(\s*([A-Za-z_0-9]+|\"[^\"]*\")"
)
# 大量驱动走的是函数门面本身（`fml_log_mod_puts(LEVEL, "flash", ...)`），
# 不是宏；只认宏会让这些行整批漏检（`[FML][flash]` / `[FML][sdram]` 就属此类）。
_LOG_SUBMOD_PUTS_RE = re.compile(
    r"\b(apl|bsl|fml|osl|hal)_log_mod_puts\(\s*[^,]*,\s*([A-Za-z_0-9]+|\"[^\"]*\")"
)
_LOG_SUBMOD_LIT_RE = re.compile(r'"\[(APL|FML|BSL|OSL|HAL)\]\[([^\]]*)\]"')
_LOG_TAG_OPEN_RE = re.compile(r'"\[(APL|FML|BSL|OSL|HAL)\]\["')


def _check_log_submods(problems: list[str], notes: list[str]) -> None:
    """H2. 日志子模块标签 = 文件所在二级目录名。

    `[层][模块]` 的第二对方括号是"这份代码在哪个二级目录"，不是功能小名
    （`[FML][fw]` / `[APL][tpad]` 这类叫法已废弃）。规则落成可验证的三条：
      · 调用实参必须是 `<层>_LOG_SUB_<二级目录大写>` 宏（宏调用与
        `<层>_log_mod_puts()` 门面调用的第二实参都查，驱动多走后者）；
      · 宏名后缀必须等于文件所在二级目录（写顺手抄隔壁目录也会被抓）；
      · 不允许把标签写成字符串字面量，`"[层]["` 拼接处必须紧跟 LOG_SUB 宏。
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
            rel_parts = p.relative_to(base).parts
            if len(rel_parts) < 3 or rel_parts[0].endswith(".c"):
                continue
            sub = rel_parts[0]
            expect = f"{tag}_LOG_SUB_{sub.upper()}"
            text = p.read_text(encoding="utf-8", errors="ignore")
            lines = text.splitlines()
            for m in _LOG_SUBMOD_CALL_RE.finditer(text):
                line_no = text.count("\n", 0, m.start()) + 1
                src_line = lines[line_no - 1]
                if src_line.lstrip().startswith("#define"):
                    continue
                if m.group(1) != tag:
                    # 层名不对是 H 的活，这里不重复报。
                    continue
                count += 1
                arg = m.group(2)
                if arg.startswith('"'):
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} 日志模块名写死字面量 {arg}"
                        f"（应为 {expect}）"
                    )
                elif arg != expect:
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} 日志模块名用 {arg}"
                        f"，但文件在 {layer}/{sub}/（应为 {expect}）"
                    )
            for m in _LOG_SUBMOD_PUTS_RE.finditer(text):
                if m.group(1).upper() != tag:
                    continue
                # 门面自己的函数定义（`void fml_log_mod_puts(uint8_t, const char *mod, ...)`）
                # 形参不是标签，别把它当调用点。
                if "void " in text[max(0, m.start() - 8):m.start()]:
                    continue
                count += 1
                line_no = text.count("\n", 0, m.start()) + 1
                arg = m.group(2)
                if arg.startswith('"'):
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} "
                        f"{m.group(1)}_log_mod_puts 的模块名写死字面量 {arg}"
                        f"（应为 {expect}）"
                    )
                elif arg != expect:
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} "
                        f"{m.group(1)}_log_mod_puts 的模块名用 {arg}"
                        f"，但文件在 {layer}/{sub}/（应为 {expect}）"
                    )
            for m in _LOG_SUBMOD_LIT_RE.finditer(text):
                if m.group(1) != tag:
                    continue
                count += 1
                if m.group(2) != sub:
                    line_no = text.count("\n", 0, m.start()) + 1
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} 打了"
                        f" [{m.group(1)}][{m.group(2)}]，但文件在 {layer}/{sub}/"
                        f"（应为 [{m.group(1)}][{sub}]）"
                    )
            for m in _LOG_TAG_OPEN_RE.finditer(text):
                if m.group(1) != tag:
                    continue
                # 层门面自己（`<层>_log.c`）必须按运行期参数拼前缀，没有
                # 固定的子模块名，这一条对它不适用。
                if p.name == f"{layer}_log.c":
                    continue
                line_no = text.count("\n", 0, m.start()) + 1
                if expect not in lines[line_no - 1]:
                    count += 1
                    bad.append(
                        f"{p.relative_to(_ROOT).as_posix()}:{line_no} 手拼 \"[{m.group(1)}][\""
                        f" 前缀，未使用 {expect}"
                    )
    if bad:
        problems.extend(bad[:6])
        if len(bad) > 6:
            problems.append(f"…另有 {len(bad) - 6} 处子模块标签不符")
    else:
        notes.append(f"日志子模块标签 {count} 处，全部等于文件所在二级目录名")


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


def _public_names() -> set[str]:
    """自研头里出现的公开函数名与 `<层>_..._t` 类型名（口径与 G 块一致）。"""
    names: set[str] = set()
    for layer in _SELF_LAYERS:
        base = _ROOT / layer
        if not base.is_dir():
            continue
        for h in base.rglob("*.h"):
            if not h.is_file() or _is_vendored(h):
                continue
            text = h.read_text(encoding="utf-8", errors="ignore")
            text = re.sub(r"/\*[\s\S]*?\*/", "", text)
            names.update(re.findall(r"\b((?:bsl|fml|apl|osl)_[a-z0-9_]+)(?=\s*\()", text))
            names.update(re.findall(r"\b((?:bsl|fml|apl|osl)_[a-z0-9_]+_t)\b", text))
    return names


# HAL / libc / FreeRTOS 回调不归自研头管，按前缀排除
_VENDOR_CALLBACK_PREFIX = (
    "HAL_", "System", "osDelay", "osThread", "osKernel", "xTask",
    "vApplication", "fault_entry", "assert_failed", "__", "_",
)


def _declared_api() -> dict[str, str]:
    """自研头声明的函数名 → 所在头（口径与 H 块一致）。"""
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
                if name == "void" or name.startswith(_VENDOR_CALLBACK_PREFIX):
                    continue
                declared.setdefault(name, rel)
    return declared


def _check_public_naming(problems: list[str], notes: list[str]) -> None:
    """公开符号的层前缀只能出现一次：bsl 后不再接 bsl_/board_。"""
    names = _public_names()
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
                if repeated_prefix(name, layer):
                    bad.append((rel, name))
            for name in re.findall(r"\b((?:bsl|fml|apl|osl)_[a-z0-9_]+_t)\b", text):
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

    declared = _declared_api()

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


def _elf_sizes(elf: Path) -> tuple[int, int, int] | None:
    """(text, data, bss)：直接问 `arm-none-eabi-size`，不自己解析 map。"""
    for exe in ("arm-none-eabi-size", "arm-none-eabi-size.exe"):
        try:
            out = subprocess.run([exe, str(elf)], capture_output=True, text=True, timeout=30)
        except (FileNotFoundError, subprocess.SubprocessError):
            continue
        if out.returncode != 0:
            continue
        lines = [ln for ln in out.stdout.splitlines() if ln.strip()]
        if len(lines) >= 2:
            parts = lines[1].split()
            if len(parts) >= 3:
                try:
                    return int(parts[0]), int(parts[1]), int(parts[2])
                except ValueError:
                    return None
    return None


_FEATURE_STACKS = {
    # 历史口径（已由 generate.FEATURE_STACKS 取代）：那时成员符号各有 prompt，
    # 只能靠这里读 defconfig 事后发现"半开"。现在成员无 prompt 且 depends on 栈，
    # 配置层已不可能造出半开组合，本名字只作函数内引用的占位说明。
}


def _kconfig_files() -> list[Path]:
    files = [_ROOT / "Kconfig"]
    for layer in ("apl", "fml", "bsl", "osl", "hal", "project"):
        files.extend(sorted((_ROOT / layer).rglob("Kconfig")))
    return [p for p in files if p.is_file()]


def _kconfig_symbols() -> set[str]:
    names: set[str] = set()
    for kcfg in _kconfig_files():
        for line in kcfg.read_text(encoding="utf-8", errors="ignore").splitlines():
            m = re.match(r"\s*config\s+([A-Z0-9_]+)\s*$", line)
            if m:
                names.add(f"CONFIG_{m.group(1)}")
    return names


def _defconfig_state(variant: str) -> dict[str, bool]:
    states: dict[str, bool] = {}
    base = _ROOT / "project" / "config"
    for name in ("stm32f429_defconfig_common", f"stm32f429_defconfig_{variant}"):
        f = base / name
        if not f.is_file():
            continue
        for line in f.read_text(encoding="utf-8", errors="ignore").splitlines():
            m = re.match(r"\s*(CONFIG_[A-Z0-9_]+)=([yn])\b", line)
            if m:
                states[m.group(1)] = m.group(2) == "y"
                continue
            m = re.match(r"\s*#\s*(CONFIG_[A-Z0-9_]+)\s+is not set", line)
            if m:
                states[m.group(1)] = False
    return states


def _kconfig_blocks() -> dict[str, list[str]]:
    """把每层 Kconfig 拆成「符号 → 该块的其它行」，供结构判据读。"""
    blocks: dict[str, list[str]] = {}
    current: str | None = None
    stop = ("menu", "endmenu", "if ", "endif", "source ", "mainmenu", "comment", "choice", "endchoice")
    for kcfg in _kconfig_files():
        for line in kcfg.read_text(encoding="utf-8", errors="ignore").splitlines():
            m = re.match(r"\s*config\s+([A-Z0-9_]+)\s*$", line)
            if m:
                current = f"CONFIG_{m.group(1)}"
                blocks.setdefault(current, [])
                continue
            stripped = line.strip()
            if not stripped:
                continue
            if stripped.startswith(stop):
                current = None
                continue
            if current:
                blocks[current].append(stripped)
    return blocks


_SIZE_BUDGET = _ROOT / "project" / "config" / "size_budget.json"


def _check_size_budget(problems: list[str], notes: list[str]) -> None:
    """体积预算：text/data/bss 与 DTB 各自有上限，超了就红。

    `status` 早就把尺寸打出来了，但"打出来"和"守住"是两件事——没人看得住每天多一点点的
    +16 B。上限写进 `project/config/size_budget.json`，涨体积的提交必须同时改那个文件，
    于是 review 时一定看得见"这次是从哪个预算里拿的余量"。
    """
    budget = _load_size_budget(problems, notes)
    if budget is None:
        return
    limits = budget.get("variants", {})
    parts: list[str] = []
    for variant in ("userdebug", "user"):
        cap = limits.get(variant)
        if not isinstance(cap, dict):
            problems.append(f"体积预算：size_budget.json 缺 {variant} 段")
            continue
        elf = _target_elf(variant)
        if not elf.is_file():
            # 只编一档（`build --variant X`）时另一档不在，这是正常中间态，不算问题。
            notes.append(f"体积预算：{variant} 未构建，跳过")
            continue
        sizes = _elf_sizes(elf)
        if sizes is None:
            problems.append(f"体积预算：{variant} 的 {elf.name} 尺寸读不到（arm-none-eabi-size 不在 PATH）")
            continue
        for field, value in zip(("text", "data", "bss"), sizes):
            limit = cap.get(field)
            if not isinstance(limit, int) or limit <= 0:
                problems.append(f"体积预算：{variant}.{field} 上限缺失或非正整数")
                continue
            if value > limit:
                problems.append(
                    f"体积预算超限：{variant} {field} {value} > {limit}（超 {value - limit} B）")
            parts.append(f"{variant}.{field} {value}/{limit}")
    dtb = _ROOT / "out" / "dts" / "fire.dtb"
    dtb_cap = budget.get("dtb")
    if isinstance(dtb_cap, int) and dtb_cap > 0:
        if dtb.is_file():
            size = dtb.stat().st_size
            if size > dtb_cap:
                problems.append(f"体积预算超限：fire.dtb {size} > {dtb_cap}（超 {size - dtb_cap} B）")
            parts.append(f"dtb {size}/{dtb_cap}")
    if parts:
        notes.append("体积预算：" + "，".join(parts))


def _load_size_budget(problems: list[str], notes: list[str]) -> dict | None:
    if not _SIZE_BUDGET.is_file():
        problems.append(f"体积预算：缺 {_SIZE_BUDGET.relative_to(_ROOT).as_posix()}")
        return None
    try:
        data = json.loads(_SIZE_BUDGET.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        problems.append(f"体积预算：size_budget.json 解析失败（{exc}）")
        return None
    if not isinstance(data, dict):
        problems.append("体积预算：size_budget.json 顶层必须是对象")
        return None
    return data


def _check_feature_stacks(problems: list[str], notes: list[str]) -> None:
    """N. 跨层功能要么整套开、要么整套关。

    单片关一层是最坏的一种"裁剪"：编译能过、链接可能也能过（悬空调用方在没人调的
    文件里），现场才炸。本段的重点已经从"事后发现半开"移到"配置层不可能半开"：
    generate.FEATURE_STACKS / FEATURE_MODULES 里的成员源在 Kconfig 里被写成"无 prompt + depends on 栈"，
    用户在 menuconfig 里只能点栈开关；.config 生成时栈=n 会把成员强制成 n。
    这里只做两件守门的事：成员确实挂在栈上；defconfig 的取值没有绕过强制逻辑。
    """
    import generate

    declared = _kconfig_symbols()
    blocks = _kconfig_blocks()
    bad: list[str] = []

    for stack, (_prompt, files) in generate.feature_groups().items():
        stack_sym = f"CONFIG_{stack}"
        if stack_sym not in declared:
            bad.append(f"成套开关 {stack} 没有在 Kconfig 里声明（{stack_sym} 缺失）")
            continue
        if any(line.startswith("bool ") or line.startswith('bool"') for line in blocks.get(stack_sym, [])):
            continue  # 有 prompt：用户可点，正常
        bad.append(f"成套开关 {stack} 的开关没有 prompt（用户点不到，整套功能没法整关）")
    for stack, (_prompt, files) in generate.feature_groups().items():
        for rel in files:
            sym = generate.source_symbol_for(rel)
            if not sym:
                bad.append(f"成套开关 {stack} 的成员 {rel} 没有对应的 CONFIG 符号")
                continue
            if sym not in declared:
                continue  # 已被 config_gated 裁掉的源不必再挂依赖
            body = " ".join(blocks.get(sym, []))
            if f"depends on {stack}" not in body:
                bad.append(f"{rel}（{sym}）没有 depends on {stack}：单点这个开关就能造出半开组合")
            if re.search(r"bool\s+\"", body):
                bad.append(f"{rel}（{sym}）仍有 prompt：用户可绕过栈开关单独勾选")

    for variant in ("userdebug", "user"):
        state = _defconfig_state(variant)
        if not state:
            continue
        for stack, (_prompt, files) in generate.feature_groups().items():
            members = []
            for rel in files:
                sym = generate.source_symbol_for(rel)
                if sym:
                    members.append(sym)
            on = [s for s in members if state.get(s, False)]
            if on and len(on) != len(members):
                off = [s for s in members if s not in on]
                bad.append(
                    f"{variant}：成套开关 {stack} 半开（开 {', '.join(on)}；关 {', '.join(off)}）"
                )
        # 目录（模块）级同关：目录 =n 时其下任何源都不该还写着 =y。
        # generate.parse_defconfig() 已经在合并处强制，这里守的是"强制逻辑被删了"。
        for source, symbol in generate.all_source_symbols():
            if not state.get(symbol, False):
                continue
            for dir_sym in generate.ancestor_dir_symbols(source):
                if state.get(dir_sym, True):
                    continue
                bad.append(
                    f"{variant}：{symbol}=y 但它的目录 {dir_sym}=n —— "
                    f"目录关掉后成员必须一起关，否则 .config 自相矛盾"
                )
                break
        # 每个源都必须在 defconfig 里有自己的开关（y 或 "is not set" 都算）。
        # 这一条盯的是"整组源静默消失"：2026-12-06 把 apl/comm 改名 apl/debug 时，
        # generate.EXCLUDE_DIRS 里遗留的 "debug" 让整组目录被跳过——update 退出 0、
        # build 照过、check 全绿，只是那三个 .c 根本没进镜像。缺符号本身就是信号，
        # 与它取什么值无关，所以判据取"符号存在"而不是"符号为 y"。
        # 枚举必须走文件系统（rglob），不能走 generate.walk_dirs()：后者用的正是
        # 那份排除表，被排除的目录根本不会出现在枚举结果里——用它枚举等于让
        # 「目录被静默跳过」这一类错误对自己不可见（实测把 "debug" 加回去，
        # 规则一条都不报，只是源数从 123 变成 120）。
        for layer in ("apl", "fml", "bsl", "osl", "hal"):
            for source in sorted((generate.ROOT / layer).rglob("*.c")):
                # FreeRTOS 官方源里那几个由 FreeRTOSConfig.h 的 configUSE_*
                # 决定"整个 TU 不存在"的文件（timers.c 等）本就没有开关，
                # 用生成端同一份裁剪函数判定，避免把设计意图当缺陷。
                if not generate.config_gated_sources([source]):
                    continue
                rel = source.relative_to(generate.ROOT).as_posix()
                symbol = generate.source_symbol_for(rel)
                if symbol and symbol in state:
                    continue
                bad.append(
                    f"{variant}：源 {rel} 不在配置面（{symbol or '没有对应符号'}）—— "
                    f"它不会进镜像，而 update / build 都不会报错"
                )
        for directory in generate.walk_dirs():
            if directory == generate.ROOT or not generate.needs_build_metadata(directory):
                continue
            dir_symbol = generate.dir_symbol(directory)
            if not state.get(dir_symbol, False):
                continue
            for dir_sym in generate.ancestor_dir_symbols(directory):
                if state.get(dir_sym, True):
                    continue
                bad.append(
                    f"{variant}：目录 {dir_symbol}=y 但上级 {dir_sym}=n —— "
                    f"目录关掉后子目录必须一起关，否则 .config 自相矛盾"
                )
                break
    # 功能模块靠 ctor 自登记，ctor 在静态库成员里 —— 没有显式 `-u` 根符号，
    # 归档成员不会被拉进链接，节点表里就悄悄少一个模块（build 全绿、上板才炸）。
    # 而且根符号必须条件化：模块关掉还留着 -u，会挂出一个没人定义的空引用。
    makefile = (generate.ROOT / "toolchain.make").read_text(encoding="utf-8")
    for module, sym in generate.module_link_root_pairs():
        if sym not in makefile:
            bad.append(
                f"功能模块 {module} 的链接根 {sym} 不在链接根里："
                f"归档成员不会被拉进镜像，模块会无声消失（build 全绿、上板才炸）"
            )
        elif f"$(filter y,$(CONFIG_{module})),{sym})" not in makefile:
            bad.append(
                f"功能模块 {module} 的链接根 {sym} 没有跟着 CONFIG_{module} 条件化："
                f"模块关掉时仍会留一个没人定义的 -u"
            )
    if bad:
        problems.extend(bad)
    else:
        stacks = "，".join(
            f"{k} {len(f)} 件" for k, (_p, f) in generate.FEATURE_STACKS.items()
        )
        modules = "，".join(
            f"{k} {len(f)} 件" for k, (_p, f) in generate.FEATURE_MODULES.items()
        )
        notes.append(
            f"功能栈同开同关：{stacks}；功能模块同开同关：{modules}"
            f"（成员无 prompt + depends on 所在组，两档一致）；"
            f"模块链接根 {len(generate.module_link_roots())} 个在链接根里；"
            f"目录开关向下传播：{len(generate.all_source_symbols())} 个源无一「半开」"
        )


_DOC_SKIP_PREFIX = ("out/", "tool/", "http", "~", "$")
_DOC_SKIP_CHARS = "<>*?|{}[]（）…＝= "
_DOC_PATH_SUFFIX = (
    ".c", ".h", ".py", ".md", ".dts", ".dtsi", ".json", ".xlsx", ".ld", ".s",
    ".txt", ".make", ".bin", ".elf", ".map", ".hex",
)
# 只查"现行契约"类文档：台账（架构缺陷.md）里大量路径是历史实名，故意保留。
_DOC_ENFORCED_ROOTS = (
    "apl/", "fml/", "bsl/", "osl/", "hal/", "project/", "scripts/", "docs/",
    ".skills/", "README.md", "Makefile", "toolchain.make",
)


def _doc_targets() -> list[Path]:
    out: list[Path] = []
    for name in ("SKILL.md", "工程规格.md", "文档维护.md", "代码风格.md"):
        p = _ROOT / ".skills" / name
        if p.is_file():
            out.append(p)
    for layer in ("apl", "fml", "bsl", "osl", "hal"):
        p = _ROOT / layer / "README.md"
        if p.is_file():
            out.append(p)
    design = _ROOT / "docs" / "design"
    if design.is_dir():
        out.extend(sorted(design.glob("*.md")))
    return out


def _check_doc_paths(problems: list[str], notes: list[str]) -> None:
    """M. 文档里的仓库路径必须指向真实文件。

    `.skills` 与 `docs` 是维护者的地图，路径写错不会让任何代码失败，只会让下一个
    人照着去翻一个不存在的文件（`bsl/src/bsl_fdt.c` 就这样活了几天）。这里只查
    反引号里带 `/` 且带已知后缀、或以 `/` 结尾的 token；带 `<…>`、`*`、`…` 的模板
    路径与人名/寄存器名一律不算。
    """
    targets = _doc_targets()
    bad: list[str] = []
    checked = 0
    links = 0
    for doc in targets:
        text = doc.read_text(encoding="utf-8", errors="ignore")
        rel_doc = doc.relative_to(_ROOT).as_posix()
        # 反引号里的裸路径要靠 `前缀` 才认得出是仓库路径，方括号链接不用：`](./x.md)`
        # 一律按「相对本文件」解释。少了这一条，删掉一份文档后指向它的 6 个链接全成死链，
        # 而 check 仍然是绿的（2026-12-06 合并工程规格时踩到）。
        for href in re.findall(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)", text):
            if href.startswith(("http://", "https://", "mailto:", "#", "tel:")):
                continue
            rel = href.split("#", 1)[0]
            if not rel or any(c in rel for c in "<>{}$*"):
                continue
            links += 1
            if not any(p.exists() for p in (doc.parent / rel, _ROOT / rel.lstrip("./"))):
                bad.append(f"{rel_doc}：链接 `({href})` 不存在")
        for line in text.splitlines():
            # 台账/规格里大量路径是历史实名，同一行写明「已删 / 曾经 / 早先」就不再追。
            if any(w in line for w in ("已删", "曾经", "早先", "历史", "改名前", "不再")):
                continue
            for token in re.findall(r"`([^`\n]+)`", line):
                tok = token.strip()
                if not tok or "/" not in tok:
                    continue
                if not tok.startswith(_DOC_ENFORCED_ROOTS):
                    continue
                if tok.startswith(_DOC_SKIP_PREFIX) or any(c in tok for c in _DOC_SKIP_CHARS):
                    continue
                if not (tok.endswith("/") or tok.endswith(_DOC_PATH_SUFFIX)):
                    continue
                checked += 1
                cand = [(_ROOT / tok.rstrip("/")), (doc.parent / tok.rstrip("/"))]
                if not any(p.exists() for p in cand):
                    bad.append(f"{rel_doc}：`{tok}` 不存在")
    if bad:
        problems.extend(bad[:12])
        if len(bad) > 12:
            problems.append(f"…另有 {len(bad) - 12} 处文档路径失效")
    else:
        notes.append(f"文档路径 {checked} 条全部指向真实文件（现行契约文档）；方括号链接 {links} 条全部可达")


def _count_lines(path: Path) -> int:
    with path.open(encoding="utf-8", errors="replace") as fh:
        return sum(1 for _ in fh)


def status() -> int:
    """打印工程读数。文档只写"见 `build.py status`"，不要再抄数字。"""
    sources = _collect_sources()
    owners = _header_owner_map()
    edges, adj, _ = _build_graph(sources, owners)
    total = sum(edges.values())
    order = sorted(edges.items(), key=lambda kv: (-kv[1], kv[0]))
    cs = [p for p in sources if p.suffix == ".c"]
    hs = [p for p in sources if p.suffix == ".h"]
    stems_h = {p.stem for p in hs}
    pairs = sum(1 for p in cs if p.stem in stems_h)
    sccs = _tarjan_scc(adj)

    print("== 工程读数（唯一口径；文档引用本命令，不抄数字） ==")
    print(f"  层边 {total} 处：" + "，".join(f"{a}→{b} {n}" for (a, b), n in order))
    print(f"  文件级 {len(adj)} 个节点 / {len(sccs)} 个强连通分量")
    print(
        f"  自研源 {len(cs)} 个 / 自研头 {len(hs)} 个 / 同名配对 {pairs} 对 / "
        f"纯头 {len(_HEADER_ONLY_OK)} 个（白名单）"
    )
    print(f"  公开符号 {len(_public_names())} 个（函数 + 类型）/ API 面 {len(_declared_api())} 个函数")
    big = sorted(((_count_lines(p), p) for p in cs), key=lambda t: (-t[0], t[1].as_posix()))
    big = [(n, p) for n, p in big if n > _BIG_FILE_LINES]
    if big:
        shown = "，".join(
            f"{p.relative_to(_ROOT).as_posix()} {n}"
            + ("（已判定不拆）" if p.relative_to(_ROOT).as_posix() in _BIG_FILE_OK else "")
            for n, p in big[:6]
        )
        print(f"  大文件（>{_BIG_FILE_LINES} 行）{len(big)} 个：{shown}")
    else:
        print(f"  大文件（>{_BIG_FILE_LINES} 行）：无")
    for variant in ("userdebug", "user"):
        elf = _target_elf(variant)
        if not elf.is_file():
            print(f"  {variant}：未构建")
            continue
        sizes = _elf_sizes(elf)
        if sizes is None:
            print(f"  {variant}：{elf.name}（arm-none-eabi-size 不在 PATH，尺寸未测）")
            continue
        text, data, bss = sizes
        print(f"  {variant}：{elf.name}  text={text} data={data} bss={bss}")
    dtb = _ROOT / "out" / "dts" / "fire.dtb"
    if dtb.is_file():
        print(f"  DTB：{dtb.relative_to(_ROOT).as_posix()} {dtb.stat().st_size} B")
    return 0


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

    allowed = {k: tuple(v) for k, v in generate.allowed_layer_edges().items()}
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
    _check_board_silence(problems, notes)

    # D / E / F / G
    _check_dts_chain(problems, notes)
    _check_header_guards(problems, notes)
    _check_file_shape(problems, notes, allowed)
    _check_public_naming(problems, notes)
    _check_ignore_rules(problems, notes)
    _check_api_surface(problems, notes)
    _check_log_tags(problems, notes)
    _check_log_submods(problems, notes)
    _check_reset_cause(problems, notes)
    _check_test_contract(problems, notes)
    _check_doc_paths(problems, notes)
    _check_feature_stacks(problems, notes)
    _check_size_budget(problems, notes)

    print("== 只读盘查（只读不改；结构数字只报，体积与链接根越线判失败） ==")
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
