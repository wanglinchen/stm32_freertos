#!/usr/bin/env python3
"""check 的破坏性自检（负测）：证明那几条判据不是"永远返回通过"。

门禁已于 2026-11-22 删除，`build.py check` 是只读盘查。只读盘查最大的
风险不是漏报，而是判据写歪了、却每次都打 `== 通过 ==`；这种状态下
"我改对了"和"检查坏了"在输出上长得一模一样。本脚本对七条判据逐个注入
坏样本，要求 check 变红、且报出的原因正是注入的那条，然后按内存备份还原。

用法：
    python scripts/test/negative_check.py
前置：userdebug 已编过（API 面对拍要同时读头文件与 ELF 符号）。

注意：本脚本会短暂改写工作区文件，中途异常也走 finally 还原；跑完后
`git status` 应当干净。它是手工判据，不挂在常驻流程里。
"""

from __future__ import annotations

import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD_PY = ROOT / "scripts" / "build" / "build.py"
TOOLCHAIN_BIN = ROOT / "tool" / "build" / "win_x86_64" / "bin"

# 每条：改哪个文件、把哪段换成哪段、期望 check 报出的原因片段。
# 片段取自各判据的失败文案，改文案时这里要跟着改 —— 这是有意的耦合：
# 文案变了而负测没跟着变，说明没人跑过它。
CASES = [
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


def check_env() -> dict[str, str]:
    env = dict(os.environ)
    env["PATH"] = str(TOOLCHAIN_BIN) + os.pathsep + env.get("PATH", "")
    env["PYTHONIOENCODING"] = "utf-8"
    return env


def run_check() -> tuple[int, str]:
    proc = subprocess.run(
        [sys.executable, str(BUILD_PY), "check"],
        cwd=str(ROOT),
        env=check_env(),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    return proc.returncode, (proc.stdout or "") + (proc.stderr or "")


def preflight() -> None:
    elf = ROOT / "out" / "userdebug" / "objects" / "target"
    if not any(elf.glob("*.elf")):
        sys.exit("前置不满足：out/userdebug 下没有 ELF，先编 userdebug")


def main() -> int:
    preflight()

    code, text = run_check()
    if code != 0:
        sys.exit("前置不满足：干净的树上 check 就不通过，先修再跑负测\n" + text[-800:])
    print("基线：干净树 check 通过")

    failures = 0
    for index, case in enumerate(CASES, 1):
        path = ROOT / case["path"]
        if not path.exists():
            print(f"负测 {index}/{len(CASES)} {case['name']:<28} SKIP（{case['path']} 不存在）")
            failures += 1
            continue
        backup = path.read_text(encoding="utf-8")
        started = time.time()
        try:
            if case["old"] not in backup:
                print(f"负测 {index}/{len(CASES)} {case['name']:<28} SKIP（找不到注入点）")
                failures += 1
                continue
            path.write_text(
                backup.replace(case["old"], case["new"], 1), encoding="utf-8", newline="\n"
            )
            code, text = run_check()
            hit = case["expect"] in text
            ok = code != 0 and hit
            if not ok:
                failures += 1
            verdict = "PASS" if ok else "FAIL"
            print(f"负测 {index}/{len(CASES)} {case['name']:<28} {verdict}"
                  f"（{time.time() - started:.1f} s）")
            if not ok:
                print("  期望：不通过且含 “%s”；实际 rc=%d" % (case["expect"], code))
                tail = [line for line in text.splitlines() if line.strip().startswith("!")]
                for line in tail[-3:]:
                    print("  " + line.strip())
        finally:
            path.write_text(backup, encoding="utf-8", newline="\n")

    code, _ = run_check()
    restored = code == 0
    print(f"还原后复跑：{'通过' if restored else '不通过'}")
    if not restored:
        failures += 1

    if failures:
        print(f"== 负测未通过（{failures} 项）==")
        return 1
    print(f"== 负测 {len(CASES)}/{len(CASES)} 通过 ==")
    return 0


if __name__ == "__main__":
    sys.exit(main())
