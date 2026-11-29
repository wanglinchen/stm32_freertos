#!/usr/bin/env bash
# 安装 J-Link 设备访问 udev 规则（VID 1366）。需 root。
#
# 优先用 OpenOCD 自带的 contrib/60-openocd.rules（已覆盖 ST-Link 0483 与 J-Link 1366，
# 装完两个探针都能用）；该文件不存在时退回本目录的 99-jlink.rules（只覆盖 J-Link）。
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OCD_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
RULES_SRC="${OCD_ROOT}/contrib/60-openocd.rules"
DEST="/etc/udev/rules.d/99-stm32-openocd.rules"

if [[ ! -f "${RULES_SRC}" ]]; then
  RULES_SRC="${SCRIPT_DIR}/99-jlink.rules"
  DEST="/etc/udev/rules.d/99-jlink.rules"
  echo "未找到 contrib/60-openocd.rules，改用本地 ${RULES_SRC}（仅覆盖 J-Link）" >&2
fi

if [[ ! -f "${RULES_SRC}" ]]; then
  echo "规则文件缺失，请先 python3 flash/flash.py install-openocd" >&2
  exit 1
fi

if [[ "$(id -u)" -ne 0 ]]; then
  if command -v sudo >/dev/null 2>&1; then
    exec sudo bash "${BASH_SOURCE[0]}" "$@"
  fi
  echo "需要 root 或 sudo 才能写入 ${DEST}" >&2
  exit 1
fi

install -m 0644 "${RULES_SRC}" "${DEST}"
udevadm control --reload-rules
udevadm trigger
echo "已安装 ${DEST}"
echo "若仍无权限，执行: usermod -aG plugdev <用户名> 后重新登录并拔插 USB"
