#!/usr/bin/env python3
"""scripts/test/test.py —— 功能稳定性回归（host 侧，一条命令跑完）

与同目录 test_case.md 的分工：test_case.md 是逐条验收清单（含人工 M 类项），
本脚本只承载**可自动判定**的稳定性部分，把"上电一次能跑"升级成
"重复上电一致 + 长时间运行不变形"。

可自动判定的七组检查（--only 可选其一）：

  dtb    : 镜像里 .dtb 段与 out/dts/fire.dtb 逐字节一致。
           防的是"改了 DTS 但 fire_dtb.o 没重编"，镜像里继续嵌旧整树
           ——2026-11-22 蜂鸣器极性改高有效后刷进去仍长鸣，就是这一类。
  key    : 模拟按键。用 DAP 把 PA0 / PC13 临时切成推挽输出拉高（板上外部下拉、
           高有效），等价于一次物理按压；逐条核对 /dev/key/*/state 与 logcat
           里的 KEY1/KEY2 短按、长按、5 s 双键组合事件，最后还原 GPIO 配置。
           防的是"驱动只配了引脚、事件链某一段断了"——那种状态按下去毫无反应。
  reset  : N 轮复位，每轮抓启动串口 banner 逐字节与黄金串比对，
           再读一组运行态寄存器；轮与轮之间要求除 g_tick_ms 外完全一致。
           防的是"偶发丢字符 / 偶发初始化失败 / LED 或 DTB 错误码偶尔不同"。
  soak   : 长跑 T 秒，全程盯着串口（期间只要冒出 banner 就是意外重启），
           在首/中/尾各采一次 g_tick_ms 与墙钟对算 tick 漂移，
           并看启动阶段、bsl 错误、看门狗同步与健康计数是否保持归零。
           防的是"跑一会就复位、tick 走偏、IWDG 同步失败"。
  negative: 负测（破坏性自检）。对 build.py check 的七条判据逐个注入坏样本，
           要求 check 变红且报出预期原因，然后按内存备份还原、复跑确认变绿。
           防的是"判据写歪了却每次都打 == 通过 =="——那种状态下
           "我改对了"和"检查坏了"在输出上长得一模一样。
           **会临时改写工作区文件**，故不并进 all，必须显式 --only negative。
  all    : dtb → clock 契约 → LED PWM 契约 → 模拟按键 → reset → soak 顺序跑（默认，不含 negative）。

用法（在仓库根目录执行）:

    python scripts\\test\\test.py --only key --shell-port COM5    # 只跑模拟按键
    python scripts\\test\\test.py                                # 默认 userdebug，3 轮 + 30 s 长跑
    python scripts\\test\\test.py --variant user --cycles 10 --soak 300
    python scripts\\test\\test.py --only soak --soak 120 --port COM3
    python scripts\\test\\test.py --only all --port COM3 --probe dap   # 野火 FireDAP（CMSIS-DAP）
    python scripts\\test\\test.py --only dtb --elf out/userdebug/objects/target/stm32f429_20261130_V15.elf
    python scripts\\test\\test.py --only negative                       # 负测，需先编过 userdebug

退出码：0 全通过（无 FAIL）；1 有 FAIL。报告落 out/tests/stability_<时间戳>.json。

注意：reset/soak 缺串口时记 FAIL，不再用 SKIP 伪装成通过；--only dtb / negative 不需要串口。
负测注入点在源码里找不到（文案被改过）时也记 FAIL，不是 SKIP——那一刻这条用例已经失效了。

串口独占：脚本自己开端口，别同时挂着别的串口助手，否则打不开端口直接报错。
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def _project_name() -> str:
    """工程名以 project/project-info.json 为真源，banner 与默认 ELF 都随之派生。"""
    try:
        info = json.loads((ROOT / "project" / "project-info.json").read_text(encoding="utf-8"))
        return str(info.get("project_name") or ROOT.name)
    except (OSError, ValueError, TypeError):
        return ROOT.name


PROJECT_NAME = _project_name()


def _default_elf(variant: str) -> Path:
    target = ROOT / "out" / variant / "objects" / "target"
    candidates = sorted(
        target.glob(f"{PROJECT_NAME}_*.elf"),
        key=lambda path: path.stat().st_mtime,
    )
    if candidates:
        return candidates[-1]
    return target / f"{PROJECT_NAME}.elf"

_TMP_DIR = ROOT / "out" / "tmp"
# capture.py 原在 scripts/debug/，已迁到 scripts/common/（脚本目录只留代码，现场记录进
# docs/archive/debug/）。这里按新位置注入路径，别再指回 scripts/debug。
if str(ROOT / "scripts" / "common") not in sys.path:
    sys.path.insert(0, str(ROOT / "scripts" / "common"))

import capture as cap  # noqa: E402  （复用 nm / openocd / mdw 解析）

BAUD = 115200

# 启动 banner 黄金串：bsl_serial_init() 从 DTB `brd,usart-ch340` 取参数，fml_log 负责文案。
# 改了文案/DTB label 就要改这里，否则断言失败是"提醒"，不是"缺陷"。
BANNER = f"\r\n[FML][core] {PROJECT_NAME}: USART1 115200 debug ready\r\n".encode()

# 与 osl_thread.h 的 OSL_THREAD_STACK_WORDS_DEFAULT 对齐；只用于栈水位合理区间。
# 改一边必须改另一边：本脚本拿它算「剩余百分比」，写错会给出假安全或假报警。
STACK_WORDS_DEFAULT = 384
# 栈水位下限：384 word 的栈只剩不到 48 word（12.5%）就当故障报出来。
# 为什么不是更小：一次 `*_log_mod_puts` 栈帧 184 B（46 word），48 word 只够再进一次。
# 高水位不是常量——中断落到哪一层，异常帧（8 word，带 FP 时 26 word）就压在哪一层，
# 所以上板实测同一份 ELF 六次复位，槽 0 会是 175/177、槽 1 是 188/190、槽 2 是 238..245。
# 逐字节相等的要求属于"判据写错了"，改成带宽比较 + 绝对下限（见 STACK_BAND_WORDS）。
STACK_FLOOR_WORDS = 48

# 健康统计槽位顺序，与 osl_health.h 的 OSL_HEALTH_SLOT_* 枚举一一对应。
# 顺序错了不报错，只会把「谁快溢出」指到别的任务上——按枚举抄，别按建任务顺序猜。
STACK_SLOT_LABELS = ("LED", "key", "AT", "shell")
# 轮间允许的水位抖动（word）。超过它就说明启动路径真的变了，不是抢占位置变了。
STACK_BAND_WORDS = 8
# 与 FreeRTOSConfig.h 的 configTOTAL_HEAP_SIZE 对齐；只用于堆水位上限。
HEAP_SIZE_BYTES = 1024

# 读的运行态符号：(名字, 32 位字数)。地址在每次运行时用 nm 现取，不写死——
# 重编后符号位移会让写死的地址读错地方，那是脚本自己在制造假阳性。
# 只列当前骨架真实存在的符号；已删除的任务/设备/时钟细分符号不要凭旧版本补回。
SYMS: dict[str, int] = {
    "g_tick_ms": 1,          # osl 侧毫秒累加器（tick 漂移的被测量）
    "g_boot_stage": 1,       # 0=成功 1=HAL 3=DTB 4=LED/建任务 5=LED忙 6=VFS 7=KEY 8=AT 9=SHELL
    "g_iwdg_sync_fail": 1,   # 看门狗 PR/RLR 同步失败计数
    "g_bsl_last_error": 1,   # 上电以来最近一次 bsl 失败码；成功不清零，仅复位清
    "g_heap_free_min": 1,    # FreeRTOS 堆历史最低（未用堆时 UNSET）
    "g_stack_free_min": 4,   # [0]=LED [1]=key [2]=AT [3]=shell；OSL_HEALTH_STACK_SLOTS=4
    "g_stack_slot_err": 1,   # 健康统计槽号越界计数
    "g_panic_record": 2,     # 只取 magic + code；fault_kind/pc/seq 按偏移单独读（见 check_fault）
    "g_reset_csr": 1,        # RCC->CSR 原始值：跨复位保留，用来判上一次是不是看门狗复位
}

# 轮与轮之间允许不同的量（时间是单调走的，本来就不该相等）
VOLATILE = {"tick_ms"}


# --------------------------------------------------------------------------- 结果

@dataclass
class Result:
    name: str
    status: str          # PASS / FAIL / SKIP
    detail: str
    data: dict | None = None


RESULTS: list[Result] = []


def add(name: str, status: str, detail: str, data: dict | None = None) -> None:
    RESULTS.append(Result(name, status, detail, data))
    mark = {"PASS": "[PASS]", "FAIL": "[FAIL]", "SKIP": "[SKIP]"}[status]
    print(f"  {mark} {name}: {detail}", flush=True)


# --------------------------------------------------------------------------- 板级通道

def resolve_syms(elf: Path) -> dict[str, int]:
    """用 nm 现取符号地址；缺符号直接报出来（不猜地址）。"""
    bindir = cap.resolve_toolchain_bin()
    nm = cap.tool_path(bindir, "arm-none-eabi-nm") if bindir else None
    if nm is None:
        raise SystemExit("找不到 arm-none-eabi-nm：先确认 toolchain_env 能被 apply()")
    addrs: dict[str, int] = {}
    missing: list[str] = []
    for name in SYMS:
        addr = cap.nm_symbol(elf, name, nm)
        if addr is None:
            missing.append(name)
        else:
            addrs[name] = addr
    if missing:
        raise SystemExit(
            "ELF 里没有这些符号（是不是档位/优化把静态变量优化掉了？）："
            + ", ".join(missing)
        )
    return addrs


def mdw_words(raw: str, addr: int) -> list[int]:
    """从 openocd 输出里取某个地址那一段。只认"行首就是该地址"的打印，
    并且取**最后一次**出现：halt 请求遇到 target 未就绪时 openocd 会重试，
    同一条 mdw 可能打印多遍，按 cap.parse_mdw_words 的宽松正则会把多遍
    的词拼在一起（现场报过"期望 1 字解析到 2 字"）。"""
    groups = mdw_groups(raw, addr)
    return groups[-1] if groups else []


def mdw_groups(raw: str, addr: int) -> list[list[int]]:
    """同一地址的**每一次**打印各算一组。采样类检查要多点取值，不能只留最后一次。"""
    # 只认"行首就是该地址"的打印，且空白限定为同一行内（[^\S\n]）：
    # 用 \s 会跨行吃到下一条 `0x...` 的地址数字，把 1 字读成 2 字。
    pat = re.compile(rf"^0x{addr:08x}:((?:[^\S\n]+[0-9a-fA-F]+)+)", re.I | re.M)
    return [[int(w, 16) for w in m.group(1).split()] for m in pat.finditer(raw)]


def _first_word(raw: str, addr: int) -> int | None:
    """取某个地址的第一次读数（不关心是否重复打印）；读不到回 None。"""
    words = mdw_groups(raw, addr)
    return words[0][0] if words and words[0] else None


def read_syms(addrs: dict[str, int], names: list[str]) -> dict[str, list[int]]:
    """一次 openocd 会话读完全部字；halt 窗口只有几个 mdw 的时间（远小于 IWDG 1 s）。"""
    cmds = ["init", "halt"]
    for name in names:
        cmds.append(f"mdw 0x{addrs[name]:08x} {SYMS[name]}")
    cmds.append("resume")           # 读完必须放行，否则 CPU 冻在 halt，IWDG 会咬
    raw = cap.run_openocd(cmds)
    vals: dict[str, list[int]] = {}
    for name in names:
        words = mdw_words(raw, addrs[name])
        if len(words) != SYMS[name]:
            raise SystemExit(
                f"读 {name} 失败：期望 {SYMS[name]} 字，解析到 {len(words)} 字\n{raw[-400:]}"
            )
        vals[name] = words
    return vals


def signed_u8(word: int) -> int:
    """g_bsl_last_error 是 -fshort-enums 下的一字节枚举；mdw 读到的是相邻字节拼成的字。"""
    b = word & 0xFF
    return b - 256 if b >= 128 else b


def snapshot(syms: dict[str, list[int]]) -> dict[str, object]:
    """把寄存器值摊平成便于比对/落报告的形式。"""
    return {
        "boot_stage": syms["g_boot_stage"][0],
        "bsl_last_error": signed_u8(syms["g_bsl_last_error"][0]),
        "iwdg_sync_fail": syms["g_iwdg_sync_fail"][0],
        "heap_free_min": syms["g_heap_free_min"][0],
        "stack_free_min0": syms["g_stack_free_min"][0],
        "stack_free_min1": syms["g_stack_free_min"][1],
        "stack_free_min2": syms["g_stack_free_min"][2],
        "stack_free_min3": syms["g_stack_free_min"][3],
        "stack_slot_err": syms["g_stack_slot_err"][0],
        "tick_ms": syms["g_tick_ms"][0],
    }


def invariants(snap: dict[str, object]) -> list[str]:
    """单次快照必须满足的不变量；返回违反项清单（空 = 通过）。"""
    bad: list[str] = []
    stage = int(snap["boot_stage"])
    if stage != 0:
        bad.append(
            f"g_boot_stage={stage}，启动未完成或失败"
            "（1=HAL 3=DTB 4=LED/建任务 5=LED忙 6=VFS 7=KEY 8=AT 9=SHELL）")
    if int(snap["bsl_last_error"]) != 0:
        bad.append(f"g_bsl_last_error={snap['bsl_last_error']}，bsl 初始化留了细分错误")
    if int(snap["iwdg_sync_fail"]) != 0:
        bad.append(f"g_iwdg_sync_fail={snap['iwdg_sync_fail']}，喂狗时钟同步异常")
    if int(snap["stack_slot_err"]) != 0:
        bad.append(f"g_stack_slot_err={snap['stack_slot_err']}，健康统计槽号越界")
    heap = int(snap["heap_free_min"])
    # 0xFFFFFFFF = 尚未使用堆；当前任务用静态栈、无动态分配，这是正常值。
    if heap not in (0xFFFFFFFF, 0) and heap > HEAP_SIZE_BYTES:
        bad.append(f"g_heap_free_min={heap}，超过 configTOTAL_HEAP_SIZE")
    # 四个 app 任务各占一个槽，任务入口首行采一次；UNSET 说明采样点没执行到。
    for idx, label in enumerate(STACK_SLOT_LABELS):
        value = int(snap[f"stack_free_min{idx}"])
        if stage == 0 and value == 0xFFFFFFFF:
            bad.append(f"g_stack_free_min[{idx}]=UNSET，{label} 任务没有采到栈水位")
        elif value != 0xFFFFFFFF and not 1 <= value <= STACK_WORDS_DEFAULT:
            bad.append(
                f"g_stack_free_min[{idx}]={value}，超出 1..{STACK_WORDS_DEFAULT} word；"
                "0 表示栈已用尽")
    # 绝对下限：精确值不稳定（见 STACK_FLOOR_WORDS 处的说明），能判安全的只有下限。
    for idx in range(len(STACK_SLOT_LABELS)):
        value = int(snap[f"stack_free_min{idx}"])
        if value != 0xFFFFFFFF and value < STACK_FLOOR_WORDS:
            bad.append(
                f"g_stack_free_min[{idx}]={value} word，低于 {STACK_FLOOR_WORDS} word 下限"
                f"（栈共 {STACK_WORDS_DEFAULT} word，剩余 {100.0 * value / STACK_WORDS_DEFAULT:.0f}%）")
    return bad


def pick_port(explicit: str | None) -> str | None:
    if explicit:
        return explicit
    try:
        from serial.tools import list_ports
    except Exception:
        return None
    # 刷机/复位后 USB 重新枚举，CH340 会短暂从设备列表消失；重试几次再判"没有串口"，
    # 免得把 USB 抖动误报成"线没插"。
    ports = []
    for _ in range(6):
        ports = list(list_ports.comports())
        if ports:
            break
        time.sleep(0.5)
    if not ports:
        return None
    for p in ports:
        text = f"{p.description} {p.hwid}".upper()
        if "CH340" in text or "STLINK" in text or "ST-LINK" in text or "USB-SERIAL" in text:
            return p.device
    return ports[0].device


def open_port(port: str):
    import serial

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = BAUD
    ser.timeout = 0.05
    # 必须在 open 之前置低：CH340 默认拉高 DTR/RTS，板上是复位/BOOT0 的握手线，
    # 一开会把板子按在复位里，抓到的永远是 0 字节（11-22 现场踩过）。
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


def capture_boot(port: str, window: float, variant: str = "userdebug") -> bytes:
    """复位一次并抓启动串口。端口先开再复位：banner 在复位后几毫秒就发完，
    端口晚开就只剩驱动缓冲区里的残缺尾巴。

    user 档默认关闭日志；复位后发 AT+LOG=1，让 fml_at 把启动 banner/version
    从 ring 里补发出来。返回内容会带一行 `OK\\r\\n`，由 check_reset 剥掉。
    """
    ser = open_port(port)
    try:
        ser.reset_input_buffer()                       # 清掉复位前残留
        cap.run_openocd(["init", "reset", "shutdown"])  # 复位后放行
        if variant == "user":
            time.sleep(0.2)                            # 等调度器和 AT 任务起来
            ser.write(b"AT+LOG=1\r\n")
        buf = bytearray()
        t0 = last = time.monotonic()
        while time.monotonic() - t0 < window:
            chunk = ser.read(64)
            if chunk:
                buf.extend(chunk)
                last = time.monotonic()
            elif buf and time.monotonic() - last > 0.8:
                break          # banner 发完且静了 0.8 s，提前收工
        return bytes(buf)
    finally:
        ser.close()


def hexdump(b: bytes) -> str:
    return b.hex(" ")


# --------------------------------------------------------------------------- 检查项

def check_dtb(elf: Path) -> None:
    """镜像 .dtb 段 vs out/dts/fire.dtb 逐字节一致（含 FDT 头自检）。"""
    dtb_file = ROOT / "out" / "dts" / "fire.dtb"
    if not dtb_file.is_file():
        add("dtb-存在", "FAIL", f"{dtb_file} 不存在，先 python build\\build.py update")
        return
    bindir = cap.resolve_toolchain_bin()
    objcopy = cap.tool_path(bindir, "arm-none-eabi-objcopy") if bindir else None
    if objcopy is None:
        add("dtb-抽取", "FAIL", "找不到 arm-none-eabi-objcopy")
        return
    expect = dtb_file.read_bytes()
    _TMP_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=_TMP_DIR) as td:
        out = Path(td) / "sec.dtb"
        proc = subprocess.run(
            [objcopy, "-O", "binary", "--only-section=.dtb", str(elf), str(out)],
            check=False, capture_output=True, text=True,
        )
        if proc.returncode != 0 or not out.is_file():
            add("dtb-抽取", "FAIL", f"objcopy 失败：{proc.stderr.strip()[:200]}")
            return
        got = out.read_bytes()

    if expect[:4] != b"\xd0\x0d\xfe\xed":
        add("dtb-魔数", "FAIL", f"文件首 4 字节 {expect[:4].hex()} 不是 d00dfeed")
        return
    total = int.from_bytes(expect[4:8], "big")
    if total != len(expect):
        add("dtb-长度自检", "FAIL", f"头里 totalsize={total}，文件实际 {len(expect)} 字节")
        return
    if got[:4] != b"\xd0\x0d\xfe\xed":
        add("dtb-魔数", "FAIL", f"镜像段首 4 字节 {got[:4].hex()} 不是 d00dfeed")
        return
    # `.dtb` 段在 fire_dtb.s 里有 .align 4 收尾，段长会比 DTB 本身多几个字节；
    # 多出来的必须是纯 0 对齐填充，非零就是嵌进了别的东西。
    if len(got) < len(expect):
        add("dtb-一致", "FAIL",
            f"段长 {len(got)} < 文件 {len(expect)}，镜像里的 DTB 被截断了")
        return
    pad = got[len(expect):]
    if any(pad):
        add("dtb-一致", "FAIL",
            f"DTB 之后还有 {len(pad)} 字节非零内容：{pad.hex(' ')[:60]}")
        return
    body = got[: len(expect)]
    if body != expect:
        first = next(i for i, (a, b) in enumerate(zip(body, expect)) if a != b)
        add("dtb-一致", "FAIL",
            f"首个差异在偏移 {first}：镜像={body[first]:02x} 文件={expect[first]:02x}；"
            "说明 project/dts/fire_dtb.o 未随 fire.dtb 重编")
        return
    add("dtb-一致", "PASS",
        f"{len(expect)} 字节逐字节一致（totalsize={total}，尾部对齐填充 {len(pad)} 字节全零）",
        {"bytes": len(expect), "pad": len(pad)})


def check_clock() -> None:
    """板上 168 MHz + 48 MHz 契约：PLLCFGR 的 M/N/P/Q 与 SWS 必须同时成立。

    只看 banner / boot_stage 发现不了主频回退；PLLQ 若退回 180 MHz 组合，
    USB/SDIO 的 48 MHz 就没了。PWR->CR 的 VOS 也一并核。"""
    raw = cap.run_openocd(["init", "halt", "mdw 0x40023800 3", "mdw 0x40007000 2"])
    words = mdw_words(raw, 0x40023800)
    if len(words) != 3:
        add("clock-契约", "FAIL", f"RCC 三寄存器读取失败：期望 3 字，解析到 {len(words)} 字\n{raw[-400:]}")
        return
    _cr, pll, cfgr = words
    pwr = mdw_words(raw, 0x40007000)
    m = pll & 0x3F
    n = (pll >> 6) & 0x1FF
    p = (((pll >> 16) & 0x3) + 1) * 2
    q = (pll >> 24) & 0xF
    src_hse = bool((pll >> 22) & 1)
    sws = (cfgr >> 2) & 3
    sys_mhz = 25 / m * n / p if m else 0
    q_mhz = 25 / m * n / q if m and q else 0
    bad = []
    if not src_hse:
        bad.append(f"PLL 源不是 HSE（PLLCFGR=0x{pll:08x}）")
    if (m, n, p, q) != (25, 336, 2, 7):
        bad.append(f"M/N/P/Q={m}/{n}/{p}/{q}，期望 25/336/2/7")
    if sws != 2:
        bad.append(f"CFGR SWS={sws}，期望 2（PLL）")
    if pwr and (pwr[0] & 0x4000) == 0:
        bad.append(f"PWR->CR VOS 位未置位（CR=0x{pwr[0]:08x}），期望 scale1")
    detail = (f"HSE/PLLM={m}/PLLN={n}/PLLP={p}/PLLQ={q} → "
              f"SYSCLK={sys_mhz:.0f} MHz、PLLQ={q_mhz:.0f} MHz、SWS={sws}")
    if bad:
        add("clock-契约", "FAIL", "；".join(bad))
    else:
        add("clock-契约", "PASS", detail, {"pllcfgr": f"0x{pll:08x}", "cfgr": f"0x{cfgr:08x}"})


def check_led_pwm() -> None:
    """LED 三路必须真的跑在 TIM5 PWM 上，而不是退回 GPIO 开关。

    核 CR1.CEN、ARR、CCR1..3 与 GPIOH 的 MODER/AFRH。
    应用层现在跑红/绿/蓝呼吸 + 彩灯渐变，采样点落在动画中，
    CCR 是动态值，不再断言固定单色帧；只校验寄存器范围与 PWM 形态。
    20 kHz 对应 84 MHz / 4200。"""
    raw = cap.run_openocd([
        "init", "halt",
        "mdw 0x40000C00 1",   # TIM5_CR1
        "mdw 0x40000C2C 5",   # ARR, RCR, CCR1, CCR2, CCR3
        "mdw 0x40021C00 1",   # GPIOH_MODER
        "mdw 0x40021C24 1",   # GPIOH_AFRH
    ])
    cr1 = mdw_words(raw, 0x40000C00)
    tim = mdw_words(raw, 0x40000C2C)
    moder = mdw_words(raw, 0x40021C00)
    afrh = mdw_words(raw, 0x40021C24)
    if len(cr1) != 1 or len(tim) != 5 or len(moder) != 1 or len(afrh) != 1:
        add("led-pwm", "FAIL",
            f"TIM5/GPIOH 寄存器读取不完整：cr1={len(cr1)} tim={len(tim)} "
            f"moder={len(moder)} afrh={len(afrh)}\n{raw[-400:]}")
        return

    arr = tim[0]
    ccr = tim[2:5]
    span = arr + 1
    bad = []
    if (cr1[0] & 0x1) == 0:
        bad.append(f"TIM5_CR1.CEN=0（CR1=0x{cr1[0]:08x}），PWM 没启动")
    if arr != 4199:
        bad.append(f"ARR={arr}，期望 4199（84 MHz / 20 kHz - 1）")
    for i, value in enumerate(ccr):
        if value > span:
            bad.append(f"CCR{i + 1}={value}，超出 0..{span}（PWM 占空比范围）")
    if ((moder[0] >> 20) & 0x3F) != 0x2A:
        bad.append(f"GPIOH MODER PH10..12={(moder[0] >> 20) & 0x3F:#04x}，期望 0x2a（AF 模式）")
    if ((afrh[0] >> 8) & 0xFFF) != 0x222:
        bad.append(f"GPIOH AFRH PH10..12={(afrh[0] >> 8) & 0xFFF:#05x}，期望 0x222（AF2）")

    detail = (f"TIM5 CEN={cr1[0] & 1} ARR={arr} CCR={ccr[0]}/{ccr[1]}/{ccr[2]}（动画帧） "
              f"→ {84000000 / span:.0f} Hz；PH10..12 AF2 PWM")
    if bad:
        add("led-pwm", "FAIL", "；".join(bad))
    else:
        add("led-pwm", "PASS", detail,
            {"arr": arr, "ccr": ccr, "frequency_hz": 84000000 // span})


# ---- 模拟按键：不用手指，用调试口拉引脚 ----
# 两键在板上都是"外部下拉 + 高有效"，所以把引脚切成推挽输出并写 1 就等于按下。
KEY_SIM_PINS = {"key1": (0x40020000, 0), "key2": (0x40020800, 13)}
KEY_SIM_LINE = {
    "key1短按": "KEY1 short: wake + home",
    "key1长按": "KEY1 long: screen sleep",
    "key2短按": "KEY2 short: alarm ack",
    "key2长按": "KEY2 long: screen lock toggle",
    "双键组合": "combo 5s: maintenance request",
}


def _gpio_reg(base: int, off: int) -> int:
    addr = base + off
    raw = cap.run_openocd(["init", "halt", f"mdw 0x{addr:08x} 1", "resume"])
    words = mdw_words(raw, addr)
    if len(words) != 1:
        raise RuntimeError(f"读 0x{addr:08x} 失败：{raw[-200:]}")
    return words[0]


def _key_force(pins: list[tuple[int, int, int, int]], hold_ms: int) -> str:
    """把若干引脚临时改成输出并拉高 hold_ms，然后按原值还原。

    pins 是 (port_base, bit, 原 MODER, 原 ODR)。全程 halt 写寄存器、resume 跑
    轮询，松手后立刻把 MODER/ODR 落回读到的原值——不靠"默认值碰巧一样"。
    """
    setup: list[str] = []
    restore: list[str] = []
    for base, bit, moder, odr in pins:
        mask = 0x3 << (bit * 2)
        setup.append(f"mww 0x{base:08x} 0x{(moder & ~mask) | (0x1 << (bit * 2)):08x}")
        setup.append(f"mww 0x{base + 0x14:08x} 0x{odr | (1 << bit):08x}")
        # 还原顺序：先 ODR 回原值，再 MODER 回输入，避免"输入瞬间还挂着 1"
        restore.insert(0, f"mww 0x{base:08x} 0x{moder:08x}")
        restore.insert(0, f"mww 0x{base + 0x14:08x} 0x{odr:08x}")
    return cap.run_openocd(["init", "halt"] + setup +
                           ["resume", f"sleep {hold_ms}", "halt"] + restore +
                           ["resume", "shutdown"])


def _key_state(ser, name: str) -> str | None:
    raw = shell_cmd(ser, f"cat /dev/key/{name}/state", timeout=1.2, idle=0.25)
    for line in raw.decode("ascii", "replace").splitlines():
        word = line.strip()
        if word in ("0", "1"):
            return word
    return None


def check_key_sim(shell_port: str) -> None:
    """模拟按键：引脚注入 → bsl_key → fml_key（消抖/短按/长按/组合）→ apl_key → logcat。

    用例按"一次按压的时长"分层：<2 s 短按、>2 s 长按、双键同按 >5 s 组合。
    组合用例额外要求这段时间**不能**冒出单键长按/短按行——组合候选期间压掉
    单键事件是 fml_key 的既定语义，漏了就是按键会"一按两响"。
    """
    ser = open_port(shell_port)
    try:
        ser.reset_input_buffer()
        ser.write(b"\r\n")
        time.sleep(0.2)
        ser.reset_input_buffer()

        saved = {name: (_gpio_reg(base, 0x00), _gpio_reg(base, 0x14))
                 for name, (base, _bit) in KEY_SIM_PINS.items()}

        bad: list[str] = []
        for name, (base, bit) in KEY_SIM_PINS.items():
            moder = saved[name][0]
            mode = (moder >> (bit * 2)) & 0x3
            if mode != 0x0:
                bad.append(f"{name} 上电 MODER={mode:#04b}，期望 0b00（输入）")
            state = _key_state(ser, name)
            if state != "0":
                bad.append(f"{name} 上电 /dev/key/state={state}，期望 0（未按）")
        if bad:
            add("key-静态", "FAIL", "；".join(bad))
        else:
            add("key-静态", "PASS",
                f"两键均为输入、上电 state=0（PA0 MODER=0x{saved['key1'][0]:08x}、"
                f"PC13 MODER=0x{saved['key2'][0]:08x}）")

        def scenario(label: str, pins: list[tuple[int, int, int, int]],
                     hold_ms: int, expect: str, forbid: tuple[str, ...] = (),
                     mid_expect: str | None = None) -> None:
            shell_cmd(ser, "logcat -c", timeout=1.5, idle=0.4)
            th = threading.Thread(target=_key_force, args=(pins, hold_ms))
            th.start()
            mid_state = None
            if mid_expect is not None:
                time.sleep(0.35)
                mid_state = _key_state(ser, "key1")
            th.join()
            time.sleep(0.4)
            text = shell_cmd(ser, "logcat -d", timeout=3.0, idle=0.8).decode("ascii", "replace")
            problems = []
            if expect not in text:
                problems.append(f"logcat 里没有「{expect}」；实收={text.strip()[-200:]!r}")
            for word in forbid:
                if word in text:
                    problems.append(f"这段时间不该出现「{word}」")
            if mid_expect is not None and mid_state != mid_expect:
                problems.append(f"按住期间 state={mid_state}，期望 {mid_expect}")
            for name in KEY_SIM_PINS:
                state = _key_state(ser, name)
                if state != "0":
                    problems.append(f"松开后 {name} state={state}，期望 0")
            if problems:
                add(f"key-{label}", "FAIL", "；".join(problems))
            else:
                add(f"key-{label}", "PASS",
                    f"按住 {hold_ms} ms → logcat 命中「{expect}」，松开后两键 state=0")

        scenario("key1短按", [(*KEY_SIM_PINS["key1"], *saved["key1"])], 1500,
                 KEY_SIM_LINE["key1短按"], mid_expect="1")
        scenario("key1长按", [(*KEY_SIM_PINS["key1"], *saved["key1"])], 2300,
                 KEY_SIM_LINE["key1长按"])
        scenario("key2短按", [(*KEY_SIM_PINS["key2"], *saved["key2"])], 900,
                 KEY_SIM_LINE["key2短按"])
        scenario("key2长按", [(*KEY_SIM_PINS["key2"], *saved["key2"])], 2300,
                 KEY_SIM_LINE["key2长按"])
        scenario("双键组合",
                 [(*KEY_SIM_PINS["key1"], *saved["key1"]),
                  (*KEY_SIM_PINS["key2"], *saved["key2"])], 5800,
                 KEY_SIM_LINE["双键组合"],
                 forbid=("KEY1 long", "KEY2 long"))

        # 空跑对照：同样清环、同样等一段时间，但一次都不注入。
        # 没有这条，前面每项 PASS 都可能只是环里残留的旧行被当成了本次事件。
        shell_cmd(ser, "logcat -c", timeout=1.5, idle=0.4)
        time.sleep(1.4)
        text = shell_cmd(ser, "logcat -d", timeout=3.0, idle=0.8).decode("ascii", "replace")
        leaked = [w for w in ("KEY1", "KEY2", "combo 5s") if w in text]
        if leaked:
            add("key-空跑对照", "FAIL", f"没注入却出现 {leaked}，环里残留或事件自激：{text.strip()[-160:]!r}")
        else:
            add("key-空跑对照", "PASS", "清环后静置 1.4 s，logcat 无任何 KEY1/KEY2/combo 行")

        # 注入机制自证：同一条 mww 路径去驱动一个耳朵能验收的引脚（PI11 蜂鸣器）。
        # 门限分类、state 回读都还是"软件读到软件"，这一条给的是独立见证：
        # 写 PI11 能让 pad 真的升高并且蜂鸣器响，说明同一套注入动作对 PA0/PC13 同样有效。
        # 必须一个 openocd 会话做完：两个进程同时抢同一个 CMSIS-DAP 会直接
        # "unable to find a matching CMSIS-DAP device"，所以不并发、在会话内 settle 后再读。
        gi = (0x40022000, 11)
        saved_i = (_gpio_reg(gi[0], 0x00), _gpio_reg(gi[0], 0x14))
        mask_i = 0x3 << (gi[1] * 2)
        raw = cap.run_openocd([
            "init", "halt",
            f"mww 0x{gi[0]:08x} 0x{(saved_i[0] & ~mask_i) | (0x1 << (gi[1] * 2)):08x}",
            f"mww 0x{gi[0] + 0x14:08x} 0x{saved_i[1] | (1 << gi[1]):08x}",
            "resume", "sleep 250",
            f"mdw 0x{gi[0] + 0x14:08x} 1",
            f"mdw 0x{gi[0] + 0x10:08x} 1",
            "halt",
            f"mww 0x{gi[0] + 0x14:08x} 0x{saved_i[1]:08x}",
            f"mww 0x{gi[0]:08x} 0x{saved_i[0]:08x}",
            "resume", "shutdown",
        ])
        odr = _first_word(raw, gi[0] + 0x14)
        idr = _first_word(raw, gi[0] + 0x10)
        problems = []
        if odr is None or (odr >> gi[1]) & 1 != 1:
            problems.append(f"注入期间 GPIOI->ODR 未置 PI11=1（{odr}）")
        if idr is None or (idr >> gi[1]) & 1 != 1:
            problems.append(f"注入期间 GPIOI->IDR 未读到高电平（{idr}）"
                            "——只改了影子寄存器，pad 没动")
        back_i = (_gpio_reg(gi[0], 0x00), _gpio_reg(gi[0], 0x14))
        if back_i != saved_i:
            problems.append(f"PI11 未还原：MODER/ODR=0x{back_i[0]:08x}/0x{back_i[1]:08x}")
        if problems:
            add("key-注入自证(蜂鸣器)", "FAIL", "；".join(problems))
        else:
            add("key-注入自证(蜂鸣器)", "PASS",
                f"同一 mww 路径拉高 PI11 250 ms：ODR=0x{odr:08x}、IDR=0x{idr:08x} "
                "bit11 均为 1（pad 真升高、蜂鸣器可闻），随后已还原")

        # 按键→蜂鸣（apl_key_beep）：一次事件必须让 PI11 打高 ~60 ms。
        # 这里不猜时长，直接在"事件该发生的时刻"高频采 GPIOI->ODR：
        # 短按事件在松开沿，长按事件在按住满 2 s 时，两处各给一段采样窗。
        gpioi = (0x40022000, 11)
        saved_i2 = (_gpio_reg(gpioi[0], 0x00), _gpio_reg(gpioi[0], 0x14))
        mask = 0x3

        def pulse(hold_ms: int, sample_at_ms: int, count: int,
                  after_release: bool = False) -> int:
            """after_release=True：松开之后再采（短按事件在松开沿）；
            否则按住到 sample_at_ms 开始采（长按事件在按住满 2 s 时）。"""
            base, _bit, moder, odr = (*KEY_SIM_PINS["key1"], *saved["key1"])
            cmds = ["init", "halt",
                    f"mww 0x{base:08x} 0x{(moder & ~mask) | 0x1:08x}",
                    f"mww 0x{base + 0x14:08x} 0x{odr | 0x1:08x}",
                    "resume"]
            if after_release:
                cmds += [f"sleep {hold_ms}", "halt",
                         f"mww 0x{base + 0x14:08x} 0x{odr:08x}",
                         f"mww 0x{base:08x} 0x{moder:08x}", "resume"]
            else:
                cmds += [f"sleep {sample_at_ms}"]
            cmds += [f"mdw 0x{gpioi[0] + 0x14:08x} 1"] * count
            if not after_release:
                cmds += [f"sleep {max(1, hold_ms - sample_at_ms)}", "halt",
                         f"mww 0x{base + 0x14:08x} 0x{odr:08x}",
                         f"mww 0x{base:08x} 0x{moder:08x}", "resume"]
            cmds += ["shutdown"]
            raw = cap.run_openocd(cmds)
            samples = [int(m, 16) for m in
                       re.findall(r"0x40022014:\s*([0-9a-fA-F]{8})", raw, re.I)]
            return sum(1 for v in samples if (v >> gpioi[1]) & 1)

        short_hits = pulse(1500, 0, 1200, after_release=True)   # 短按：松开后采
        long_hits = pulse(2600, 1900, 900)                       # 长按：扣住 2 s 发声窗
        back_i = (_gpio_reg(gpioi[0], 0x00), _gpio_reg(gpioi[0], 0x14))
        problems = []
        if short_hits == 0:
            problems.append("短按后 PI11 没被打高（apl_key_beep 没跑或蜂鸣器没接上）")
        if long_hits == 0:
            problems.append("长按 2 s 时 PI11 没被打高（长按事件没响）")
        if back_i != saved_i2:
            problems.append(f"PI11 的 MODER/ODR 未还原："
                            f"0x{back_i[0]:08x}/0x{back_i[1]:08x}")
        if problems:
            add("key-按键响铃", "FAIL", "；".join(problems))
        else:
            add("key-按键响铃", "PASS",
                f"短按/长按各响一次：PI11 采样命中 {short_hits}/{long_hits} 次高电平"
                f"（≈60 ms 脉冲），引脚已还原")

        # 还原核对：MODER/ODR 必须回到注入前读到的原值，而不是"看起来像输入就行"
        bad = []
        for name, (base, _bit) in KEY_SIM_PINS.items():
            moder, odr = _gpio_reg(base, 0x00), _gpio_reg(base, 0x14)
            if (moder, odr) != saved[name]:
                bad.append(f"{name} MODER/ODR 未还原：0x{moder:08x}/0x{odr:08x} "
                           f"≠ 0x{saved[name][0]:08x}/0x{saved[name][1]:08x}")
        if bad:
            add("key-引脚还原", "FAIL", "；".join(bad))
        else:
            add("key-引脚还原", "PASS", "两键 MODER/ODR 已按注入前的原值还原，无残留输出")
    finally:
        ser.close()


def check_reset(port: str, elf: Path, cycles: int, window: float,
                variant: str = "userdebug") -> None:
    """N 轮复位：banner 逐字节稳定 + 运行态快照轮间一致 + 不变量成立。"""
    addrs = resolve_syms(elf)
    names = list(SYMS)

    baselines: list[bytes] = []
    snaps: list[dict[str, object]] = []
    for i in range(1, cycles + 1):
        boot = capture_boot(port, window, variant)
        if variant == "user" and boot.startswith(b"OK\r\n"):
            boot = boot[len(b"OK\r\n"):]       # 剥掉 AT+LOG=1 的应答行
        time.sleep(1.2)                      # 让设备初始化和 LED 首次设色跑完再读
        snap = snapshot(read_syms(addrs, names))

        tag = f"第 {i}/{cycles} 轮"
        if boot.startswith(BANNER):
            # banner 之后允许运行期日志（当前骨架没有周期任务，正常应无输出）：
            # 每行必须是 `[层][模块] ` 开头并以 \r\n 收尾，层与模块都不能省略。
            # 层标签大写（APL/FML/BSL/OSL/HAL），模块小写/数字（2–8 字符）。
            tail = boot[len(BANNER):]
            bad_lines = [
                ln for ln in tail.split(b"\r\n")
                if ln and not re.match(
                    rb"^\[[A-Z]{3,4}\]\[[a-z0-9]{2,8}\] [\x20-\x7e]*$", ln)
            ]
            if bad_lines:
                add(f"reset-banner {tag}", "FAIL",
                    "banner 之后的运行日志不合格式：" + " / ".join(
                        ln.decode("ascii", "replace")[:40] for ln in bad_lines[:3]))
        else:
            n = min(len(boot), len(BANNER))
            first = next((k for k in range(n) if boot[k] != BANNER[k]), n)
            add(f"reset-banner {tag}", "FAIL",
                f"抓到 {len(boot)} 字节（banner 应 {len(BANNER)} 字节且在最前），"
                f"首个差异在偏移 {first}；实收={hexdump(boot)[:160]}")
        baselines.append(boot[: len(BANNER)] if boot.startswith(BANNER) else boot)

        bad = invariants(snap)
        if bad:
            add(f"reset-不变量 {tag}", "FAIL", "；".join(bad))
        else:
            # tick 的**绝对值**不代表"上电以来"：osl_tick_ms_align() 把它对齐到
            # DWT->CYCCNT 的折算值，而 CYCCNT 属调试域、系统复位不清零、25.6 s
            # 回绕一次（接调试器时必然如此）。所有判据都只用差分，别按绝对值下结论。
            add(f"reset-不变量 {tag}", "PASS",
                f"boot_stage=0 bsl_err=0 stack0={snap['stack_free_min0']}w "
                f"stack1={snap['stack_free_min1']}w "
                f"stack2={snap['stack_free_min2']}w stack3={snap['stack_free_min3']}w "
                f"tick(绝对值,受DWT跨复位影响)={snap['tick_ms']}")
        snaps.append(snap)

    # 轮间一致：栈水位按带宽比，其余字段逐字节比（g_tick_ms 是单调量，不比）
    if snaps:
        keys = [k for k in snaps[0] if k not in VOLATILE]
        diffs: list[str] = []
        ref = snaps[0]
        for idx, s in enumerate(snaps[1:], start=2):
            for k in keys:
                if not k.startswith("stack_free_min"):
                    if s[k] != ref[k]:
                        diffs.append(f"第{idx}轮 {k}: {s[k]} ≠ {ref[k]}")
                    continue
                a, b = int(s[k]), int(ref[k])
                if a == 0xFFFFFFFF or b == 0xFFFFFFFF or abs(a - b) > STACK_BAND_WORDS:
                    diffs.append(f"第{idx}轮 {k}: {b} → {a}（带宽 ±{STACK_BAND_WORDS}）")
        bands = "、".join(
            f"{k.replace('stack_free_min', 'stack')}={min(int(x[k]) for x in snaps)}.."
            f"{max(int(x[k]) for x in snaps)}w"
            for k in keys if k.startswith("stack_free_min"))
        if diffs:
            add("reset-轮间一致", "FAIL", "；".join(diffs[:6]))
        else:
            add("reset-轮间一致", "PASS",
                f"{cycles} 轮 {len(keys)} 个字段一致（栈水位按 ±{STACK_BAND_WORDS} word 带宽：{bands}）")
    if baselines:
        if len(set(baselines)) == 1 and baselines[0] == BANNER:
            add("reset-banner稳定", "PASS",
                f"{cycles} 轮 banner 均为 {len(BANNER)} 字节同内容，其后运行日志格式合规")
        else:
            add("reset-banner稳定", "FAIL",
                f"{cycles} 轮里 banner 出现 {len(set(baselines))} 种内容/长度，不满足逐字节稳定")


def pick_shell_port(exclude: str | None) -> str | None:
    """找 shell 口（USART3）：逐个候选发一条 `help`，谁回 `commands:` 就是它。

    不按 CH340/FTDI 名字猜——这台机器上 USART1 走 CH340、USART3 走 FTDI，
    别处的板子可能正好相反。探一次比写死名字稳。
    """
    try:
        from serial.tools import list_ports
    except Exception:
        return None
    cands = [p.device for p in list_ports.comports() if p.device != exclude]
    for dev in cands:
        try:
            ser = open_port(dev)
        except Exception:
            continue
        try:
            ser.reset_input_buffer()
            ser.write(b"\r\nhelp\r\n")
            buf = bytearray()
            t0 = time.monotonic()
            while time.monotonic() - t0 < 1.0:
                chunk = ser.read(256)
                if chunk:
                    buf.extend(chunk)
                    if b"commands:" in buf:
                        return dev
        finally:
            ser.close()
    return None


def shell_cmd(ser, line: str, timeout: float = 4.0, idle: float = 1.0) -> bytes:
    """发一条命令行，读到提示符（`> `）为止；提示符丢了就按空闲/超时收尾。

    不看固定时长：`help` 有二十多行、logcat 要分块吐环，115200 下都超过 1 s，
    按时间截会把"回得慢"误判成"内容不对"。
    """
    ser.reset_input_buffer()
    ser.write((line + "\r\n").encode())
    buf = bytearray()
    t0 = last = time.monotonic()
    # 认提示符要认整行（`<sn>:<cwd>> `），不能只看结尾的 "> "：
    # `help` 里 `echo <value> > <path>` 本身就带 "> "，按结尾判会在那里提前收工。
    prompt = re.compile(rb"(?:^|\n)[0-9A-Fa-f]{4,}:[^\r\n]*> $")
    while time.monotonic() - t0 < timeout:
        chunk = ser.read(256)
        if chunk:
            buf.extend(chunk)
            last = time.monotonic()
            if prompt.search(bytes(buf[-64:])):
                break
        elif buf and time.monotonic() - last > idle:
            break
    return bytes(buf)


def check_shell(port: str, elf: Path) -> None:
    """板上 shell 冒烟：USART3 RX 中断 → REPL → VFS → logcat 全链路。

    宿主机单测只能贴桩测 REPL 状态机，真正把"中断收到的字节交给状态机"这
    一段是桩不出来的（周期、半包、提示符时序都在硬件上）。
    """
    version = elf.stem.split("_", 1)[1] if "_" in elf.stem else elf.stem
    ser = open_port(port)
    try:
        ser.reset_input_buffer()
        ser.write(b"\r\n")
        time.sleep(0.2)
        ser.reset_input_buffer()

        cases = [
            ("help 命令表", "help", [b"commands:", b"logcat [-d|-c]", b"write <path> <value>"]),
            ("pwd 在根", "pwd", [b"\r\n/\r\n"]),
            ("ls / 只有 dev", "ls /", [b"\r\ndev/\r\n"]),
            ("ls -a /dev 带模式", "ls -a /dev", [b"dr-x led/\r\n", b"dr-x uart/\r\n"]),
            ("uname 版本", "uname", [f"stm32f429 freertos {version}\r\n".encode()]),
            ("uptime 有读数", "uptime", [b"\r\nup "]),
            ("cat 读 LED 模式", "cat /dev/led/state", [b"\r\nauto\r\n"]),
            ("未知命令有提示", "nosuchcmd", [b"unknown command; type 'help'\r\n"]),
            ("VFS 拒绝非法值", "write /dev/led/state 1", [b"ERROR"]),
        ]
        for name, line, wants in cases:
            raw = shell_cmd(ser, line)
            miss = [w for w in wants if w not in raw]
            if miss:
                add(f"shell-{name}", "FAIL",
                    f"`{line}` 回包里缺 {miss[0]!r}；实收={raw.decode('ascii', 'replace')[:400]!r}")
            elif not raw.rstrip().endswith(b">"):
                add(f"shell-{name}", "FAIL",
                    f"`{line}` 之后没回到提示符；实收={raw.decode('ascii', 'replace')[:400]!r}")
            else:
                add(f"shell-{name}", "PASS", f"`{line}` → {len(raw)} B，提示符已回")

        # logcat：除了抬头，还要验**每条记录都单独一行**。行终止符现在由
        # osl_log_line_build 统一补（tpad/eeprom 曾漏过，两条粘成一行）。
        raw = shell_cmd(ser, "logcat -d", timeout=2.5)
        text = raw.decode("ascii", "replace")
        problems = []
        if "[logcat] " not in text or " lost " not in text:
            problems.append("缺 logcat 抬头")
        if f"[FML][core] version {version}" not in text:
            problems.append(f"环里没有本版固件的 version 行（{version}）")
        # 板级时钟事实：banner 里这行是"DTB clocks 节点 ↔ HAL 常量"核对通过后的
        # 唯一可复核读数（fml_core 的闸门拦错频率，这里拦"读数没打/打错"）。
        if "[FML][core] hse 25000000 lse 32768" not in text:
            problems.append("环里没有板级时钟事实行（[FML][core] hse 25000000 lse 32768）")
        glued = [ln for ln in text.split("\r\n")
                 if ln.count("[FML][") + ln.count("[APL][") + ln.count("[BSL][") > 1]
        if glued:
            problems.append(f"有记录粘行：{glued[0][:60]!r}")
        if problems:
            add("shell-logcat 行完整", "FAIL", "；".join(problems))
        else:
            add("shell-logcat 行完整", "PASS",
                f"{len(raw)} B，抬头 + version 行在内，每条记录独立成行")
    finally:
        ser.close()


def check_fault(port: str, elf: Path) -> None:
    """硬故障现场：注入 MemManage → panic 记录 → 三灯全亮 → IWDG 复位 → 现场跨复位保留。

    注入不改固件：把 PC 指到 0xFFFFFFFE（bit0=0，取指即 INVSTATE）再放行，等于
    "程序跳飞了"。这是唯一能证明 osl_panic_fault 那条链的办法——它在宿主机上只能桩掉。
    """
    addrs = resolve_syms(elf)
    rec = addrs["g_panic_record"]
    # PANIC_MAGIC 是 0x50414E43（"PANC" 按书写顺序当字看），不是按小端装出来的 0x434E4150。
    magic_word = 0x50414E43

    def words(off: int, n: int) -> list[int]:
        a = rec + off
        raw = cap.run_openocd(["init", "halt", f"mdw 0x{a:08x} {n}", "resume"])
        return cap.parse_mdw_groups(raw, a)[-1]

    head = words(0, 2)                     # magic, code
    kind = words(36, 1)[0]                 # fault_kind
    pc = words(96, 1)[0]                   # fault_pc
    seq_before = words(104, 1)[0]          # seq
    has_record_before = (head[0] == magic_word)

    cap.run_openocd(["init", "halt", "reg pc 0xfffffffe", "resume"])
    time.sleep(2.5)

    head = words(0, 2)
    kind = words(36, 1)[0]
    pc = words(96, 1)[0]
    seq = words(104, 1)[0]
    bad = []
    if head[0] != magic_word:
        bad.append(f"g_panic_record.magic={head[0]:08x}，不是 PANIC_MAGIC")
    if head[1] != 6:
        bad.append(f"code={head[1]}，期望 6（OSL_PANIC_HARDWARE_FAULT）")
    if pc != 0xFFFFFFFE:
        bad.append(f"fault_pc={pc:08x}，期望注入的 0xFFFFFFFE")
    if seq != (seq_before + 1 if has_record_before else 1):
        # 没有上一份现场（刚刷机/断过电，.noinit 是随机值）时 seq 必须从 1 起；
        # 有现场才要求 +1。两种都算证明"seq 不是常量"。
        want = f"{seq_before} 基础上 +1" if has_record_before else "1（此前没有有效现场）"
        bad.append(f"seq={seq}，期望 {want}")
    if bad:
        add("fault-panic 记录", "FAIL", "；".join(bad))
    else:
        add("fault-panic 记录", "PASS",
            f"magic=PANC code=6 fault_kind={kind} fault_pc=0x{pc:08x} seq={seq}")

    # panic 之后三灯全亮：LED 低电平点亮，故 ODR 的 PH10..12 全为 0。
    odr_addr = 0x40021C14
    raw = cap.run_openocd(["init", "halt", f"mdw 0x{odr_addr:08x} 1", "resume"])
    odr = cap.parse_mdw_groups(raw, odr_addr)[-1][0]
    if (odr >> 10) & 0x7 == 0:
        add("fault-三灯全亮", "PASS", f"GPIOH->ODR=0x{odr:08x}，PH10..12 全低（点亮）")
    else:
        add("fault-三灯全亮", "FAIL", f"GPIOH->ODR=0x{odr:08x}，PH10..12 = {((odr >> 10) & 7):03b}")

    # panic 末尾关中断自旋，靠 IWDG 32.7 s 复位；复位后 .noinit 必须还在。
    ser = open_port(port)
    try:
        ser.reset_input_buffer()
        got = bytearray()
        t0 = time.monotonic()
        while time.monotonic() - t0 < 45.0:
            chunk = ser.read(128)
            if chunk:
                got.extend(chunk)
                if BANNER in got:
                    break
    finally:
        ser.close()
    if BANNER in got:
        add("fault-IWDG 复位", "PASS",
            f"{time.monotonic() - t0:.1f} s 后重新收到 banner（关中断自旋被看门狗咬断）")
    else:
        add("fault-IWDG 复位", "FAIL",
            f"45 s 内没等到复位：实收 {len(got)} B；若 IWDG 在调试器下被冻结，本项需上板手测")

    head = words(0, 2)
    seq_after = words(104, 1)[0]
    csr = cap.parse_mdw_groups(
        cap.run_openocd(["init", "halt", f"mdw 0x{addrs['g_reset_csr']:08x} 1", "resume"]),
        addrs["g_reset_csr"])[-1][0]
    bad = []
    if head[0] != magic_word or head[1] != 6:
        bad.append(f"复位后现场丢了（magic={head[0]:08x} code={head[1]}）")
    if seq_after != seq:
        bad.append(f"seq 从 {seq} 变成 {seq_after}，不该在没有新 panic 时改")
    if (csr >> 29) & 1 == 0:
        bad.append(f"RCC->CSR=0x{csr:08x} 没有 IWDGRSTF（bit29），复位不是看门狗给的")
    if bad:
        add("fault-现场跨复位", "FAIL", "；".join(bad))
    else:
        add("fault-现场跨复位", "PASS",
            f".noinit 保留 magic/code/seq={seq_after}，RCC->CSR=0x{csr:08x} 命中 IWDGRSTF")


def check_soak(port: str, elf: Path, seconds: float) -> None:
    """长跑：串口全程盯重启 + tick 漂移 + 健康计数归零。"""
    addrs = resolve_syms(elf)
    names = list(SYMS)
    ser = open_port(port)
    stray = bytearray()
    try:
        ser.reset_input_buffer()
        t_start = time.monotonic()
        snap0 = snapshot(read_syms(addrs, names))
        bad = invariants(snap0)
        if bad:
            add("soak-起点", "FAIL", "；".join(bad))
        else:
            add("soak-起点", "PASS",
                f"tick={snap0['tick_ms']} ms，stack0={snap0['stack_free_min0']}w "
                f"stack1={snap0['stack_free_min1']}w "
                f"stack2={snap0['stack_free_min2']}w stack3={snap0['stack_free_min3']}w，健康计数归零")

        mid_done = False
        snap_mid = snap_last = None
        t_mid = t_last = t_start
        while True:
            now = time.monotonic()
            elapsed = now - t_start
            if elapsed >= seconds and snap_last is not None:
                break
            chunk = ser.read(64)
            if chunk:
                stray.extend(chunk)
            if not mid_done and elapsed >= seconds / 2 and seconds >= 6:
                # 中点样本：openocd 会话期间板子在跑（只在 mdw 那几毫秒 halt），
                # 串口由驱动缓冲兜住，回来继续排空。
                t_mid = time.monotonic()
                snap_mid = snapshot(read_syms(addrs, names))
                mid_done = True
            elif elapsed >= seconds and snap_last is None:
                t_last = time.monotonic()
                snap_last = snapshot(read_syms(addrs, names))
        snap_last = snap_last or snapshot(read_syms(addrs, names))
        wall_ms = (t_last - t_start) * 1000.0
        tick_ms = float(int(snap_last["tick_ms"]) - int(snap0["tick_ms"]))
        # 下界放宽到 0.97：采样时 halt 的几毫秒不计入 tick，只会让比值偏小。
        ratio = tick_ms / wall_ms if wall_ms > 0 else 0.0
        if int(snap_last["tick_ms"]) < int(snap0["tick_ms"]):
            add("soak-tick漂移", "FAIL",
                f"tick 回落：{snap0['tick_ms']} → {snap_last['tick_ms']}，期间复位过")
        elif not 0.97 <= ratio <= 1.03:
            add("soak-tick漂移", "FAIL",
                f"{seconds:.0f} s 墙钟走 tick {tick_ms:.0f} ms，比值 {ratio:.3f}（允差 0.97~1.03）")
        else:
            add("soak-tick漂移", "PASS",
                f"{seconds:.0f} s 墙钟 / tick {tick_ms:.0f} ms，比值 {ratio:.3f}")

        # 第二任务（mon）已删除，不再用 mon_ticks 判活；调度器存活改由 tick 漂移
        # 与 LED 栈水位共同佐证：tick 在走说明 SysTick 在跑，stack0 非 UNSET 说明
        # LED 任务入口已执行。

        bad = invariants(snap_last)
        if bad:
            add("soak-终点", "FAIL", "；".join(bad))
        else:
            add("soak-终点", "PASS",
                f"boot_stage=0 bsl_err=0 tick(绝对值)={snap_last['tick_ms']} "
                f"stack0={snap_last['stack_free_min0']}w "
                f"stack1={snap_last['stack_free_min1']}w "
                f"stack2={snap_last['stack_free_min2']}w stack3={snap_last['stack_free_min3']}w")

        if snap_mid is not None:
            bad_mid = invariants(snap_mid)
            if bad_mid:
                add("soak-中点", "FAIL", "；".join(bad_mid))

        # 期间串口只要冒出 banner 片段，就是意外重启（IWDG 咬 / panic 复位）。
        if PROJECT_NAME.encode() in stray or b"debug ready" in stray:
            add("soak-无意外重启", "FAIL",
                f"长跑中收到 {len(stray)} 字节串口输出，含 banner 片段（说明复位过）：{hexdump(stray)[:120]}")
        else:
            add("soak-无意外重启", "PASS",
                f"期间无 banner 片段（收到 {len(stray)} 字节运行日志）")
    finally:
        ser.close()


# ------------------------------------------------------------------ 负测（破坏性）

# `build.py check` 的判据不是"永远返回通过"——这一组就是证明它真的会红。
# 每条：改哪个文件、把哪段换成哪段、期望 check 报出的原因片段。
# 片段取自各判据的失败文案，改文案时这里要跟着改 —— 这是有意的耦合：
# 文案变了而负测没跟着变，说明没人跑过它，这时报 FAIL 比报 PASS 有用。
NEG_CASES = [
    {
        "name": "越级引用（apl 直接 include hal）",
        "path": "apl/debug/src/apl_log.c",
        "old": '#include "apl_log.h"',
        "new": '#include "apl_log.h"\n#include "hal_log.h" /* 负测注入 */',
        "expect": "越级引用 apl→hal",
    },
    {
        "name": "层标签归属（bsl 打 APL 标签）",
        "path": "bsl/core/src/bsl_log.c",
        "old": 'osl_log_line_build(line, sizeof(line), "BSL"',
        "new": 'osl_log_line_build(line, sizeof(line), "APL"',
        "expect": "打 [APL] 标签",
    },
    {
        "name": "API 面（声明了但没人实现）",
        "path": "bsl/bus/inc/bsl_gpio.h",
        "old": "void bsl_gpio_input(",
        "new": "void bsl_gpio_input_probe(",
        "expect": "声明但镜像无符号",
    },
    {
        "name": "头守卫（删 #ifndef）",
        "path": "fml/core/inc/fml_log.h",
        "old": "#ifndef FML_LOG_H",
        "new": "",
        "expect": "没有配对的 #ifndef/#define 守卫",
    },
    {
        "name": "复位原因映射（POR 判成 PIN）",
        "path": "osl/core/src/osl_boot.c",
        "old": "g_reset_cause = OSL_RESET_POWER_ON;",
        "new": "g_reset_cause = OSL_RESET_PIN; /* 负测注入 */",
        "expect": "应为 OSL_RESET_POWER_ON",
    },
    {
        "name": "孤儿节点（clocks 没人读）",
        "path": "bsl/core/src/bsl_clock.c",
        "old": '#define CLOCK_NODE_COMPATIBLE "brd,board-clocks"',
        "new": '#define CLOCK_NODE_COMPATIBLE "brd,board-clock-old" /* 负测注入 */',
        "expect": "顶层设备节点没有消费者",
    },
    {
        "name": "时钟两份事实不一致",
        "path": "out/dts/fire.dts",
        "old": "hse-frequency = <25000000>;",
        "new": "hse-frequency = <8000000>; /* 负测注入 */",
        "expect": "板级时钟事实两份不一致",
    },
]


def _neg_env() -> dict[str, str]:
    env = dict(os.environ)
    bindir = cap.resolve_toolchain_bin()
    if bindir:
        env["PATH"] = str(bindir) + os.pathsep + env.get("PATH", "")
    env["PYTHONIOENCODING"] = "utf-8"
    return env


def _run_build_check() -> tuple[int, str]:
    """直接调 build.py check（不走 make），拿它自己的退出码与文案判红绿。"""
    proc = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "build" / "build.py"), "check"],
        cwd=str(ROOT),
        env=_neg_env(),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode, (proc.stdout or "") + (proc.stderr or "")


def check_negative(_elf: Path) -> None:
    """七条判据逐个注入坏样本，要求 check 变红且报出预期原因；finally 还原。

    前置：userdebug 已编过——API 面判据要同时读头文件与 ELF 符号，refcheck 固定读
    out/userdebug 的 ELF，所以这里也只认那一档。
    """
    userdebug = ROOT / "out" / "userdebug" / "objects" / "target"
    if not any(userdebug.glob("*.elf")):
        add("neg-前置", "FAIL", "out/userdebug 下没有 ELF：先 python scripts\\build\\build.py build")
        return

    code, text = _run_build_check()
    if code != 0:
        add("neg-基线", "FAIL", "干净的树上 check 就不通过，先修再跑负测：" + text[-400:].replace("\n", " ⏎ "))
        return
    add("neg-基线", "PASS", "干净树 check 通过（以下每条都应把它变红）")

    for index, case in enumerate(NEG_CASES, 1):
        label = f"neg-{index}-{case['name']}"
        path = ROOT / case["path"]
        if not path.exists():
            add(label, "FAIL", f"注入文件不存在：{case['path']}（用例已失效，改判据时同步改注入点）")
            continue
        backup = path.read_text(encoding="utf-8")
        started = time.time()
        try:
            if case["old"] not in backup:
                add(label, "FAIL", f"注入点找不到：{case['path']} 里没有 `{case['old'][:40]}`"
                                   "（文案改过就同步改用例，否则这条等于没测）")
                continue
            # 显式 newline="\n"：仓库源码是 LF，写回时别让占位符行混进 CRLF。
            path.write_text(backup.replace(case["old"], case["new"], 1),
                            encoding="utf-8", newline="\n")
            code, text = _run_build_check()
            hit = case["expect"] in text
            ok = code != 0 and hit
            detail = (f"check rc={code}，{'命中' if hit else '未命中'}「{case['expect']}」，"
                      f"{time.time() - started:.1f} s")
            if not ok:
                bad = [line.strip() for line in text.splitlines() if line.strip().startswith("!")]
                detail += "；实际报错：" + (" | ".join(bad[-2:]) if bad else "（无 ! 行）")
            add(label, "PASS" if ok else "FAIL", detail)
        finally:
            path.write_text(backup, encoding="utf-8", newline="\n")

    code, _ = _run_build_check()
    if code == 0:
        add("neg-还原后复跑", "PASS", "工作区已按内存备份还原，check 复跑通过")
    else:
        add("neg-还原后复跑", "FAIL", "还原后 check 仍不通过——工作区可能被写脏，先 git status 核对")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="功能稳定性回归（dtb / reset / soak）",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("--variant", default="userdebug", choices=["userdebug", "user"])
    ap.add_argument("--elf", default=None, help="直接指定 ELF（覆盖 --variant）")
    ap.add_argument("--port", default=None, help="串口设备，默认自动按 CH340/STLink 挑")
    ap.add_argument("--shell-port", default=None,
                    help="shell 口（USART3），默认自动探：谁回 commands: 就是谁")
    ap.add_argument(
        "--probe",
        choices=("stlink", "dap"),
        default="stlink",
        help="调试探针（默认 stlink；FireDAP 用 dap）",
    )
    ap.add_argument("--cycles", type=int, default=3, help="复位轮数（默认 3）")
    ap.add_argument("--window", type=float, default=3.0, help="每轮抓 banner 的窗口秒数")
    ap.add_argument("--soak", type=float, default=30.0, help="长跑秒数（默认 30）")
    ap.add_argument("--only", default="all",
                    choices=["all", "dtb", "reset", "key", "shell", "fault", "soak", "negative"])
    args = ap.parse_args(argv)

    elf = Path(args.elf) if args.elf else _default_elf(args.variant)
    if not elf.is_file():
        print(f"[FAIL] 找不到 ELF：{elf}，先 python build\\build.py build --variant {args.variant}")
        return 1

    print(f"ELF: {elf}")
    print(f"检查: {args.only}  复位轮数={args.cycles}  长跑={args.soak:.0f}s", flush=True)
    cap.set_probe(args.probe)

    need_port = args.only in ("all", "reset", "soak", "fault")
    port = pick_port(args.port) if need_port else None
    if need_port and port is None:
        # 不能记 SKIP 后照样返回 0：--only all 只跑 DTB 会伪装成“全通过”。
        # 串口是 reset/soak 的必需通道，缺失就明确失败。
        add("串口", "FAIL", "没找到可用串口：接上板子的 USB-UART，或用 --port COMx 指定；"
                          "只跑 dtb 可用 --only dtb")
        need_port = False

    if args.only in ("all", "dtb"):
        check_dtb(elf)
    if args.only == "all":
        check_clock()
        check_led_pwm()
    if args.only in ("all", "key", "shell"):
        # key 与 shell 共用同一个口：探测一次，别让 pick_shell_port 跑两遍
        shell_port = args.shell_port or pick_shell_port(port)
        if shell_port is None:
            add("shell", "FAIL", "没找到 shell 口：用 --shell-port COMx 指定（USART3 那一路）")
        else:
            if args.only in ("all", "key"):
                check_key_sim(shell_port)
            if args.only in ("all", "shell"):
                check_shell(shell_port, elf)
    if args.only in ("all", "reset") and need_port:
        # 复位回归：N 轮 banner 逐字节比对 + 运行态快照轮间一致。
        # 早先这条在这里漏了调用（`--only reset` 会跑 0 项、汇总 0/0/0 还退出 0），
        # 与文档里"推荐先跑 reset"的口径对不上；补回来。
        check_reset(port, elf, args.cycles, args.window, args.variant)
    if args.only in ("all", "fault") and need_port:
        check_fault(port, elf)
    if args.only in ("all", "soak") and need_port:
        check_soak(port, elf, args.soak)
    if args.only == "negative":
        # 破坏性自检不进 all：它会临时改写工作区文件、跑十轮 build.py check。
        check_negative(elf)

    fails = [r for r in RESULTS if r.status == "FAIL"]
    skips = [r for r in RESULTS if r.status == "SKIP"]
    print()
    print(f"汇总: {len(RESULTS)} 项 → PASS {len(RESULTS) - len(fails) - len(skips)}"
          f" / FAIL {len(fails)} / SKIP {len(skips)}")

    report_dir = ROOT / "out" / "tests"
    report_dir.mkdir(parents=True, exist_ok=True)
    tag = datetime.now().strftime("%Y_%m_%d-%H_%M_%S")
    path = report_dir / f"stability_{tag}.json"
    path.write_text(json.dumps({
        "when": tag,
        "elf": str(elf),
        "variant": args.variant,
        "port": port,
        "cycles": args.cycles,
        "soak_s": args.soak,
        "results": [{"name": r.name, "status": r.status, "detail": r.detail, "data": r.data}
                    for r in RESULTS],
    }, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"报告: {path}")
    return 1 if fails else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\n中断（可能停在 halt，补一次 resume 让板子继续跑）")
        cap.run_openocd(["init", "resume", "shutdown"])
        sys.exit(130)


