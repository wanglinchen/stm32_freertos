# tool/ —— 工程内工具

所有脚本（`scripts/build`、`scripts/flash`、`scripts/debug`、`scripts/test`）都从这里按
绝对路径取工具，**不依赖系统 PATH**：同一份仓库拷到别的机器，装完对应目录就能编、能刷、能查。

| 目录 | 内容 | 入库 | 由谁装 |
|------|------|------|--------|
| `build/<平台>/` | Arm GNU 交叉工具链 13.3.1、`dtc` 1.8.1；Windows 另有 `make` 4.4.1 / `sh`（MSYS） | 是 | `python scripts/build/build.py install-toolchain` |
| `flash/<平台>/openocd/` | xPack OpenOCD 0.12.0+dev（含 `scripts/` 目标配置与 `Drivers/`） | 是 | `python scripts/flash/flash.py install-openocd` |
| `flash/win_x86_64/STM32CubeProgrammer/` | ST 官方 CLI/图形端（约 1.4 GB 解压体） | 否 | 手工解压 |
| `debug/` | `gdb-dashboard.py`（GDB 界面插件）、pyOCD venv | 混合 | 见 `debug/README.md` |
| `test/` | pytest、puncover（host 侧用例与分析） | 混合 | 见 `test/README.md` |
| `.cache/` | 安装命令下载的压缩包与解压中间目录 | 否 | 安装命令自动写 |

平台目录名固定两种：`win_x86_64`、`linux_x86_64`。脚本按当前系统挑目录，WSL 里跑就取
`linux_x86_64`（与 Windows 侧共用同一个工程目录，见 `docs/design/搭建环境.md`）。

## build/ —— 交叉工具链

| 平台 | `bin/` 主要内容 |
|------|-----------------|
| `win_x86_64` | `arm-none-eabi-gcc/ar/ld/objcopy/size/nm/gdb` 等 39 个入口、`dtc.exe`、`make.exe`、`sh.exe` |
| `linux_x86_64` | 同一套 `arm-none-eabi-*` 与 `dtc`（`make`/`sh` 用系统的） |

用法：

```powershell
python scripts\build\build.py build          # update + 两档编译，内部调本目录的工具链
python scripts\build\build.py check          # 只读盘查（层边/DTB/符号/API 面）
python scripts\build\build.py release        # 归档四件套到 release/version/
```

- 手工调 `make` 必须给 `SHELL=tool/build/win_x86_64/bin/sh.exe`，否则报 `/bin/sh: No such file`。
- `build/tmp/` 是 MSYS 的副作用空目录，`build.py clean` 会顺手删；正式临时目录是 `out/msys-tmp`。
- 升级：`build.py install-toolchain --version 13.3.rel1`（合并解压，不清空已有树）。

## flash/ —— 烧写与读回

`openocd/` 是完整安装树：`bin/openocd.exe`、`scripts/`（`interface/cmsis-dap.cfg`、
`target/stm32f4x.cfg` 等）、`Drivers/`（Windows WinUSB、Linux udev 规则）。

```powershell
python scripts\flash\flash.py flash out\userdebug\objects\target\stm32f429_20261204_V44.elf --probe dap
python scripts\flash\flash.py readback out\tmp\dump.bin 0x08000000 0x1000 --probe dap
python scripts\flash\flash.py debug-server --probe dap     # 只起 OpenOCD，供 gdb 连 :3333

# CubeProgrammer 那条路（只支持 ST-Link）
python scripts\flash\flash.py cube list
python scripts\flash\flash.py cube erase --all --yes
```

- 默认 ST-Link；野火 FireDAP 必须显式 `--probe dap`（CMSIS-DAP）。
- `readback` 走 OpenOCD，参数顺序是 `[输出文件] [起始地址] [长度]`，也可用 `--address` / `--size`；
  省略输出文件时按镜像里的 `FMLVER` 命名到 `release/readback/<日期>/`。
- 擦除在 CubeProgrammer 分支下（`cube erase --all` 或 `--sectors 0,1,2`，必须带 `--yes`），
  **不可逆**；DAP 探针不适用。
- `STM32CubeProgrammer/` 只有 Windows 解压体、且**不支持 CMSIS-DAP**，用它时探针走 ST-Link；
  Linux 侧不提供，需要时自行安装并用 `STM32_PROGRAMMER_CLI` 指路。
- 重装 OpenOCD：`flash.py install-openocd --platform win_x86_64`（可多次、可 `--all-platforms`）；
  驱动：`flash.py install-stlink-driver`（Win=WinUSB，Linux=udev）。

## debug/ —— 调试辅助

- `gdb-dashboard.py`：单文件 GDB 界面插件，`arm-none-eabi-gdb -x tool/debug/gdb-dashboard.py <elf>`。
  注意本工程 13.3 工具链的 gdb 是 `--without-python --disable-tui`，加载会报
  “Python scripting is not supported”，需另配带 Python 的 gdb（详见 `debug/README.md`）。
- `pyenv/`：pyOCD 0.46.1 的独立 venv（不入库，`debug/requirements.txt` 重建）。
  实测 `pyocd list` 认出 FireDAP-Pro，`pyocd flash`/`gdbserver --rtos FreeRTOS`/`commander`
  都能直接用；与 `flash/` 的 OpenOCD 并列，不互相依赖。

## test/ —— host 侧测试与分析

- `pyenv/`：pytest 9.2.0 + puncover 0.8.0（不入库，`test/requirements.txt` 重建）。
- pytest 跑 `scripts/test/` 下的 `test_*.py`；puncover 读 `out/<档>/` 的 elf 与 `.su`，
  起本地页面看体积和栈占用（`--gcc-tools-base` 要带 `arm-none-eabi-` 前缀）。

```powershell
tool\test\pyenv\Scripts\python.exe -m pytest -q scripts\test
tool\test\pyenv\Scripts\puncover.exe --elf out\userdebug\objects\target\stm32f429_20261204_V44.elf `
    --src_root . --build_dir out\userdebug `
    --gcc-tools-base tool\build\win_x86_64\bin\arm-none-eabi- --no-open-browser --port 5000
```

## 约定

1. **版本固定**：工具链、OpenOCD、pyOCD、pytest、puncover 都锁到具体版本；升级要同时改
   README/工程规格里的版本号，并在 `check` 后重跑一次构建。
2. **大件不入库**：`STM32CubeProgrammer/`、`.cache/`、各 `pyenv/` 都写进 `.gitignore`；
   其余工具树随仓库走，保证离线可用。
3. **不要手改工具树**：`update` 只生成 `out/` 与 Kconfig/Makefile，工具目录由安装命令维护，
   手工塞文件会在下次 `install-*` 时被合并覆盖。
4. **pip 临时目录会漏在 CWD**：Windows 上 `pip install` 偶尔留下空的 `pip-install-*` /
   `pip-build-tracker-*` / `pip-ephem-wheel-cache-*`，直接删即可（已加 `.gitignore`）。
   装依赖前把临时目录指到存在的路径可避免：`$env:TEMP = "$PWD\out\msys-tmp\pip"`。
