# `scripts/common` 模块说明

`scripts/common/` 存放构建、刷机、调试三个入口共用的基础设施代码。目标只有一个：**把“工具链在哪、环境变量怎么注入、固件版本号怎么维护”从具体业务脚本里拆出来，供多个入口复用。**

## 1. 目录内容

```text
scripts/common/
├─ __init__.py          # 包标记 + 包级说明
└─ toolchain_env.py     # 工具链定位 / 环境注入 / 下载解压
```

> 2026-12-03：原 `build_version.py`（版本号分配）已合并进 `scripts/build/build.py`，
> 原 `fw_image.py`（镜像内版本记录解析）按需分拆进 `scripts/build/build.py` 与
> `scripts/flash/flash.py`。二者都只有一个调用入口，留在 `common/` 只会多一层间接。

`__init__.py` 目前只有一行文档字符串：

```python
"""跨入口共享的纯标准库模块。"""
```

它让 `scripts/common/` 成为常规 Python 包，调用方可以写：

```python
from common.toolchain_env import apply, resolve_gcc
```

## 2. 设计边界

`toolchain_env.py` 有两条明确约束：

1. **只依赖标准库**：`os`、`platform`、`shutil`、`sys`、`urllib`、`zipfile`、`pathlib`，不引第三方包。
2. **不反向依赖构建链**：不导入 `build.py`、`generate.py`。这样 `flash.py`、`capture.py` 不需要先加载整个构建系统，也能定位 OpenOCD/GDB。

模块本身不实现 CLI，也不决定构建流程；它只提供“定位、注入、下载、解压”这类原子能力。

`toolchain_env.py` 只依赖标准库，也不导入 `build.py` / `generate.py`：`flash.py`、`capture.py` 不必先加载整个构建系统，也能定位 OpenOCD/GDB。

## 3. 主要接口

### 平台与工具链定位

| 函数 | 作用 |
|---|---|
| `host_os()` | 返回 `win32` 或 `linux` |
| `host_toolchain_dirname()` | 返回 `win_x86_64` 或 `linux_x86_64` |
| `host_arch()` | 返回 `x86_64` 或 `aarch64`；不支持的架构直接退出 |
| `find_toolchain_root()` | 在 `tool/build/` 下找可用的 `arm-none-eabi-gcc` |
| `find_toolchain_bin()` | 返回工具链 `bin/` |
| `resolve_gcc()` | 返回 `arm-none-eabi-gcc[.exe]` |
| `resolve_make()` | Windows 取工具链 `bin/make.exe`，Linux 取 PATH 里的 `make` |
| `resolve_gdb()` | 返回 `arm-none-eabi-gdb[.exe]` |

工具链查找顺序：

```text
tool/build/win_x86_64/bin/arm-none-eabi-gcc.exe
tool/build/linux_x86_64/bin/arm-none-eabi-gcc
tool/build/arm-gnu-toolchain-*/bin/...
```

Windows 优先固定目录，其次找 `arm-gnu-toolchain-*mingw*`；Linux 找对应平台的解压目录。

### 固件版本号（已内联进 `scripts/build/build.py`）

`YYYYMMDD_VNN` 的分配与落盘现在在 `build.py` 的 `BuildVersion` 小节：

| 接口 | 作用 |
|---|---|
| `BuildVersion(date, id)` | 版本值对象，`.text` 输出 `YYYYMMDD_VNN` |
| `latest_version()` | 读 `project/.build-version.json` 返回最近一次成功编译的版本，没有记录返回 `None` |
| `allocate_next_version()` | 分配下一次版本：无记录为 `0`，否则 `last_id + 1`；不落盘 |
| `commit_version(version)` | 编译成功后写回 `date` / `last_id` |

`NN` 是**跨日连续**的本机序号（至少两位，首编 `V00`），不是每天归零；默认双档共用一个号。状态文件在 `project/.build-version.json`，不入库、不受 `out` 清理影响，删掉后从 `0` 重新开始。

版本号以 `-DFML_FW_PROJECT/-DFML_FW_DATE/-DFML_FW_ID/-DFML_FW_VERSION` 直接注入编译命令行（不生成头文件），
由 `fml/core/src/fml_version.c` 编进镜像；同文件还在 `.fw_version` 段留一条
`FMLVER:<项目名>|<版本号>|<日期>` 记录。

### 镜像版本记录（契约，解析已分拆）

`FMLVER:` 记录的格式是**跨模块契约**，两个入口各有一份只读解析（`build.py` 编完校验、`flash.py` 回读命名），
扫到 `FMLVER:` 前缀后要求 3 个字段、版本号 `YYYYMMDD_VNN`、日期 8 位，不合法就跳过，整幅没有记录返回 `None`：

