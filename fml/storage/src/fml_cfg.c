/* 参数分区：fml_cfg.c
 * AT24C02 的 256 B 切成 A/B 两份 128 B 副本，每份 = 6 B 头（magic、版本、序号、
 * CRC16）+ 最多 20 个 6 B 记录（id、len、4 B 小端值）。写入只改"旧"的那份，
 * 写完回读 128 B 逐字节比对，失败就保留旧份；两份都有效时序号大的生效，序号相同取 A。
 * 只放几十字节的开关/标定/计数类参数，不放日志、不放配置树。
 */

#include "fml_cfg.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_err.h"
#include "bsl_eeprom.h"

#include <stdint.h>
#include <string.h>

#define FML_CFG_COPIES 2U
#define FML_CFG_COPY_BYTES 128U
#define FML_CFG_HDR_BYTES 6U
#define FML_CFG_REC_BYTES 6U
#define FML_CFG_VALUE_MAX 4U
#define FML_CFG_MAX_RECS \
    ((FML_CFG_COPY_BYTES - FML_CFG_HDR_BYTES) / FML_CFG_REC_BYTES)

#define FML_CFG_MAGIC0 0x43U /* 'C' */
#define FML_CFG_MAGIC1 0x46U /* 'F' */
#define FML_CFG_VERSION 0x01U
/* 序号只用到 1..254：0 留给"从没写过"，255 留给空白 EEPROM（0xFF）；
 * 写满 254 次时两份一起重写成 seq=1，避免回卷后旧份反被当成新的。 */
#define FML_CFG_SEQ_MAX 254U

#define FML_CFG_ID_LOGLEVEL 1U
#define FML_CFG_ID_LED 2U
#define FML_CFG_ID_BOOTCNT 3U

struct fml_cfg_key_def {
    const char *name;
    uint8_t id;
    uint8_t len;
    uint32_t def;
};

/* 键表就是对外契约：shell、/dev/cfg 与 DTB 都不用再各记一份名字。 */
static const struct fml_cfg_key_def s_fml_cfg_keys[] = {
    {"loglevel", FML_CFG_ID_LOGLEVEL, 1U, 3U},
    {"led", FML_CFG_ID_LED, 1U, 0U},
    {"bootcnt", FML_CFG_ID_BOOTCNT, 4U, 0U},
};

#define FML_CFG_KEY_COUNT \
    (unsigned)(sizeof(s_fml_cfg_keys) / sizeof(s_fml_cfg_keys[0]))

struct fml_cfg_rec {
    uint8_t id;
    uint8_t len;
    uint32_t value;
};

struct fml_cfg_dev {
    bsl_eeprom_handle_t bsl;
    uint8_t ready;
    uint8_t valid;  /* 1 = 至少一份副本通过 magic/版本/CRC */
    uint8_t active; /* 生效副本下标 0=A、1=B */
    uint8_t seq;
    unsigned count;
    struct fml_cfg_rec rec[FML_CFG_MAX_RECS];
};

static struct fml_cfg_dev s_fml_cfg_dev;

static unsigned fml_cfg_crc16(const uint8_t *buf, unsigned len)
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

static const struct fml_cfg_key_def *fml_cfg_key_by_id(unsigned id)
{
    unsigned i;

    for (i = 0U; i < FML_CFG_KEY_COUNT; i++) {
        if ((unsigned)s_fml_cfg_keys[i].id == id) {
            return &s_fml_cfg_keys[i];
        }
    }
    return 0;
}

static const struct fml_cfg_key_def *fml_cfg_key_by_name(const char *name)
{
    unsigned i;

    if (name == 0) {
        return 0;
    }
    for (i = 0U; i < FML_CFG_KEY_COUNT; i++) {
        if (fml_vfs_util_eq(name, s_fml_cfg_keys[i].name) != 0) {
            return &s_fml_cfg_keys[i];
        }
    }
    return 0;
}

static struct fml_cfg_rec *fml_cfg_find(struct fml_cfg_dev *d, uint8_t id)
{
    unsigned i;

    for (i = 0U; i < d->count; i++) {
        if (d->rec[i].id == id) {
            return &d->rec[i];
        }
    }
    return 0;
}

static uint32_t fml_cfg_get_u32(struct fml_cfg_dev *d, uint8_t id)
{
    const struct fml_cfg_rec *rec = fml_cfg_find(d, id);

    return (rec != 0) ? rec->value : 0U;
}

