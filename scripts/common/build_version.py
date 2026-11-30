"""固件版本号：`YYYYMMDD_VNN`。

`NN` 是跨日连续的本机编译序号，至少两位：首编为 `V00`，此后每次 `build` 调用
（无论编一档还是两档）成功一次加 1。计数器存在 `project/.build-version.json`，
不进 `out/`，所以 `build` 清理产物或 `clean` 都不会把它清掉；它也不入库，
换机器/删文件后从 0 重新开始。
"""
from __future__ import annotations

import json
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
STATE_PATH = ROOT / "project" / ".build-version.json"


@dataclass(frozen=True)
class BuildVersion:
    date: str
    id: int

    @property
    def text(self) -> str:
        return f"{self.date}_V{self.id:02d}"


def _read_state() -> dict:
    try:
        return json.loads(STATE_PATH.read_text(encoding="utf-8"))
    except (OSError, ValueError, TypeError):
        return {}


def latest_version() -> BuildVersion | None:
    """最近一次成功编译的版本；没有记录时返回 None。"""
    state = _read_state()
    date = state.get("date")
    last_id = state.get("last_id")
    if not isinstance(date, str) or not isinstance(last_id, int) or last_id < 0:
        return None
    return BuildVersion(date, last_id)


def allocate_next_version(now: datetime | None = None) -> BuildVersion:
    """分配下一次编译的版本号，但不落盘；编译成功后再 `commit_version()`。"""
    now = now or datetime.now()
    last = latest_version()
    return BuildVersion(now.strftime("%Y%m%d"), 0 if last is None else last.id + 1)


def commit_version(version: BuildVersion) -> None:
    """记录已经成功产出的版本号，供下一次自增与 readback 默认命名使用。"""
    STATE_PATH.parent.mkdir(parents=True, exist_ok=True)
    STATE_PATH.write_text(
        json.dumps(
            {"date": version.date, "last_id": version.id},
            ensure_ascii=False,
            indent=2,
        )
        + "\n",
        encoding="utf-8",
        newline="\n",
    )
