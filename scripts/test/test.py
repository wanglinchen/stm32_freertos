#!/usr/bin/env python3
"""scripts/test/test.py —— 功能稳定性回归（host 侧，一条命令跑完）

与同目录 test_case.md 的分工：test_case.md 是逐条验收清单（含人工 M 类项），
本脚本只承载**可自动判定**的稳定性部分，把"上电一次能跑"升级成
"重复上电一致 + 长时间运行不变形"。

可自动判定的五组检查（--only 可选其一）：

  dtb    : 镜像里 .dtb 段与 out/dts/fire.dtb 逐字节一致。
           防的是"改了 DTS 但 fire_dtb.o 没重编"，镜像里继续嵌旧整树
           ——2026-11-22 蜂鸣器极性改高有效后刷进去仍长鸣，就是这一类。
  reset  : N 轮复位，每轮抓启动串口 banner 逐字节与黄金串比对，
           再读一组运行态寄存器；轮与轮之间要求除 g_tick_ms 外完全一致。
           防的是"偶发丢字符 / 偶发初始化失败 / LED 或 DTB 错误码偶尔不同"。
  soak   : 长跑 T 秒，全程盯着串口（期间只要冒出 banner 就是意外重启），
           在首/中/尾各采一次 g_tick_ms 与墙钟对算 tick 漂移，
           并看启动阶段、bsl 错误、看门狗同步与健康计数是否保持归零。
           防的是"跑一会就复位、tick 走偏、IWDG 同步失败"。
  all    : dtb → clock 契约 → LED PWM 契约 → reset → soak 顺序跑（默认）。

用法（在仓库根目录执行）:

    python scripts\\test\\test.py                                # 默认 userdebug，3 轮 + 30 s 长跑
    python scripts\\test\\test.py --variant user --cycles 10 --soak 300
    python scripts\\test\\test.py --only soak --soak 120 --port COM3
    python scripts\\test\\test.py --only all --port COM3 --probe dap   # 野火 FireDAP（CMSIS-DAP）
    python scripts\\test\\test.py --only dtb --elf out/userdebug/objects/target/stm32f429_20261130_V15.elf

退出码：0 全通过（无 FAIL）；1 有 FAIL。报告落 out/tests/stability_<时间戳>.json。

注意：reset/soak 缺串口时记 FAIL，不再用 SKIP 伪装成通过；--only dtb 不需要串口。

串口独占：脚本自己开端口，别同时挂着别的串口助手，否则打不开端口直接报错。
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tempfile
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
if str(ROOT / "scripts" / "debug") not in sys.path:
    sys.path.insert(0, str(ROOT / "scripts" / "debug"))

import capture as cap  # noqa: E402  （复用 nm / openocd / mdw 解析）

BAUD = 115200

# 启动 banner 黄金串：bsl_serial_init() 从 DTB `brd,usart-ch340` 取参数，fml_log 负责文案。
# 改了文案/DTB label 就要改这里，否则断言失败是"提醒"，不是"缺陷"。
BANNER = f"\r\n{PROJECT_NAME}: USART1 115200 debug ready\r\n".encode()

# 与 osl_thread.h 的 OSL_THREAD_STACK_WORDS_DEFAULT 对齐；只用于栈水位合理区间。
STACK_WORDS_DEFAULT = 256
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
    "g_stack_free_min": 3,   # [0]=LED、[1]=key、[2]=AT 三个 app 任务
    "g_stack_slot_err": 1,   # 健康统计槽号越界计数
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
    stack0 = int(snap["stack_free_min0"])
    if stage == 0:
        # LED app 在任务入口采一次槽 0；UNSET 说明采样点没执行到。
        if stack0 == 0xFFFFFFFF:
            bad.append("g_stack_free_min[0]=UNSET，LED 任务没有采到栈水位")
        elif not 1 <= stack0 <= STACK_WORDS_DEFAULT:
            bad.append(
                f"g_stack_free_min[0]={stack0}，超出 1..{STACK_WORDS_DEFAULT} word；"
                "0 表示栈已用尽")
        # 槽 1/2 分别是 key app 与 AT app；三个槽都应采到 1..STACK_WORDS_DEFAULT。
        for idx, label in ((1, "key"), (2, "AT")):
            value = int(snap[f"stack_free_min{idx}"])
            if value == 0xFFFFFFFF:
                bad.append(
                    f"g_stack_free_min[{idx}]=UNSET，{label} 任务没有采到栈水位")
            elif not 1 <= value <= STACK_WORDS_DEFAULT:
                bad.append(
                    f"g_stack_free_min[{idx}]={value}，超出 1..{STACK_WORDS_DEFAULT} word；"
                    "0 表示栈已用尽")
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
                f"stack1={snap['stack_free_min1']}w stack2={snap['stack_free_min2']}w "
                f"tick(绝对值,受DWT跨复位影响)={snap['tick_ms']}")
        snaps.append(snap)

    # 轮间一致：除 g_tick_ms 外逐字段比
    if snaps:
        keys = [k for k in snaps[0] if k not in VOLATILE]
        diffs: list[str] = []
        ref = snaps[0]
        for idx, s in enumerate(snaps[1:], start=2):
            for k in keys:
                if s[k] != ref[k]:
                    diffs.append(f"第{idx}轮 {k}: {s[k]} ≠ {ref[k]}")
        if diffs:
            add("reset-轮间一致", "FAIL", "；".join(diffs[:6]))
        else:
            add("reset-轮间一致", "PASS", f"{cycles} 轮 {len(keys)} 个字段完全一致")
    if baselines:
        if len(set(baselines)) == 1 and baselines[0] == BANNER:
            add("reset-banner稳定", "PASS",
                f"{cycles} 轮 banner 均为 {len(BANNER)} 字节同内容，其后运行日志格式合规")
        else:
            add("reset-banner稳定", "FAIL",
                f"{cycles} 轮里 banner 出现 {len(set(baselines))} 种内容/长度，不满足逐字节稳定")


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
                f"stack1={snap0['stack_free_min1']}w stack2={snap0['stack_free_min2']}w，健康计数归零")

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
                f"stack1={snap_last['stack_free_min1']}w stack2={snap_last['stack_free_min2']}w")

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


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="功能稳定性回归（dtb / reset / soak）",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("--variant", default="userdebug", choices=["userdebug", "user"])
    ap.add_argument("--elf", default=None, help="直接指定 ELF（覆盖 --variant）")
    ap.add_argument("--port", default=None, help="串口设备，默认自动按 CH340/STLink 挑")
    ap.add_argument(
        "--probe",
        choices=("stlink", "dap"),
        default="stlink",
        help="调试探针（默认 stlink；FireDAP 用 dap）",
    )
    ap.add_argument("--cycles", type=int, default=3, help="复位轮数（默认 3）")
    ap.add_argument("--window", type=float, default=3.0, help="每轮抓 banner 的窗口秒数")
    ap.add_argument("--soak", type=float, default=30.0, help="长跑秒数（默认 30）")
    ap.add_argument("--only", default="all", choices=["all", "dtb", "reset", "soak"])
    args = ap.parse_args(argv)

    elf = Path(args.elf) if args.elf else _default_elf(args.variant)
    if not elf.is_file():
        print(f"[FAIL] 找不到 ELF：{elf}，先 python build\\build.py build --variant {args.variant}")
        return 1

    print(f"ELF: {elf}")
    print(f"检查: {args.only}  复位轮数={args.cycles}  长跑={args.soak:.0f}s", flush=True)
    cap.set_probe(args.probe)

    need_port = args.only in ("all", "reset", "soak")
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
    if args.only in ("all", "reset") and need_port:
        check_reset(port, elf, args.cycles, args.window, args.variant)
    if args.only in ("all", "soak") and need_port:
        check_soak(port, elf, args.soak)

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