static void fml_cfg_set_u32(struct fml_cfg_dev *d, uint8_t id, uint32_t value)
{
    struct fml_cfg_rec *rec = fml_cfg_find(d, id);
    const struct fml_cfg_key_def *def = fml_cfg_key_by_id(id);

    if (def == 0) {
        return;
    }
    if (rec != 0) {
        rec->value = value;
        return;
    }
    if (d->count >= FML_CFG_MAX_RECS) {
        return;
    }
    rec = &d->rec[d->count];
    rec->id = def->id;
    rec->len = def->len;
    rec->value = value;
    d->count++;
}

/* 128 B 副本是否可信：magic、版本、CRC16 三项都对才算，任一项错就整份作废，
 * 不做"只修一半"的事——半修过的副本下次上电还会是坏的。 */
static int fml_cfg_image_valid(const uint8_t *img)
{
    unsigned crc;

    if (img[0] != FML_CFG_MAGIC0 || img[1] != FML_CFG_MAGIC1 ||
        img[2] != FML_CFG_VERSION) {
        return 0;
    }
    crc = (unsigned)img[4] | ((unsigned)img[5] << 8);
    return (crc == fml_cfg_crc16(&img[FML_CFG_HDR_BYTES],
                                FML_CFG_COPY_BYTES - FML_CFG_HDR_BYTES))
               ? 1 : 0;
}

/* 把一份合法副本解析进 RAM 表。记录按 (id,len,value) 顺序排，遇到 id=0 或
 * len 越界就当表结束——写入端永远不会有这种形状，出现即说明该份内容已经被污染。 */
static void fml_cfg_parse(struct fml_cfg_dev *d, const uint8_t *img, unsigned copy)
{
    unsigned off;

    d->seq = img[3];
    d->active = (uint8_t)copy;
    d->count = 0U;
    for (off = FML_CFG_HDR_BYTES;
         off + FML_CFG_REC_BYTES <= FML_CFG_COPY_BYTES;
         off += FML_CFG_REC_BYTES) {
        uint8_t id = img[off];
        uint8_t len = img[off + 1U];

        if (id == 0U || id == 0xFFU || len == 0U || len > FML_CFG_VALUE_MAX ||
            d->count >= FML_CFG_MAX_RECS) {
            break;
        }
        d->rec[d->count].id = id;
        d->rec[d->count].len = len;
        d->rec[d->count].value = (uint32_t)img[off + 2U] |
                                 ((uint32_t)img[off + 3U] << 8) |
                                 ((uint32_t)img[off + 4U] << 16) |
                                 ((uint32_t)img[off + 5U] << 24);
        d->count++;
    }
}

static void fml_cfg_compose(struct fml_cfg_dev *d, uint8_t *img, uint8_t seq)
{
    unsigned i;
    unsigned crc;

    (void)memset(img, 0, FML_CFG_COPY_BYTES);
    img[0] = FML_CFG_MAGIC0;
    img[1] = FML_CFG_MAGIC1;
    img[2] = FML_CFG_VERSION;
    img[3] = seq;
    for (i = 0U; i < d->count && i < FML_CFG_MAX_RECS; i++) {
        unsigned off = FML_CFG_HDR_BYTES + i * FML_CFG_REC_BYTES;

        img[off] = d->rec[i].id;
        img[off + 1U] = d->rec[i].len;
        img[off + 2U] = (uint8_t)(d->rec[i].value & 0xFFU);
        img[off + 3U] = (uint8_t)((d->rec[i].value >> 8) & 0xFFU);
        img[off + 4U] = (uint8_t)((d->rec[i].value >> 16) & 0xFFU);
        img[off + 5U] = (uint8_t)((d->rec[i].value >> 24) & 0xFFU);
    }
    crc = fml_cfg_crc16(&img[FML_CFG_HDR_BYTES],
                        FML_CFG_COPY_BYTES - FML_CFG_HDR_BYTES);
    img[4] = (uint8_t)(crc & 0xFFU);
    img[5] = (uint8_t)((crc >> 8) & 0xFFU);
}

static void fml_cfg_defaults(struct fml_cfg_dev *d)
{
    unsigned i;

    d->count = 0U;
    for (i = 0U; i < FML_CFG_KEY_COUNT; i++) {
        fml_cfg_set_u32(d, s_fml_cfg_keys[i].id, s_fml_cfg_keys[i].def);
    }
}

/* 两份副本都读一遍，选出应该生效的那份。读取失败不当成"内容为空"：
 * 总线有问题时宁可让 init 失败，也不要拿默认值覆盖掉用户参数。 */
