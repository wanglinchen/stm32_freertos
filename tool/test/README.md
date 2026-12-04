# tool/test/ —— host 侧测试依赖

这里只放**依赖**，不放测试代码：可自动判定的用例在 `scripts/test/`（`test.py` 是独立 CLI，
`test_case.md` 是验收清单）。本目录的 `pyenv/` 是一个独立 venv，避免 pytest 与系统 Python、
以及 `scripts/build` 用的 `D:\ExPrograms\DevelopTool\Python314` 互相污染。

| 项 | 值 |
|----|----|
| venv | `tool/test/pyenv/`（**不入库**：`pyvenv.cfg` 写死本机解释器绝对路径） |
| Python | 3.14.4（`D:\ExPrograms\DevelopTool\Python314`） |
| pytest | 9.2.0（`requirements.txt` 连同传递依赖一起锁版本） |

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
