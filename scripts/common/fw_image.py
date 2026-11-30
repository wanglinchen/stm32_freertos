"""从固件镜像里读回编译期写入的版本记录。

`fml/src/fml_version.c` 把一条 ASCII 记录放进 `.fw_version` 段：

```text
FMLVER:<项目名>|<YYYYMMDD_VNN>|<YYYYMMDD>\\0
```

这里只认这个前缀，扫描整幅镜像（.bin/.elf 的原始字节都含该串），
解析成功得到项目名、版本号与编译日期；旧镜像没有记录时返回 None，
由调用方决定是报错还是退化命名。

版本号本身仍由 `common/build_version.py` 在 build 时分配，
本模块只负责“从产物里把事实读出来”，不回写、不推断。
"""
from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path

MAGIC = b"FMLVER:"
MAX_RECORD_BYTES = 64
_VERSION_RE = re.compile(r"\d{8}_V\d{2,}")
_DATE_RE = re.compile(r"\d{8}")


@dataclass(frozen=True)
class ImageVersion:
    """镜像里的版本事实；`offset` 是记录在文件中的字节偏移（排查用）。"""

    project: str
    version: str
    date: str
    offset: int


def find_version(data: bytes) -> ImageVersion | None:
    """在整幅镜像字节里找第一条合法的 `FMLVER:` 记录。"""
    start = 0
    while True:
        index = data.find(MAGIC, start)
        if index < 0:
            return None
        payload = data[index + len(MAGIC): index + len(MAGIC) + MAX_RECORD_BYTES]
        for terminator in (b"\x00", b"\n"):
            cut = payload.find(terminator)
            if cut >= 0:
                payload = payload[:cut]
        try:
            text = payload.decode("ascii")
        except UnicodeDecodeError:
            start = index + 1
            continue
        fields = text.split("|")
        if len(fields) == 3:
            project, version, date = fields
            if _VERSION_RE.fullmatch(version) and _DATE_RE.fullmatch(date):
                return ImageVersion(project, version, date, index)
        start = index + 1


def read_version_record(path: str | Path) -> ImageVersion | None:
    """读取镜像文件（.bin/.elf）里的版本记录；没有则返回 None。"""
    return find_version(Path(path).read_bytes())