static int fml_cfg_resolve(struct fml_cfg_dev *d)
{
    uint8_t img[FML_CFG_COPIES][FML_CFG_COPY_BYTES];
    unsigned valid_mask = 0U;
    unsigned copy;

    for (copy = 0U; copy < FML_CFG_COPIES; copy++) {
        if (bsl_eeprom_handle_read(d->bsl, (uint16_t)(copy * FML_CFG_COPY_BYTES),
                                   img[copy], FML_CFG_COPY_BYTES) != (int)BSL_OK) {
            return -1;
        }
        if (fml_cfg_image_valid(img[copy]) != 0) {
            valid_mask |= (1U << copy);
        }
    }

    d->valid = (valid_mask != 0U) ? 1U : 0U;
    if (valid_mask == 0U) {
        d->seq = 0U;
        d->active = 0U;
        fml_cfg_defaults(d);
        return 0;
    }
    if (valid_mask == (1U << 0) || valid_mask == (1U << 1)) {
        copy = (valid_mask == (1U << 0)) ? 0U : 1U;
        fml_cfg_parse(d, img[copy], copy);
        return 0;
    }
    /* 两份都有效：序号大的新；序号相同按 A（写入端每落一次都会让序号前进）。 */
    if (img[0][3] >= img[1][3]) {
        fml_cfg_parse(d, img[0], 0U);
    } else {
        fml_cfg_parse(d, img[1], 1U);
    }
    return 0;
}

/* 写一份副本并回读 128 B 逐字节比对：EEPROM 页写有 5 ms 自擦写窗口，写完立刻
 * 读有可能撞在窗口里，所以回读失败就等于这次写不可信，交给 commit 决定保留旧份。 */
static int fml_cfg_write_copy(struct fml_cfg_dev *d, unsigned copy, uint8_t seq)
{
    uint8_t img[FML_CFG_COPY_BYTES];
    uint8_t back[FML_CFG_COPY_BYTES];

    fml_cfg_compose(d, img, seq);
    if (bsl_eeprom_handle_write(d->bsl, (uint16_t)(copy * FML_CFG_COPY_BYTES),
                                img, FML_CFG_COPY_BYTES) != (int)BSL_OK) {
        return -1;
    }
    if (bsl_eeprom_handle_read(d->bsl, (uint16_t)(copy * FML_CFG_COPY_BYTES),
                               back, FML_CFG_COPY_BYTES) != (int)BSL_OK ||
        memcmp(img, back, FML_CFG_COPY_BYTES) != 0) {
        return -1;
    }
    return 0;
}

/* 把 RAM 表写到"旧"的那份：A/B 轮换保证任何一次写坏都还有完整旧份可退。 */
static int fml_cfg_commit(struct fml_cfg_dev *d)
{
    unsigned target = (d->valid != 0U) ? (unsigned)(d->active ^ 1U) : 0U;
    uint8_t seq;

    /* 序号用到 254 就回卷：两份一起按 1、2 重写，否则旧份的 254 会被当成更新的。 */
    if (d->seq >= FML_CFG_SEQ_MAX) {
        if (fml_cfg_write_copy(d, 0U, 1U) != 0 ||
            fml_cfg_write_copy(d, 1U, 2U) != 0) {
            return -1;
        }
        d->seq = 2U;
        d->active = 1U;
        d->valid = 1U;
        return 0;
    }
    seq = (uint8_t)(d->seq + 1U);
    if (fml_cfg_write_copy(d, target, seq) != 0) {
        return -1;
    }
    d->seq = seq;
    d->active = (uint8_t)target;
    d->valid = 1U;
    return 0;
}

int fml_cfg_get_text(const char *name, char *buf, unsigned cap)
{
    const struct fml_cfg_key_def *def = fml_cfg_key_by_name(name);

    if (def == 0 || buf == 0 || cap == 0U) {
        return -1;
    }
    if (s_fml_cfg_dev.ready == 0U) {
        return -1;
    }
    return fml_vfs_util_u32(buf, cap, fml_cfg_get_u32(&s_fml_cfg_dev, def->id));
}

/* 值越界一律拒绝：loglevel 超过 DEBUG、led 超过蓝灯这种数写进 EEPROM 只会让
 * 下次上电的消费者拿到非法值，不如当场报错。 */
