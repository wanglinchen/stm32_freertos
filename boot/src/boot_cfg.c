/* Boot 侧参数分区解析：boot_cfg.c
 *
 * 格式与 fml/storage/src/fml_cfg.c 必须逐字节一致（AT24C02 上 A/B 两份 128 B，
 * 头 6 B = magic 'C''F' + ver 0x01 + seq + CRC16-CCITT 小端，记录 6 B =
 * id + len + 4 B 小端值）。这里复制了一份最小解析/写回，原因同样是 boot 不能
 * 依赖 FML 层（FML 依赖日志、VFS、BSL，体积远超 64 KB 槽的预算）。
 *
 * 只要改了一侧的格式，另一侧必须同步——这是本工程唯一有意保留的"双写"，
 * 判据在 boot 上板用例里：boot 写坏的份，app 的 /dev/cfg 必须还能读出旧值。
 */

#include "boot_cfg.h"

#include "boot_i2c.h"

#define BOOT_CFG_COPIES 2U
#define BOOT_CFG_COPY_BYTES 128U
#define BOOT_CFG_HDR_BYTES 6U
#define BOOT_CFG_REC_BYTES 6U
#define BOOT_CFG_MAX_RECS \
    ((BOOT_CFG_COPY_BYTES - BOOT_CFG_HDR_BYTES) / BOOT_CFG_REC_BYTES)
#define BOOT_CFG_MAGIC0 0x43U
#define BOOT_CFG_MAGIC1 0x46U
#define BOOT_CFG_VERSION 0x01U
#define BOOT_CFG_SEQ_MAX 254U

struct boot_cfg_rec {
    uint8_t id;
    uint8_t len;
    uint32_t value;
};

static struct {
    uint8_t valid;
    uint8_t active;
    uint8_t seq;
    unsigned count;
    struct boot_cfg_rec rec[BOOT_CFG_MAX_RECS];
} s_boot_cfg;

