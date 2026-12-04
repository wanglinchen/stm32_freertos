# tool/test/ —— host 侧测试依赖

这里只放**依赖**，不放测试代码：可自动判定的用例在 `scripts/test/`（`test.py` 是独立 CLI，
`test_case.md` 是验收清单）。本目录的 `pyenv/` 是一个独立 venv，避免 pytest 与系统 Python、
以及 `scripts/build` 用的 `D:\ExPrograms\DevelopTool\Python314` 互相污染。

| 项 | 值 |
|----|----|
| venv | `tool/test/pyenv/`（**不入库**：`pyvenv.cfg` 写死本机解释器绝对路径） |
| Python | 3.14.4（`D:\ExPrograms\DevelopTool\Python314`） |
| pytest | 9.2.0（`requirements.txt` 连同传递依赖一起锁版本） |
| puncover | 0.8.0（代码体积 / 静态变量 / 栈占用分析） |

重建（换机器、或删了 pyenv 之后）：

```powershell
python -m venv tool\test\pyenv
tool\test\pyenv\Scripts\python.exe -m pip install -r tool\test\requirements.txt
```

Linux 把 `Scripts` 换成 `bin`。

跑用例：

```powershell
# 目录或文件都行；-q 只打结果
tool\test\pyenv\Scripts\python.exe -m pytest -q scripts\test
```

当前 `scripts/test/test.py` 是自带 `--only` 的独立脚本（不是 pytest 用例），
`pytest scripts\test` 会报 `no tests ran`（exit 5）——这是预期的。
新增 host 侧单测直接写成 `test_*.py` 放进去即可，pytest 只负责收集与断言。

## puncover（体积与栈占用分析）

读 elf + `.su`（构建已带 `-fstack-usage`，`out/<档>/` 下现有 51 个），起一个本地
Flask 页面按文件/函数看代码体积、静态变量和最大栈占用。

```powershell
tool\test\pyenv\Scripts\puncover.exe `
    --elf out\userdebug\objects\target\stm32f429_20261204_V44.elf `
    --src_root . --build_dir out\userdebug `
    --gcc-tools-base tool\build\win_x86_64\bin\arm-none-eabi- `
    --no-open-browser --port 5000
# 浏览器打开 http://127.0.0.1:5000/
```

**`--gcc-tools-base` 要带 `arm-none-eabi-` 前缀**：puncover 是直接拼 `base + objdump/nm/c++filt`，
传目录会去找 `objdump.exe` 然后报 `Could not find …\objdump.exe`。Linux 用
`tool/build/linux_x86_64/bin/arm-none-eabi-`。

| 参数 | 说明 |
|------|------|
| `--non-interactive` | 只分析不起服务 |
| `--generate-report --report-filename <名>` | 输出 JSON 报告（0.8.0 只支持 json，HTML 靠本地服务看） |
| `--report-max-static-stack-usage` | 栈报告里只列超过阈值的函数 |

实测：V44 userdebug 分析通过，服务 `GET /` 返回 200。日志里 `Couldn't find symbol for tasks.c:…`
是正常的——`-Os` 把 `static inline`/未实例化的函数合掉了，`nm` 里没有对应符号，不影响统计。