static int fml_cfg_value_allowed(const struct fml_cfg_key_def *def, uint32_t value)
{
    if (def->len == 1U) {
        if (value > 0xFFU) {
            return 0;
        }
        if (def->id == FML_CFG_ID_LOGLEVEL && value > FML_LOG_LEVEL_DEBUG) {
            return 0;
        }
        if (def->id == FML_CFG_ID_LED && value > 3U) {
            return 0;
        }
    }
    return 1;
}

int fml_cfg_set_text(const char *name, const char *value)
{
    const struct fml_cfg_key_def *def = fml_cfg_key_by_name(name);
    struct fml_cfg_dev *d = &s_fml_cfg_dev;
    uint32_t parsed;
    int rc;

    if (def == 0 || value == 0 || d->ready == 0U) {
        return -1;
    }
    if (fml_vfs_util_parse_u32(value, &parsed) != 0 ||
        fml_cfg_value_allowed(def, parsed) == 0) {
        return -1;
    }
    fml_cfg_set_u32(d, def->id, parsed);
    rc = fml_cfg_commit(d);
    if (rc != 0) {
        return rc;
    }
    if (def->id == FML_CFG_ID_LOGLEVEL) {
        fml_log_set_level((uint8_t)parsed);
    }
    return 0;
}

int fml_cfg_list_text(char *buf, unsigned cap)
{
    unsigned i;

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    if (s_fml_cfg_dev.ready == 0U) {
        return fml_vfs_util_text(buf, cap, "absent");
    }
    buf[0] = '\0';
    for (i = 0U; i < FML_CFG_KEY_COUNT; i++) {
        char num[12];

        if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
            return -1;
        }
        if (fml_vfs_util_append(buf, cap, s_fml_cfg_keys[i].name) != 0 ||
            fml_vfs_util_append(buf, cap, "=") != 0) {
            return -1;
        }
        (void)fml_vfs_util_u32(num, sizeof num,
                               fml_cfg_get_u32(&s_fml_cfg_dev,
                                               s_fml_cfg_keys[i].id));
        if (fml_vfs_util_append(buf, cap, num) != 0) {
            return -1;
        }
    }
    return 0;
}

int fml_cfg_reset(void)
{
    struct fml_cfg_dev *d = &s_fml_cfg_dev;
    int rc;

    if (d->ready == 0U) {
        return -1;
    }
    fml_cfg_defaults(d);
    rc = fml_cfg_commit(d);
    if (rc == 0) {
        fml_log_set_level((uint8_t)fml_cfg_get_u32(d, FML_CFG_ID_LOGLEVEL));
    }
    return rc;
}

int fml_cfg_state_text(char *buf, unsigned cap)
{
    struct fml_cfg_dev *d = &s_fml_cfg_dev;
    char text[32];
    char num[12];

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    if (d->ready == 0U) {
        return fml_vfs_util_text(buf, cap, "absent");
    }
    if (d->valid == 0U) {
        return fml_vfs_util_text(buf, cap, "blank");
    }
    (void)fml_vfs_util_text(text, sizeof text, "ok seq=");
    (void)fml_vfs_util_u32(num, sizeof num, (uint32_t)d->seq);
    (void)fml_vfs_util_append(text, sizeof text, num);
    (void)fml_vfs_util_append(text, sizeof text, (d->active == 0U) ? " copy=A" : " copy=B");
    (void)fml_vfs_util_append(text, sizeof text, " boot=");
    (void)fml_vfs_util_u32(num, sizeof num, fml_cfg_get_u32(d, FML_CFG_ID_BOOTCNT));
    (void)fml_vfs_util_append(text, sizeof text, num);
    return fml_vfs_util_text(buf, cap, text);
}

/* ---- /dev/cfg 节点 ---- */

static int fml_cfg_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    switch (arg) {
    case 0: /* state */
        return fml_cfg_state_text(buf, cap);
    case -1: /* list（用负数，避开键 id 1..3 的取值） */
        return fml_cfg_list_text(buf, cap);
    default: /* 其余 arg 是键 id：直接给该键的十进制值 */
        if (fml_cfg_key_by_id((unsigned)arg) == 0) {
            return fml_vfs_util_text(buf, cap, "ENOENT");
        }
        return fml_vfs_util_u32(buf, cap,
                                fml_cfg_get_u32(&s_fml_cfg_dev, (uint8_t)arg));
    }
}

static int fml_cfg_vfs_write(void *ctx, int arg, const char *value)
{
    const struct fml_cfg_key_def *def = fml_cfg_key_by_id((unsigned)arg);

    (void)ctx;
    if (def == 0) {
        return -1;
    }
    return (fml_cfg_set_text(def->name, value) == 0) ? 0 : -1;
}

