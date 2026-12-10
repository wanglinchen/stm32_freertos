/* YMODEM 接收器：boot_ota.c
 *
 * 协议（只实现 Tera Term / `yota_send.py` 这一侧的必需子集）：
 *   1) boot 每 1 s 发 'C' 催发送端发 0 号包（头包，内容是 "文件名\0<字节数>\0"）；
 *   2) 头包 ACK 后擦除 Slot B，擦完再发 'C' 要 1 号包；
 *   3) 每包 SOH(128 B)/STX(1024 B) + seq + data + CRC16(0x1021, 初值 0)；
 *      写进 flash 后 ACK；重复 seq 补 ACK（发送端没收到 ACK 会重发）；
 *   4) EOT → ACK + 'C'，等到空包（seq=0、无文件名）→ ACK，结束。
 *
 * 为什么边收边算 CRC32：host 不需要事先算好 hash，boot 自己算出来的就是
 * metadata 里写的那个；这样"刷进去的那份字节"和"校验的那份字节"不可能错位。
 */

#include "boot_ota.h"

#include "boot_cfg.h"
#include "boot_crc32.h"
#include "boot_flash.h"
#include "boot_uart.h"

#define OTA_SOH 0x01U
#define OTA_STX 0x02U
#define OTA_EOT 0x04U
#define OTA_ACK 0x06U
#define OTA_NAK 0x15U
#define OTA_CAN 0x18U
#define OTA_CRC_REQ 'C'

#define OTA_TRIGGER 'Y'
#define OTA_TRIGGER_WINDOW_MS 400U
#define OTA_HEADER_WAIT_MS 1000U
#define OTA_BYTE_WAIT_MS 500U
#define OTA_EOT_WAIT_MS 2000U

static void ota_send(uint8_t b)
{
    boot_uart_puts((char[2]){(char)b, '\0'});
}

/* 一帧最长 1024 B + 头尾；静态缓冲省栈（boot 栈只有 0x800）。 */
static uint8_t s_ota_pkt[1024];

static unsigned ota_crc16(const uint8_t *buf, unsigned len)
{
    unsigned crc = 0U;
    unsigned i;
    unsigned bit;

    for (i = 0U; i < len; i++) {
        crc ^= (unsigned)buf[i] << 8;
        for (bit = 0U; bit < 8U; bit++) {
            crc = ((crc & 0x8000U) != 0U) ? (((crc << 1) ^ 0x1021U) & 0xFFFFU)
                                          : ((crc << 1) & 0xFFFFU);
        }
    }
    return crc;
}

/* 读一帧。返回 0 = 拿到数据帧（seq 与 dlen 有效），1 = EOT，-1 = 超时/取消/CRC 错。 */
static int ota_recv_frame(uint8_t *seq, unsigned *dlen, unsigned first_wait_ms,
                          int skip_garbage)
{
    uint32_t c;
    unsigned i;
    unsigned len;
    unsigned crc_calc;
    unsigned crc_wire;
    unsigned ticks;
    int got_start = 0;

    /* 触发阶段主机在"补 'Y'"，进协议后可能还有一两个残留字节在线上；
     * 头包阶段必须能跳过它们，否则会被当成"规范外字节"直接判失败——实测就是
     * 10 次 'C' 在几毫秒内被烧光、boot 直接放弃升级。 */
    ticks = first_wait_ms / 100U;
    if (ticks == 0U) {
        ticks = 1U;
    }
    for (i = 0U; i < ticks; i++) {
        if (boot_uart_getc_timeout(&c, 100U) != 0) {
            continue;
        }
        if (c == OTA_EOT) {
            return 1;
        }
        if (c == OTA_CAN) {
            return -1;
        }
        if (c == OTA_SOH || c == OTA_STX) {
            got_start = 1;
            break;
        }
        if (skip_garbage == 0) {
            return -1;
        }
    }
    if (got_start == 0) {
        return -1;
    }
    len = (c == OTA_SOH) ? 128U : 1024U;
    if (boot_uart_getc_timeout(&c, OTA_BYTE_WAIT_MS) != 0) {
        return -1;
    }
    *seq = (uint8_t)c;
    for (i = 0U; i < len; i++) {
        if (boot_uart_getc_timeout(&c, OTA_BYTE_WAIT_MS) != 0) {
            return -1;
        }
        s_ota_pkt[i] = (uint8_t)c;
    }
    if (boot_uart_getc_timeout(&c, OTA_BYTE_WAIT_MS) != 0) {
        return -1;
    }
    crc_wire = (unsigned)c << 8;
    if (boot_uart_getc_timeout(&c, OTA_BYTE_WAIT_MS) != 0) {
        return -1;
    }
    crc_wire |= (unsigned)c;
    crc_calc = ota_crc16(s_ota_pkt, len);
    if (crc_wire != crc_calc) {
        boot_uart_puts("[BOOT] ota: crc mismatch, nak\r\n");
        return -1;
    }
    *dlen = len;
    return 0;
}

