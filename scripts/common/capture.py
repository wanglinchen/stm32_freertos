#!/usr/bin/env python3
"""板上现场快照 → docs/archive/debug/<问题>_YYYY_MM_DD-HH_MM_SS/snapshot.md"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from datetime import datetime
from pathlib import Path

_HERE = Path(__file__).resolve().parent      # scripts/common
ROOT = _HERE.parents[1]                      # 仓库根
_SCRIPTS = _HERE.parent                      # scripts/
# 现场目录：原来在 scripts/debug/ 下，已按决定挪进 docs/archive/debug/（脚本目录只留代码）
CASE_ROOT = ROOT / "docs" / "archive" / "debug"

if str(_SCRIPTS) not in sys.path:
    sys.path.insert(0, str(_SCRIPTS))

from common.toolchain_env import (  # noqa: E402
    ENV_TOOLCHAIN_PREFIX,
    ENV_TOOLCHAIN_ROOT,
    apply,
    find_toolchain_bin,
)

# 与 scripts/flash/flash.py 同目录加载
import importlib.util

_flash_py = _SCRIPTS / "flash" / "flash.py"
_spec = importlib.util.spec_from_file_location("project_flash", _flash_py)
if _spec is None or _spec.loader is None:
    raise SystemExit(f"无法加载 {_flash_py}")
flash_mod = importlib.util.module_from_spec(_spec)
sys.modules["project_flash"] = flash_mod
_spec.loader.exec_module(flash_mod)

PANIC_MAGIC = 0x50414E43
BOOT_STAGE_MEANING = {
    0xFFFFFFFF: "启动早期哨兵：main 尚未完成第一阶段",
    0: "apl_core_init 成功；LED app 任务已跑 fml_led_open → bsl_led_open 并完成初始化/设色",
    1: "HAL_Init 失败（含其内部时钟配置）",
    2: "保留值（旧独立时钟阶段已并入 HAL_Init）",
    3: "bsl_core 外设阶段失败（DTB 头部/结构/字符串块校验）",
    4: "app 任务创建失败，或 LED app 任务里的 fml_led_open / fml_led_handle_init / fml_led_handle_set_level 失败（LED DTB/引脚/未就绪；4 为粘滞态）",
    5: "apl_core_init 成功、LED app 任务尚未完成初始化",
}
BSL_ERR_MEANING = {
    0: "BSL_OK",
    -1: "BSL_ERR_IO",
    -2: "BSL_ERR_TIMEOUT",
    -3: "BSL_ERR_INVAL",
    -4: "BSL_ERR_FDT_SHORT",
    -5: "BSL_ERR_FDT_MAGIC",
    -6: "BSL_ERR_FDT_TOTAL",
    -7: "BSL_ERR_FDT_VERSION",
    -8: "BSL_ERR_FDT_STRUCT",
    -9: "BSL_ERR_FDT_STRINGS",
    -10: "BSL_ERR_FDT_LAYOUT",
    -11: "BSL_ERR_LED_NODE",
    -12: "BSL_ERR_LED_GPIO",
    -13: "BSL_ERR_LED_NOT_READY",
    -14: "BSL_ERR_LED_PWM",
}
GPIOH_ODR = 0x40021C14
GPIOH_MODER = 0x40021C00
GPIOH_AFRH = 0x40021C24
TIM5_CR1 = 0x40000C00
TIM5_ARR = 0x40000C2C


def slug_problem(name: str) -> str:
    s = name.strip().lower()
    s = re.sub(r"[^\w\-]+", "-", s, flags=re.UNICODE)
    s = re.sub(r"-+", "-", s).strip("-")
    if not s:
        raise SystemExit("问题名不能为空")
    return s[:80]


def timestamp_tag() -> str:
    return datetime.now().strftime("%Y_%m_%d-%H_%M_%S")


def resolve_toolchain_bin() -> Path | None:
    env = apply()
    prefix = env.get(ENV_TOOLCHAIN_PREFIX, "arm-none-eabi-")
    root = env.get(ENV_TOOLCHAIN_ROOT)
    if root:
        bindir = Path(root) / "bin"
        for suffix in (".exe", ""):
            p = bindir / f"{prefix}nm{suffix}"
            if p.is_file():
                return bindir
    return find_toolchain_bin()


def tool_path(bindir: Path | None, name: str) -> str | None:
    if bindir is None:
        return None
    for suffix in (".exe", ""):
        p = bindir / f"{name}{suffix}"
        if p.is_file():
            return str(p)
    return None


def nm_symbol(elf: Path, symbol: str, nm_exe: str) -> int | None:
    out = subprocess.run(
        [nm_exe, "-n", str(elf)],
        check=False,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    for line in out.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2] == symbol:
            try:
                return int(parts[0], 16)
            except ValueError:
                continue
    return None


def addr2line(elf: Path, addr: int, exe: str) -> str:
    proc = subprocess.run(
        [exe, "-e", str(elf), "-f", f"0x{addr:08x}"],
        check=False,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    lines = [ln.strip() for ln in proc.stdout.splitlines() if ln.strip()]
    return " ".join(lines) if lines else "?"


_OPENOCD_INTERFACE = "interface/stlink_swd.cfg"
_OPENOCD_TRANSPORT: str | None = None


def set_probe(probe: str) -> None:
    """选择调试探针；旧默认是 ST-Link，FireDAP 需要 cmsis-dap + swd。"""
    global _OPENOCD_INTERFACE, _OPENOCD_TRANSPORT
    if probe == "dap":
        _OPENOCD_INTERFACE = "interface/cmsis-dap.cfg"
        _OPENOCD_TRANSPORT = "swd"
    else:
        _OPENOCD_INTERFACE = "interface/stlink_swd.cfg"
        _OPENOCD_TRANSPORT = None


def run_openocd(commands: list[str]) -> str:
    argv = flash_mod.openocd_server_argv(
        interface_cfg=_OPENOCD_INTERFACE,
        transport=_OPENOCD_TRANSPORT,
    )
    for cmd in commands:
        argv.extend(["-c", cmd])
    argv.extend(["-c", "exit"])
    env = flash_mod.apply_flash()
    proc = subprocess.run(
        argv,
        check=False,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
    )
    return proc.stdout + proc.stderr


def parse_mdw_groups(text: str, addr: int) -> list[list[int]]:
    """按“行首就是该地址”严格解析；OpenOCD 重试时同一条 mdw 可能打印多遍，
    宽松正则会把多遍的词拼成一组。"""
    pat = re.compile(rf"^0x{addr:08x}:((?:[^\S\n]+[0-9a-fA-F]+)+)", re.I | re.M)
    return [[int(w, 16) for w in m.group(1).split()] for m in pat.finditer(text)]


def parse_mdw_words(text: str, addr: int) -> list[int]:
    groups = parse_mdw_groups(text, addr)
    return groups[-1] if groups else []


def parse_mdw_u32(text: str, addr: int, index: int = 0) -> int | None:
    words = parse_mdw_words(text, addr)
    if index >= len(words):
        return None
    return words[index]


def parse_reg(text: str, name: str) -> int | None:
    m = re.search(rf"{name}\s*\(/32\):\s*0x([0-9a-fA-F]+)", text, re.I)
    return int(m.group(1), 16) if m else None


def decode_hse_rcc(cr: int) -> dict[str, bool]:
    return {
        "HSION": bool(cr & (1 << 0)),
        "HSIRDY": bool(cr & (1 << 1)),
        "HSEON": bool(cr & (1 << 16)),
        "HSERDY": bool(cr & (1 << 17)),
        "PLLON": bool(cr & (1 << 24)),
        "PLLRDY": bool(cr & (1 << 25)),
    }


def gpio_odr_led_hint(odr: int) -> str:
    """低电平点亮：PH10 红、PH11 绿、PH12 蓝。"""
    red = ((odr >> 10) & 1) == 0
    green = ((odr >> 11) & 1) == 0
    blue = ((odr >> 12) & 1) == 0
    on = []
    if red:
        on.append("红")
    if green:
        on.append("绿")
    if blue:
        on.append("蓝")
    return ("亮：" + "".join(on)) if on else "全灭"


def build_report(
    problem: str,
    elf: Path,
    *,
    do_halt: bool,
    sample_gpio_ms: int,
) -> str:
    bindir = resolve_toolchain_bin()
    nm_exe = tool_path(bindir, "arm-none-eabi-nm")
    a2l_exe = tool_path(bindir, "arm-none-eabi-addr2line")
    if nm_exe is None:
        raise SystemExit("未找到 arm-none-eabi-nm，请先 python scripts/build/build.py install-toolchain")

    sym_boot = nm_symbol(elf, "g_boot_stage", nm_exe)
    sym_panic = nm_symbol(elf, "g_panic_record", nm_exe)
    sym_bsl = nm_symbol(elf, "g_bsl_last_error", nm_exe)
    sym_tick = nm_symbol(elf, "g_tick_ms", nm_exe)

    cmds: list[str] = ["init"]
    if do_halt:
        cmds.append("halt")
    cmds.append("reg pc")
    cmds.append("reg lr")
    cmds.extend(["mdw 0x40023800 3", "mdw 0x40007000 2", "mdw 0xE000E010 3"])
    if sym_boot is not None:
        cmds.append(f"mdw 0x{sym_boot:08x} 1")
    if sym_bsl is not None:
        # bsl_err_t 在 -fshort-enums 下只占 1 字节；mdw 会读到相邻符号，必须按字节读。
        cmds.append(f"mdb 0x{sym_bsl:08x} 1")
    if sym_panic is not None:
        cmds.append(f"mdw 0x{sym_panic:08x} 4")
    if sym_tick is not None:
        cmds.append(f"mdw 0x{sym_tick:08x} 1")
    cmds.append(f"mdw 0x{GPIOH_ODR:08x} 1")
    cmds.append(f"mdw 0x{TIM5_CR1:08x} 1")
    cmds.append(f"mdw 0x{TIM5_ARR:08x} 5")
    cmds.append(f"mdw 0x{GPIOH_MODER:08x} 1")
    cmds.append(f"mdw 0x{GPIOH_AFRH:08x} 1")
    if sample_gpio_ms > 0 and do_halt:
        for _ in range(2):
            cmds.append("resume")
            cmds.append(f"sleep {sample_gpio_ms}")
            cmds.append("halt")
            cmds.append(f"mdw 0x{GPIOH_ODR:08x} 1")

    gpio_samples: list[tuple[int, str]] = []
    raw = run_openocd(cmds)
    for group in parse_mdw_groups(raw, GPIOH_ODR):
        if group:
            gpio_samples.append((group[0], gpio_odr_led_hint(group[0])))

    pc = parse_reg(raw, "pc")
    lr = parse_reg(raw, "lr")
    rcc_cr = parse_mdw_u32(raw, 0x40023800)
    rcc_pllcfgr = parse_mdw_u32(raw, 0x40023800, 1)
    rcc_cfgr = parse_mdw_u32(raw, 0x40023800, 2)
    pwr_cr = parse_mdw_u32(raw, 0x40007000)
    pwr_csr = parse_mdw_u32(raw, 0x40007000, 1)
    systick_ctrl = parse_mdw_u32(raw, 0xE000E010, 0)
    systick_load = parse_mdw_u32(raw, 0xE000E010, 1)
    tim5_cr1 = parse_mdw_u32(raw, TIM5_CR1, 0)
    tim5_vals = parse_mdw_words(raw, TIM5_ARR)
    gpioh_moder = parse_mdw_u32(raw, GPIOH_MODER, 0)
    gpioh_afrh = parse_mdw_u32(raw, GPIOH_AFRH, 0)

    boot_stage = parse_mdw_u32(raw, sym_boot) if sym_boot is not None else None
    bsl_err = parse_mdw_u32(raw, sym_bsl) if sym_bsl is not None else None
    if bsl_err is not None and bsl_err >= 128:
        bsl_err -= 256          # mdb 读到的是 0xFF 形式的负一字节枚举
    panic_magic = None
    panic_code = None
    if sym_panic is not None:
        prec = parse_mdw_words(raw, sym_panic)
        if prec:
            panic_magic = prec[0]
            if len(prec) > 1:
                panic_code = prec[1]
    tick_ms = parse_mdw_u32(raw, sym_tick) if sym_tick is not None else None

    pc_info = addr2line(elf, pc, a2l_exe) if pc is not None and a2l_exe else "—"
    lr_info = addr2line(elf, lr, a2l_exe) if lr is not None and a2l_exe else "—"

    lines: list[str] = []
    now = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    lines.append(f"# 现场快照：{problem}")
    lines.append("")
    lines.append(f"- 采集时间：{now}")
    lines.append(f"- 问题标签：`{slug_problem(problem)}`")
    lines.append(f"- 产物 ELF：`{elf.relative_to(ROOT)}`")
    lines.append("")
    lines.append("## 执行上下文")
    lines.append("")
    lines.append(f"| 项 | 值 |")
    lines.append(f"|----|-----|")
    lines.append(f"| PC | `0x{pc:08x}` — {pc_info}" if pc is not None else "| PC | （未读到） |")
    lines.append(f"| LR | `0x{lr:08x}` — {lr_info}" if lr is not None else "| LR | （未读到） |")
    lines.append(f"| `g_tick_ms` | {tick_ms if tick_ms is not None else '—'} |")
    lines.append("")
    lines.append("## 启动 / Panic")
    lines.append("")
    if boot_stage is not None:
        hint = BOOT_STAGE_MEANING.get(boot_stage, "未知")
        lines.append(f"- `g_boot_stage` = **{boot_stage}** — {hint}")
    else:
        lines.append("- `g_boot_stage` — 符号未解析")
    if bsl_err is not None:
        name = BSL_ERR_MEANING.get(bsl_err, "未知")
        lines.append(f"- `g_bsl_last_error` = **{bsl_err}** — {name}")
    if panic_magic is not None:
        if panic_magic == PANIC_MAGIC:
            lines.append(
                f"- `g_panic_record` 有效，**code = {panic_code}**（`.noinit` 多为上一轮遗留；本次是否失败以 `g_boot_stage` 为准）"
            )
        else:
            lines.append(
                f"- `g_panic_record.magic` = `0x{panic_magic:08x}`（非 PANC，多数表示本次尚未 panic）"
            )
    lines.append("")
    lines.append("## 时钟 / 电源")
    lines.append("")
    if rcc_cr is not None:
        flags = decode_hse_rcc(rcc_cr)
        lines.append(f"- `RCC->CR` = `0x{rcc_cr:08x}`")
        for k, v in flags.items():
            lines.append(f"  - {k}: **{'是' if v else '否'}**")
    if rcc_pllcfgr is not None:
        pll_m = rcc_pllcfgr & 0x3F
        pll_n = (rcc_pllcfgr >> 6) & 0x1FF
        pll_p = (((rcc_pllcfgr >> 16) & 0x3) + 1) * 2
        pll_q = (rcc_pllcfgr >> 24) & 0xF
        pll_src = "HSE" if (rcc_pllcfgr >> 22) & 1 else "HSI"
        lines.append(f"- `RCC->PLLCFGR` = `0x{rcc_pllcfgr:08x}`")
        lines.append(
            f"  - 源 {pll_src}、PLLM={pll_m}、PLLN={pll_n}、PLLP={pll_p}、PLLQ={pll_q}"
        )
        if pll_m:
            pll_in_mhz = 25 / pll_m if pll_src == "HSE" else 16 / pll_m
            vco_mhz = pll_in_mhz * pll_n
            lines.append(
                f"  - VCO 输入 = {pll_in_mhz:.4g} MHz；VCO = {vco_mhz:.4g} MHz；"
                f"SYSCLK = VCO/PLLP = {vco_mhz / pll_p:.4g} MHz"
                + (f"；PLLQ 输出 = VCO/PLLQ = {vco_mhz / pll_q:.4g} MHz" if pll_q else "")
            )
    if rcc_cfgr is not None:
        sws = (rcc_cfgr >> 2) & 3
        sws_name = {0: "HSI", 1: "HSE", 2: "PLL", 3: "PLL"}.get(sws, "?")
        lines.append(f"- `RCC->CFGR` SWS = {sws}（{sws_name}）")
    if pwr_cr is not None:
        lines.append(f"- `PWR->CR` = `0x{pwr_cr:08x}`")
    if pwr_csr is not None:
        vos = bool(pwr_csr & (1 << 14))
        lines.append(f"- `PWR->CSR` = `0x{pwr_csr:08x}`，VOSRDY = **{'是' if vos else '否'}**")
    if systick_ctrl is not None:
        load_s = f"`0x{systick_load:08x}`" if systick_load is not None else "—"
        lines.append(f"- SysTick CTRL/LOAD = `0x{systick_ctrl:08x}` / {load_s}")
    lines.append("")
    lines.append("## LED PWM（TIM5）")
    lines.append("")
    if tim5_vals and len(tim5_vals) >= 5:
        arr = tim5_vals[0]
        ccr = tim5_vals[2:5]
        span = arr + 1
        freq = 84_000_000 / span if span else 0
        lines.append(f"- `TIM5->ARR` = `{arr}`，CCR1/2/3 = `{ccr[0]}` / `{ccr[1]}` / `{ccr[2]}`")
        lines.append(f"- PWM 频率 ≈ **{freq:.0f} Hz**（若 `APB1=42 MHz`，定时器时钟 84 MHz）")
        if tim5_cr1 is not None:
            lines.append(f"- `TIM5->CR1` = `0x{tim5_cr1:08x}`，CEN = **{tim5_cr1 & 1}**")
        # 低电平点亮：CCR=ARR+1 为全灭，CCR=0 为全亮；其余按低电平占空比换算。
        duty = [round((span - c) * 100 / span, 1) if span else 0 for c in ccr]
        lines.append(f"- 按低电平点亮的亮度：R={duty[0]}%、G={duty[1]}%、B={duty[2]}%")
        if gpioh_moder is not None:
            mode = (gpioh_moder >> 20) & 0x3F
            lines.append(f"- `GPIOH->MODER` PH10..12 = `0x{mode:02x}`"
                         f"（`0x2a` = 三脚均为 AF）")
        if gpioh_afrh is not None:
            af = (gpioh_afrh >> 8) & 0xFFF
            lines.append(f"- `GPIOH->AFRH` PH10..12 = `0x{af:03x}`"
                         f"（`0x222` = AF2 / TIM5）")
    else:
        lines.append("- TIM5 寄存器没读全；若 LED 仍是 GPIO 模式，这里会是全 0。")
    lines.append("")
    lines.append("## 用户灯 GPIOH（仅 GPIO 模式有效）")
    lines.append("")
    lines.append("PH10 红、PH11 绿、PH12 蓝，**低电平点亮**。PWM/AF 模式下 `ODR` 不再代表灯色，"
                 "以上面的 CCR 为准。")
    lines.append("")
    af_mode = gpioh_moder is not None and ((gpioh_moder >> 20) & 0x3F) == 0x2A
    if af_mode:
        lines.append("PH10..12 当前为 AF2 模式，下面的 `ODR` 采样不参与灯色判断，已跳过解读。")
    elif gpio_samples:
        lines.append("| 采样序 | `GPIOH->ODR` | 解读 |")
        lines.append("|--------|-------------|------|")
        for i, (val, hint) in enumerate(gpio_samples, start=1):
            lines.append(f"| {i} | `0x{val:08x}` | {hint} |")
        if len(gpio_samples) >= 2:
            vals = {s[0] for s in gpio_samples}
            if len(vals) > 1:
                lines.append("")
                lines.append("**GPIO 在采样间隔内变化** → 动画正在运行（红/绿/蓝呼吸或彩灯渐变），属正常现象。")
            else:
                lines.append("")
                lines.append("**GPIO 不变** → 可能停在 panic、LED 未初始化，或采样点恰好落在同一动画相位。")
    lines.append("")
    lines.append("## 原始 OpenOCD 输出（摘录）")
    lines.append("")
    lines.append("```text")
    for line in raw.splitlines():
        if re.search(r"^(0x[0-9a-fA-F]+:|pc |lr )", line, re.I) or "Error:" in line:
            lines.append(line[:200])
    lines.append("```")
    lines.append("")
    lines.append("## 下一步")
    lines.append("")
    lines.append("- `g_boot_stage==1` → 查 HAL_Init：NVIC 分组、HAL 时基、HSE 25 MHz/PLL")
    lines.append("- `g_boot_stage==3` → 先看 `g_bsl_last_error`：FDT magic / totalsize / 结构块 / 字符串块 / 布局")
    lines.append("- `g_boot_stage==4` → 先看 `g_bsl_last_error`：LED 节点/子节点名/GPIO/PWM（-11/-12/-14），或 task 创建失败（查任务链表与 OSL_THREAD_MAX）；task 创建失败已改走 `fml_panic(4U)`，三灯全亮后会每秒短鸣 100 ms")
    lines.append("- `g_boot_stage==5` → 启动卡在 banner/app 任务窗口，查串口初始化与 PH10/11/12、TIM5")
    lines.append("- `g_boot_stage==0` → LED 应进入红/绿/蓝呼吸 + 彩灯渐变循环；若不是动画，查 TIM5 CEN/ARR/CCR 与 PH10/11/12 的 AF2")
    lines.append("- 详见 `docs/design/搭建环境.md`")
    lines.append("")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description="采集板上现场 → docs/archive/debug/<问题>_YYYY_MM_DD-HH_MM_SS/snapshot.md")
    parser.add_argument("problem", help="问题短名，如 clock-hse-fail、red-led-constant")
    parser.add_argument("--elf", type=Path, default=None)
    parser.add_argument(
        "--sample-gpio",
        type=int,
        default=1000,
        metavar="MS",
        help="GPIOH->ODR 额外采样间隔 ms（0 关闭；PWM/AF 模式下仅作诊断）",
    )
    parser.add_argument("--no-halt", action="store_true", help="不 halt，直接读（一般不建议）")
    parser.add_argument(
        "--probe",
        choices=("stlink", "dap"),
        default="stlink",
        help="调试探针（默认 stlink；FireDAP 用 dap）",
    )
    args = parser.parse_args(argv)

    if flash_mod.resolve_openocd() is None:
        raise SystemExit("未找到 OpenOCD：python scripts/flash/flash.py install-openocd")
    set_probe(args.probe)

    elf = args.elf or flash_mod.default_firmware_elf()
    if not elf.is_file():
        raise SystemExit(f"ELF 不存在: {elf}，请先 python scripts/build/build.py build")

    slug = slug_problem(args.problem)
    case_dir = CASE_ROOT / f"{slug}_{timestamp_tag()}"
    case_dir.mkdir(parents=True, exist_ok=True)
    out = case_dir / "snapshot.md"
    body = build_report(
        args.problem,
        elf,
        do_halt=not args.no_halt,
        sample_gpio_ms=max(0, args.sample_gpio),
    )
    out.write_text(body, encoding="utf-8", newline="\n")
    print(out)


if __name__ == "__main__":
    main()