/* 写任意值即恢复默认：`write /dev/cfg/reset 1`。 */
static int fml_cfg_vfs_write_reset(void *ctx, int arg, const char *value)
{
    (void)ctx;
    (void)arg;
    (void)value;
    return (fml_cfg_reset() == 0) ? 0 : -1;
}

static const fml_vfs_node_t s_fml_cfg_vfs_nodes[] = {
    {"/dev/cfg/state", "r", "ok seq=N copy=A|B boot=N | blank",
     fml_cfg_vfs_read, 0, &s_fml_cfg_dev, 0, 35},
    {"/dev/cfg/list", "r", "loglevel=N led=N bootcnt=N",
     fml_cfg_vfs_read, 0, &s_fml_cfg_dev, -1, 36},
    {"/dev/cfg/loglevel", "rw", "0..4, applied to log level",
     fml_cfg_vfs_read, fml_cfg_vfs_write, &s_fml_cfg_dev, (int)FML_CFG_ID_LOGLEVEL, 37},
    {"/dev/cfg/led", "rw", "0..3 default effect, consumed by APL",
     fml_cfg_vfs_read, fml_cfg_vfs_write, &s_fml_cfg_dev, (int)FML_CFG_ID_LED, 38},
    {"/dev/cfg/bootcnt", "rw", "boot counter, +1 each boot",
     fml_cfg_vfs_read, fml_cfg_vfs_write, &s_fml_cfg_dev, (int)FML_CFG_ID_BOOTCNT, 39},
    {"/dev/cfg/reset", "w", "write any value to restore defaults",
     0, fml_cfg_vfs_write_reset, &s_fml_cfg_dev, 2, 40},
};

static void __attribute__((constructor)) fml_cfg_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_cfg_vfs_nodes) /
                               sizeof(s_fml_cfg_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_cfg_vfs_nodes[i]);
    }
}

int fml_cfg_init(void)
{
    struct fml_cfg_dev *d = &s_fml_cfg_dev;
    uint8_t seq;
    unsigned boot;
    int rc;

    if (d->ready != 0U) {
        return 0;
    }
    if (d->bsl == 0) {
        d->bsl = bsl_eeprom_open(0U);
    }
    if (d->bsl == 0) {
        return -1;
    }
    rc = (int)bsl_eeprom_handle_init(d->bsl);
    if (rc != (int)BSL_OK) {
        return rc;
    }
    rc = fml_cfg_resolve(d);
    if (rc != 0) {
        return rc;
    }
    /* 每次上电 +1 并立刻落盘：这一步本身既是"计数器"，也是每次启动对
     * EEPROM 写-读链路的一次自检。序号同时前进，写在另一份副本上。 */
    boot = fml_cfg_get_u32(d, FML_CFG_ID_BOOTCNT);
    fml_cfg_set_u32(d, FML_CFG_ID_BOOTCNT, boot + 1U);
    rc = fml_cfg_commit(d);
    if (rc != 0) {
        return rc;
    }
    seq = d->seq;
    d->ready = 1U;
    fml_log_set_level((uint8_t)fml_cfg_get_u32(d, FML_CFG_ID_LOGLEVEL));
    {
        char text[32];
        char num[12];

        (void)fml_vfs_util_text(text, sizeof text, "cfg seq=");
        (void)fml_vfs_util_u32(num, sizeof num, (uint32_t)seq);
        (void)fml_vfs_util_append(text, sizeof text, num);
        (void)fml_vfs_util_append(text, sizeof text, " boot=");
        (void)fml_vfs_util_u32(num, sizeof num,
                               fml_cfg_get_u32(d, FML_CFG_ID_BOOTCNT));
        (void)fml_vfs_util_append(text, sizeof text, num);
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_STORAGE, text);
    }
    return 0;
}

/* 自初始化钩子：同 eeprom —— 由 fml 节点表在启动时调用，器件缺失只让 init 返回
 * 错误码，不影响启动判定（省掉 EEPROM 时其余设备照常工作）。 */
static int fml_cfg_node_init(void *data)
{
    (void)data;
    (void)fml_cfg_init();
    return 0;
}

static fml_node_t s_fml_cfg_node = {
    "cfg",
    &s_fml_cfg_dev,
    fml_cfg_node_init,
    0,
};

void fml_cfg_register_node(void)
{
    (void)fml_core_register_node(&s_fml_cfg_node);
}

static void __attribute__((constructor)) fml_cfg_register_node_ctor(void)
{
    fml_cfg_register_node();
}