/* 从 "文件名\0<size>\0..." 里抠出字节数；没有数字就返回 0（后面按实收计数）。 */
static uint32_t ota_parse_size(unsigned dlen)
{
    unsigned i = 0U;
    uint32_t size = 0U;

    while (i < dlen && s_ota_pkt[i] != 0U) {
        i++;
    }
    i++; /* 跳过 NUL */
    while (i < dlen && s_ota_pkt[i] >= '0' && s_ota_pkt[i] <= '9') {
        size = size * 10U + (uint32_t)(s_ota_pkt[i] - '0');
        i++;
    }
    return size;
}

/* wait_ms>0：只在窗口内认 'Y'（正常启动路径用）。
 * wait_ms==0：一直等，直到收到 'Y'（恢复模式用——那时候没有可跑的镜像，
 *             唯一出路就是串口推一份上来，早退没意义）。 */
static int ota_run(uint32_t wait_ms)
{
    uint32_t c;
    uint8_t seq;
    unsigned dlen;
    unsigned expect = 1U;
    uint32_t written = 0U;
    uint32_t size_hint = 0U;
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t flash_crc;
    int got;
    int rc;

    if (wait_ms == 0U) {
        /* 恢复模式：非 'Y' 的字节一律丢掉（主机可能在补 'Y'、也可能在敲别的），
         * 一轮一轮等，不返回。 */
        for (;;) {
            if (boot_uart_getc_timeout(&c, 1000U) == 0 &&
                c == (uint32_t)OTA_TRIGGER) {
                break;
            }
        }
    } else {
        if (boot_uart_getc_timeout(&c, wait_ms) != 0) {
            return 0;
        }
        if (c != (uint32_t)OTA_TRIGGER) {
            return 0;
        }
    }

    /* 触发窗口里主机是连着补 'Y' 的，RX 里还压着一串；不清掉就会被当成
     * "规范外字节"，把头包吃掉。这里最多清 256 个，够覆盖窗口内的补发。 */
    {
        unsigned drain;
        uint32_t junk;

        for (drain = 0U; drain < 256U; drain++) {
            if (boot_uart_getc_timeout(&junk, 1U) != 0) {
                break;
            }
        }
    }

    boot_uart_puts("\r\n[BOOT] ota: ymodem requested, waiting header\r\n");
    got = -1;
    for (rc = 0; rc < 10; rc++) {
        ota_send(OTA_CRC_REQ);
        if (ota_recv_frame(&seq, &dlen, OTA_HEADER_WAIT_MS, 1) == 0) {
            got = 0;
            break;
        }
    }
    if (got != 0 || seq != 0U) {
        boot_uart_puts("[BOOT] ota: no header, abort\r\n");
        return -1;
    }
    size_hint = ota_parse_size(dlen);
    boot_uart_puts("[BOOT] ota: image size ");
    boot_uart_u32(size_hint);
    boot_uart_puts(" B, erase slot B\r\n");
    if (size_hint != 0U && size_hint > BOOT_SLOT_B_BYTES) {
        boot_uart_puts("[BOOT] ota: image larger than slot B, abort\r\n");
        return -1;
    }
    if (boot_flash_erase(BOOT_SLOT_B_BASE, BOOT_SLOT_B_BYTES) != 0) {
        boot_uart_puts("[BOOT] ota: erase failed, abort\r\n");
        return -1;
    }
    ota_send(OTA_ACK);
    ota_send(OTA_CRC_REQ);

    for (;;) {
        int frame = ota_recv_frame(&seq, &dlen, OTA_EOT_WAIT_MS, 0);

        if (frame == 1) {
            ota_send(OTA_ACK);
            ota_send(OTA_CRC_REQ);
            /* 结束包：ETX 后紧跟一个 0 号空包，收到就 ACK 收工。 */
            if (ota_recv_frame(&seq, &dlen, OTA_HEADER_WAIT_MS, 1) == 0 && seq == 0U) {
                ota_send(OTA_ACK);
            }
            break;
        }
        if (frame < 0) {
            ota_send(OTA_CAN);
            ota_send(OTA_CAN);
            boot_uart_puts("[BOOT] ota: frame error, abort\r\n");
            return -1;
        }
        if (seq == (uint8_t)expect) {
            uint32_t addr = BOOT_SLOT_B_BASE + written;
            unsigned real = dlen;
            unsigned prog;
            unsigned pad;

            if (written + dlen > BOOT_SLOT_B_BYTES) {
                boot_uart_puts("[BOOT] ota: exceeds slot B, abort\r\n");
                return -1;
            }
            /* 最后一包是主机用 0xFF 补齐的：按头包里的真实字节数截断，
             * 否则 written 会多出补齐量，CRC 也就覆盖到镜像之外去了
             * （实测 167992 B 的镜像被算成 168960 B，直接判 size mismatch）。 */
            if (size_hint != 0U && written + dlen > size_hint) {
                real = (unsigned)(size_hint - written);
            }
            prog = (real + 3U) & ~3U; /* flash 只能按字写，尾部补 0xFF */
            for (pad = real; pad < prog; pad++) {
                s_ota_pkt[pad] = 0xFFU;
            }
            if (boot_flash_program(addr, s_ota_pkt, prog) != 0) {
                boot_uart_puts("[BOOT] ota: program failed, abort\r\n");
                return -1;
            }
            crc = boot_crc32_update(crc, s_ota_pkt, real);
            written += real;
            expect = (expect + 1U) & 0xFFU;
            /* 进度先打完再 ACK：DR 只有一字节深，ACK 之后主机 ~1 ms 就发下一包，
             * 这时候还在打印就会把包头吃掉。 */
            if ((written & 0x3FFFU) == 0U) {
                boot_uart_puts("[BOOT] ota: ");
                boot_uart_u32(written >> 10);
                boot_uart_puts(" KiB\r\n");
            }
            ota_send(OTA_ACK);
        } else if (seq == (uint8_t)((expect + 0xFFU) & 0xFFU)) {
            ota_send(OTA_ACK); /* 重发包：ACK 一下让它继续，不重复写 */
        } else {
            boot_uart_puts("[BOOT] ota: unexpected seq, abort\r\n");
            return -1;
        }
    }

    if (size_hint != 0U && written != size_hint) {
        boot_uart_puts("[BOOT] ota: size mismatch, abort\r\n");
        return -1;
    }
    if (written == 0U) {
        boot_uart_puts("[BOOT] ota: empty image, abort\r\n");
        return -1;
    }
    crc = ~crc;
    /* 写完立刻回读对账：算的是"收的字节"，读的是"flash 里的字节"，
     * 编程没落地（电压/写保护）会在这里暴露，而不是等下次上电才发现。 */
    flash_crc = boot_crc32_flash(BOOT_SLOT_B_BASE, written);
    boot_uart_puts("[BOOT] ota: done len=");
    boot_uart_u32(written);
    boot_uart_puts(" crc=");
    boot_uart_hex32(crc);
    boot_uart_puts(flash_crc == crc ? " verify ok\r\n" : " verify FAILED\r\n");
    if (flash_crc != crc) {
        return -1;
    }

    boot_cfg_set(BOOT_CFG_ID_SLOT, 1U);
    boot_cfg_set(BOOT_CFG_ID_IMGLEN, written);
    boot_cfg_set(BOOT_CFG_ID_IMGHASH, crc);
    boot_cfg_set(BOOT_CFG_ID_BTRY, 0U);
    if (boot_cfg_flush() != 0) {
        boot_uart_puts("[BOOT] ota: cfg write failed, abort\r\n");
        return -1;
    }
    boot_uart_puts("[BOOT] ota: metadata -> slot B, jump\r\n");
    return 1;
}

int boot_ota_poll(void)
{
    return ota_run(OTA_TRIGGER_WINDOW_MS);
}

int boot_ota_poll_recovery(void)
{
    return ota_run(0U);
}
