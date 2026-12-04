# tool/debug/ —— 交互式调试辅助

## gdb-dashboard.py

`arm-none-eabi-gdb` 的界面插件（寄存器 / 栈 / 源码 / 断点多栏，TUI 的高级版）。
本工程只存**单个文件**，不做 pip 安装：GDB 用 `-x` 直接 source 它，换机器拷目录即生效。

| 项 | 值 |
|----|----|
| 上游 | <https://github.com/cyrus-and/gdb-dashboard> |
| 固定提交 | `7b9b1260a8b3e9dd57b6cbf302bdfba71cec4014`（2026-07-17） |
| 上游文件名 | `.gdbinit`（GDB 命令文件，内部是若干 `python … end` 块，故存成 `.py` 便于识别） |
| sha256 | `53CDF0E2D9BA14946D2DB7816FE187FC93FD0D8FAE856C8F510BF5F5C6395E92` |
| 许可 | MIT（文件头保留版权段，勿删） |

### 用法

Windows（先起 OpenOCD，`flash.py` / `capture.py` 会自己起，手工调试时另开一个终端）：

```powershell
tool\build\win_x86_64\bin\arm-none-eabi-gdb.exe `
    -x tool\debug\gdb-dashboard.py `
    out\userdebug\objects\target\stm32f429_20261204_V44.elf `
    -ex "target remote :3333"
```

Linux 同理，把 gdb 换成 `arm-none-eabi-gdb`（或发行版 `gdb-multiarch`）。

进 GDB 后常用命令：

| 命令 | 作用 |
|------|------|
| `dashboard -layout registers stack source` | 只留指定几栏（栏名：`assembly` / `breakpoints` / `expressions` / `history` / `memory` / `output` / `registers` / `source` / `stack` / `threads` / `variables` / `warnings`） |
| `dashboard -enabled off` / `on` | 临时关掉整块面板，回到原生 GDB 输出 |
| `dashboard` | 立即重绘一次 |

### 前提：GDB 必须带 Python

本插件是纯 Python 实现，GDB 不带 Python 会直接报
`Scripting in the "Python" language is not supported in this copy of GDB`。

**本工程 13.3 工具链的 gdb 两个平台都是 `--without-python --disable-tui`**（`--configuration`
里能看到，实测加载即报上述错误），所以：

| 平台 | 可用的 gdb |
|------|-----------|
| Windows | 工具链自带的不行。需另装带 Python 的 ARM gdb，或在 WSL 里调试 |
| Linux | 优先用发行版 `gdb-multiarch`（Ubuntu：`sudo apt install gdb-multiarch`，自带 python3）；`tool/build/linux_x86_64/bin/arm-none-eabi-gdb-py` 是 Python 版，但依赖 `libncursesw.so.5` / `libtinfo.so.5` 且内嵌 `PYTHONHOME` 指向构建机，需自行补库后设置 `PYTHONHOME` |

`gdb-dashboard` 只依赖 GDB 的 Python API，与具体探针无关：OpenOCD、pyOCD、probe-rs 的
gdbserver 都能接。

### 升级

上游是单文件、无依赖，升级只需替换文件并更新本表的提交号与 sha256：

```powershell
curl.exe -L -o tool\debug\gdb-dashboard.py `
  https://raw.githubusercontent.com/cyrus-and/gdb-dashboard/<commit>/.gdbinit
(Get-FileHash tool\debug\gdb-dashboard.py -Algorithm SHA256).Hash
```