static unsigned boot_cfg_crc16(const uint8_t *buf, unsigned len)
{
    unsigned crc = 0xFFFFU;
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

static void boot_cfg_parse(const uint8_t *img, unsigned copy)
{
    unsigned off;

    s_boot_cfg.seq = img[3];
    s_boot_cfg.active = (uint8_t)copy;
    s_boot_cfg.count = 0U;
    for (off = BOOT_CFG_HDR_BYTES;
         off + BOOT_CFG_REC_BYTES <= BOOT_CFG_COPY_BYTES;
         off += BOOT_CFG_REC_BYTES) {
        uint8_t id = img[off];
        uint8_t len = img[off + 1U];

        if (id == 0U || id == 0xFFU || len == 0U || len > 4U ||
            s_boot_cfg.count >= BOOT_CFG_MAX_RECS) {
            break;
        }
        s_boot_cfg.rec[s_boot_cfg.count].id = id;
        s_boot_cfg.rec[s_boot_cfg.count].len = len;
        s_boot_cfg.rec[s_boot_cfg.count].value =
            (uint32_t)img[off + 2U] | ((uint32_t)img[off + 3U] << 8) |
            ((uint32_t)img[off + 4U] << 16) | ((uint32_t)img[off + 5U] << 24);
        s_boot_cfg.count++;
    }
}

static int boot_cfg_image_valid(const uint8_t *img)
{
    unsigned crc;

    if (img[0] != BOOT_CFG_MAGIC0 || img[1] != BOOT_CFG_MAGIC1 ||
        img[2] != BOOT_CFG_VERSION) {
        return 0;
    }
    crc = (unsigned)img[4] | ((unsigned)img[5] << 8);
    return (crc == boot_cfg_crc16(&img[BOOT_CFG_HDR_BYTES],
                                 BOOT_CFG_COPY_BYTES - BOOT_CFG_HDR_BYTES))
               ? 1 : 0;
}

int boot_cfg_load(void)
{
    uint8_t img[BOOT_CFG_COPIES][BOOT_CFG_COPY_BYTES];
    unsigned valid_mask = 0U;
    unsigned copy;

    s_boot_cfg.valid = 0U;
    s_boot_cfg.active = 0U;
    s_boot_cfg.seq = 0U;
    s_boot_cfg.count = 0U;
    for (copy = 0U; copy < BOOT_CFG_COPIES; copy++) {
        if (boot_eeprom_read((uint16_t)(copy * BOOT_CFG_COPY_BYTES),
                             img[copy], BOOT_CFG_COPY_BYTES) != 0) {
            return -1;
        }
        if (boot_cfg_image_valid(img[copy]) != 0) {
            valid_mask |= (1U << copy);
        }
    }
    if (valid_mask == 0U) {
        return 0; /* 空片：按默认（Slot A、无 CRC 期望）走 */
    }
    if (valid_mask == (1U << 0)) {
        boot_cfg_parse(img[0], 0U);
    } else if (valid_mask == (1U << 1)) {
        boot_cfg_parse(img[1], 1U);
    } else if (img[0][3] >= img[1][3]) {
        boot_cfg_parse(img[0], 0U);
    } else {
        boot_cfg_parse(img[1], 1U);
    }
    s_boot_cfg.valid = 1U;
    return 0;
}

uint32_t boot_cfg_get(uint8_t id, uint32_t def)
{
    unsigned i;

    for (i = 0U; i < s_boot_cfg.count; i++) {
        if (s_boot_cfg.rec[i].id == id) {
            return s_boot_cfg.rec[i].value;
        }
    }
    return def;
}

/* 键长度跟 fml_cfg 的键表一致：slot/btry 是 1 B，imglen/imghash 是 4 B。 */
static uint8_t boot_cfg_len_of(uint8_t id)
{
    return (id == BOOT_CFG_ID_SLOT || id == BOOT_CFG_ID_BTRY) ? 1U : 4U;
}

void boot_cfg_set(uint8_t id, uint32_t value)
{
    unsigned i;

    for (i = 0U; i < s_boot_cfg.count; i++) {
        if (s_boot_cfg.rec[i].id == id) {
            s_boot_cfg.rec[i].value = value;
            return;
        }
    }
    if (s_boot_cfg.count >= BOOT_CFG_MAX_RECS) {
        return;
    }
    s_boot_cfg.rec[s_boot_cfg.count].id = id;
    s_boot_cfg.rec[s_boot_cfg.count].len = boot_cfg_len_of(id);
    s_boot_cfg.rec[s_boot_cfg.count].value = value;
    s_boot_cfg.count++;
}

static void boot_cfg_compose(uint8_t *img, uint8_t seq)
{
    unsigned i;
    unsigned crc;

    for (i = 0U; i < BOOT_CFG_COPY_BYTES; i++) {
        img[i] = 0U;
    }
    img[0] = BOOT_CFG_MAGIC0;
    img[1] = BOOT_CFG_MAGIC1;
    img[2] = BOOT_CFG_VERSION;
    img[3] = seq;
    for (i = 0U; i < s_boot_cfg.count; i++) {
        unsigned off = BOOT_CFG_HDR_BYTES + i * BOOT_CFG_REC_BYTES;

        img[off] = s_boot_cfg.rec[i].id;
        img[off + 1U] = s_boot_cfg.rec[i].len;
        img[off + 2U] = (uint8_t)(s_boot_cfg.rec[i].value & 0xFFU);
        img[off + 3U] = (uint8_t)((s_boot_cfg.rec[i].value >> 8) & 0xFFU);
        img[off + 4U] = (uint8_t)((s_boot_cfg.rec[i].value >> 16) & 0xFFU);
        img[off + 5U] = (uint8_t)((s_boot_cfg.rec[i].value >> 24) & 0xFFU);
    }
    crc = boot_cfg_crc16(&img[BOOT_CFG_HDR_BYTES],
                         BOOT_CFG_COPY_BYTES - BOOT_CFG_HDR_BYTES);
    img[4] = (uint8_t)(crc & 0xFFU);
    img[5] = (uint8_t)((crc >> 8) & 0xFFU);
}

int boot_cfg_flush(void)
{
    uint8_t img[BOOT_CFG_COPY_BYTES];
    uint8_t back[BOOT_CFG_COPY_BYTES];
    unsigned target = (s_boot_cfg.valid != 0U) ? (unsigned)(s_boot_cfg.active ^ 1U) : 0U;
    uint8_t seq;
    unsigned i;
    int same;

    if (s_boot_cfg.seq >= BOOT_CFG_SEQ_MAX) {
        /* 回卷：两份按 1、2 重写，旧的 254 才不会被当成更新的。 */
        boot_cfg_compose(img, 1U);
        if (boot_eeprom_write(0U, img, BOOT_CFG_COPY_BYTES) != 0) {
            return -1;
        }
        boot_cfg_compose(img, 2U);
        if (boot_eeprom_write((uint16_t)BOOT_CFG_COPY_BYTES, img,
                              BOOT_CFG_COPY_BYTES) != 0) {
            return -1;
        }
        s_boot_cfg.seq = 2U;
        s_boot_cfg.active = 1U;
        s_boot_cfg.valid = 1U;
        return 0;
    }
    seq = (uint8_t)(s_boot_cfg.seq + 1U);
    boot_cfg_compose(img, seq);
    if (boot_eeprom_write((uint16_t)(target * BOOT_CFG_COPY_BYTES), img,
                          BOOT_CFG_COPY_BYTES) != 0) {
        return -1;
    }
    if (boot_eeprom_read((uint16_t)(target * BOOT_CFG_COPY_BYTES), back,
                         BOOT_CFG_COPY_BYTES) != 0) {
        return -1;
    }
    same = 1;
    for (i = 0U; i < BOOT_CFG_COPY_BYTES; i++) {
        if (img[i] != back[i]) {
            same = 0;
            break;
        }
    }
    if (same == 0) {
        return -1;
    }
    s_boot_cfg.seq = seq;
    s_boot_cfg.active = (uint8_t)target;
    s_boot_cfg.valid = 1U;
    return 0;
}

unsigned boot_cfg_seq(void)
{
    return (unsigned)s_boot_cfg.seq;
}

unsigned boot_cfg_active_copy(void)
{
    return (unsigned)s_boot_cfg.active;
}