| 位置 | 接口 | 用途 |
|---|---|---|
| `scripts/build/build.py` | `read_version_record(path)` / `find_version(data)` | 编译后校验镜像版本与本次分配一致 |
| `scripts/flash/flash.py` | `read_version_record(path)` / `find_version(data)` | 回读文件按版本命名 |

记录格式固定（`fml/core/src/fml_version.c` 定义、`hal/chip/linker/*.ld` 的 `.fw_version` 段 KEEP），
改字段顺序要同步改两处解析。回读文件命名只认这条记录，不读 `project/.build-version.json`。

### 环境注入

```python
from common.toolchain_env import apply

env = apply()   # 基于 os.environ 返回新字典
```

`apply()` 会：

- 写入 `STM32_TOOLCHAIN_ROOT`；
- 写入 `STM32_TOOLCHAIN_PREFIX`（`bin/arm-none-eabi-`）；
- 把工具链 `bin/` 前置到 `PATH`；
- Windows 额外设置：
  - `SHELL` 指向 `bin/sh.exe`（存在时）；
  - `MSYS2_ARG_CONV_EXCL=*`、`MSYS2_ENV_CONV_EXCL=*`；
  - `TMP` / `TEMP` 指向 `out/tmp`。

`flash.py` 在此基础上再包一层 `apply_flash()`，追加 `STM32_OPENOCD_ROOT` 和 OpenOCD `bin/`。

### 路径与临时目录

| 函数 | 作用 |
|---|---|
| `path_for_env(path)` | 转成绝对 POSIX 风格路径，供 make/OpenOCD 使用 |
| `msys_tmp_dir()` | 返回 `out/tmp` |
| `ensure_msys_tmp()` | Windows 下创建 `out/tmp` |
| `remove_msys_tmp()` | 删除 `out/tmp` |
| `remove_stray_tool_tmp_dirs()` | 清掉 MSYS 误留在 `tool/**/tmp` 的空目录 |

### 下载与解压

| 函数 | 作用 |
|---|---|
| `download(url, dest)` | 流式下载到 `.part`，完成后原子替换目标文件 |
| `download_with_retries(urls, dest)` | 多 URL、每个重试 3 次 |
| `extract_zip(archive, dest_dir)` | 解压 zip |

下载函数只负责传输，不决定缓存位置。调用方通常把目标放到 `tool/.cache/`，例如 OpenOCD 安装流程。

## 4. 调用方怎么用

构建、刷机、调试脚本都会先把 `scripts/` 加入 `sys.path`，再导入：

```python
_SCRIPTS = Path(__file__).resolve().parent.parent
if str(_SCRIPTS) not in sys.path:
    sys.path.insert(0, str(_SCRIPTS))

from common.toolchain_env import apply, resolve_make
```

当前使用方：

| 入口 | 使用内容 |
|---|---|
| `scripts/build/build.py` | 工具链定位、环境注入、下载解压、MSYS 临时目录清理（版本分配与镜像版本校验已内联在本文件） |
| `scripts/flash/flash.py` | 工具链/GDB 定位、OpenOCD 环境追加、下载解压；readback 从镜像 `.fw_version` 读版本（解析在本文件内），不读 `project/.build-version.json` |
| `scripts/common/capture.py` | 定位 OpenOCD/GDB 与工具链环境 |

## 5. 环境变量

| 变量 | 写入方 | 含义 |
|---|---|---|
| `STM32_TOOLCHAIN_ROOT` | `apply()` | 工具链根目录 |
| `STM32_TOOLCHAIN_PREFIX` | `apply()` | `bin/arm-none-eabi-` 前缀 |
| `PATH` | `apply()` | 前置工具链 `bin` |
| `SHELL` | Windows `apply()` | 指向工具链内 `sh.exe` |
| `TMP` / `TEMP` | Windows `apply()` | 指向 `out/tmp` |
| `STM32_OPENOCD_ROOT` | `flash.apply_flash()` | OpenOCD 安装根 |

`install-toolchain` 还支持 `TOOLCHAIN_VERSION` 环境变量覆盖默认版本。

## 6. 不负责什么

- 不解析命令行参数；
- 不决定编译档位、不调用 make；
- 不实现刷机流程；
- 不实现 OpenOCD 的下载 URL/解压布局，这些在 `flash.py`；
- 不管理 `.config`、DTS、Kconfig；
- 不再承载固件版本号与镜像版本记录解析（已内联进两个入口）。

一句话：**`scripts/common` 是“找工具、配环境、下文件”的共享底座，业务入口各自保留自己的流程。**