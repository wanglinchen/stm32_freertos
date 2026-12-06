# stm32f429

STM32F429IGT6 + FreeRTOS 的解耦分层固件工程：`apl` / `fml` / `bsl` / `hal` 四层栈，
外加**无层级**的 `osl` OS 支撑库（`apl` / `fml` / `bsl` / `hal` 都可以调，它不是某一层的下层），
构建描述、DTS/DTB 与两档固件都由 `scripts/build/build.py` 驱动。

## 构建

```powershell
python scripts\build\build.py update
python scripts\build\build.py build
python scripts\build\build.py check
```

工程契约与上板验收见 [`docs/design/`](docs/design/) 与 [`.skills/工程规格.md`](.skills/工程规格.md)。

## 许可证

Copyright (C) 2026 stm32f429 contributors

本工程按 **GNU General Public License v3.0 或更新版本**（GPL-3.0-or-later）发布。
你可以按照自由软件基金会发布的 GNU 通用公共许可证条款重新分发和/或修改本工程，
无论是第 3 版，还是（由你选择）任何更新版本。

本工程按“现状”提供，不附带任何担保；包括但不限于适销性或特定用途适用性的默示担保。
详见 [`LICENSE`](LICENSE)，或 <https://www.gnu.org/licenses/gpl-3.0.html>。
