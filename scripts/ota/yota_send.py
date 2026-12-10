r"""把镜像通过 YMODEM 发给板上的 bootloader（`boot/src/boot_ota.c` 的接收端）。

    python scripts\ota\yota_send.py --reset --port COM5 --bin out\userdebug\objects\target\stm32f429_20261210_V358.bin
    python scripts\ota\yota_send.py --port COM5 --bin <file.bin> --no-reset   # 自己按复位键

流程对齐 boot 侧：上电 200 ms 内收到 'Y' 才进升级；所以 --reset 由本脚本用
CMSIS-DAP 复位，复位后持续补 'Y' 直到看见 boot 发的 'C'。之后是标准 YMODEM-1K：
头包（文件名 + 字节数）→ 数据包 1..N → EOT → 空包。

为什么不用现成的 ymodem 库：宿主端只需要"发"，而 Tera Term 那套还要考虑
窗口/速率/手动点按钮；这里用 pyserial 直发，包大小、超时、重传都由本文件控制，
出错信息直接打到命令行。
"""

from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

import serial

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts" / "common"))

SOH, STX, EOT, ACK, NAK, CAN = 0x01, 0x02, 0x04, 0x06, 0x15, 0x18
CRC_REQ = ord("C")
TRIGGER = ord("Y")
PACK = 1024


def crc16_xmodem(data: bytes) -> int:
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def frame(seq: int, payload: bytes) -> bytes:
    head = bytes([SOH if len(payload) == 128 else STX, seq & 0xFF])
    body = payload
    return head + body + bytes([(crc16_xmodem(body) >> 8) & 0xFF, crc16_xmodem(body) & 0xFF])


def wait_for(ser: serial.Serial, want: bytes, timeout: float) -> bool:
    end = time.time() + timeout
    while time.time() < end:
        if ser.read(1) == want:
            return True
    return False


def send_frame(ser: serial.Serial, seq: int, payload: bytes, timeout: float = 5.0, debug: bool = False) -> bool:
    for _ in range(4):
        ser.write(frame(seq, payload))
        ser.flush()
        end = time.time() + timeout
        while time.time() < end:
            got = ser.read(1)
            if got == b"\x06":
                return True
            if got == b"\x15":
                break
            if got and debug:
                print(f"  <- {got!r}")
        ser.write(b"\x18\x18")  # 重发前先取消，让接收端复位到等 'C'
        time.sleep(0.3)
        ser.write(bytes([CRC_REQ]))
        time.sleep(0.3)
    return False


def main() -> None:
    ap = argparse.ArgumentParser(description="YMODEM 发送器（配合 boot 侧 OTA 接收）")
    ap.add_argument("--port", default="COM5")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--bin", required=True, help="要发的 .bin")
    ap.add_argument("--reset", action="store_true", help="用 CMSIS-DAP 复位后自动触发")
    ap.add_argument("--name", default="firmware.bin")
    args = ap.parse_args()

    image = Path(args.bin)
    if not image.is_file():
        raise SystemExit(f"找不到 {image}")
    data = image.read_bytes()
    print(f"镜像 {image.name} {len(data)} B")

    ser = serial.Serial(args.port, args.baud, timeout=0.05)
    time.sleep(0.3)
    ser.reset_input_buffer()

    if args.reset:
        import capture as cap

        cap.set_probe("dap")
        cap.run_openocd(["init", "reset", "halt", "resume", "shutdown"])

    print("等 boot 进 OTA（复位后持续补 'Y'，等到 'ymodem requested' + 'C'）…")
    buf = bytearray()
    deadline = time.time() + 8.0
    while time.time() < deadline:
        ser.write(bytes([TRIGGER]))
        time.sleep(0.05)
        buf += ser.read(4096)
        idx = buf.find(b"ymodem requested")
        if idx >= 0 and b"C" in buf[idx:]:
            break
    else:
        ser.close()
        raise SystemExit(
            "boot 没进 OTA。收到的最后一段: "
            + buf[-200:].decode("ascii", "replace")
        )

    header = (args.name.encode() + b"\0" + str(len(data)).encode() + b"\0").ljust(128, b"\0")
    if not send_frame(ser, 0, header, timeout=30.0, debug=True):
        ser.close()
        raise SystemExit("头包被拒")
    print("头包已确认，等擦除完成后的 'C'…")
    if not wait_for(ser, b"C", 30.0):
        ser.close()
        raise SystemExit("擦除后没等到 'C'")

    total = (len(data) + PACK - 1) // PACK
    t0 = time.time()
    for idx in range(total):
        chunk = data[idx * PACK:(idx + 1) * PACK].ljust(PACK, b"\xff")
        if not send_frame(ser, (idx + 1) & 0xFF, chunk):
            ser.close()
            raise SystemExit(f"第 {idx + 1} 包重传 4 次仍失败")
        if (idx + 1) % 20 == 0 or idx + 1 == total:
            print(f"  {idx + 1}/{total} 包  {time.time() - t0:.1f}s")

    ser.write(bytes([EOT]))
    ser.flush()
    if not wait_for(ser, b"\x06", 5.0):
        ser.close()
        raise SystemExit("EOT 没有 ACK")
    if not wait_for(ser, b"C", 2.0):
        ser.close()
        raise SystemExit("EOT 后没等到空包请求")
    ser.write(frame(0, b"\0" * 128))
    ser.flush()
    wait_for(ser, b"\x06", 3.0)
    # 收尾这段时间是 boot 自己回读 flash、算 CRC、写 metadata、跳槽的阶段，
    # 把它的输出原样打出来——"发完"和"启动成功"是两件事，别混为一谈。
    end = time.time() + 3.0
    tail = bytearray()
    while time.time() < end:
        tail += ser.read(4096)
    ser.close()
    print(tail.decode("ascii", "replace"))
    print("发送完成：boot 会自己落盘 metadata 并跳 Slot B")


if __name__ == "__main__":
    main()
