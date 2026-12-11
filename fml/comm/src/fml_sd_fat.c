/* SD 卡上的 FAT32 只读层：fml_sd_fat.c
 * 调用链：shell → vfs read → 这里 → bsl_sd_handle_read_blocks。
 * 只做"读"，且只认 FAT32（root_entries==0、fat_sz16==0）。exFAT/FAT16 一律
 * 报 not-fat32，不做半套兼容——半套读错块比直接说"不支持"更糟。
 *
 * 缓冲放在 CCM：512 B 放栈会顶穿 shell 栈，放 bss 会顶穿 bss 预算（这两个坑
 * 在 fml_sd.c 里都踩过）。这里用 CCM 的第二块 512 B（0x10000200）。
 */

#include "fml_sd_fat.h"

#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_sd.h"

#include <stdint.h>

#define FAT_BUF_ADDR 0x10000200UL
#define FAT_BUF_BYTES 512U
#define FAT_MAX_ENTRIES 8U

struct fml_sd_fat_dev {
    uint8_t mounted;
    uint8_t probed;
    uint8_t state; /* 见 FAT_ST_* */
    uint8_t name[16];
    uint32_t part_lba;
    uint32_t fat_lba;
    uint32_t data_lba;
    uint32_t cluster_bytes;
    uint32_t root_cluster;
    uint32_t fat_bytes;
    uint32_t blocks;
    uint32_t fw_size;
    uint32_t fw_cluster;
};

enum {
    FAT_ST_UNPROBED = 0,
    FAT_ST_OK = 1,
    FAT_ST_NO_CARD = 2,
    FAT_ST_NOT_FAT32 = 3,
    FAT_ST_IO = 4
};

static struct fml_sd_fat_dev s_fat;
static uint8_t *const s_buf = (uint8_t *)FAT_BUF_ADDR;
static bsl_sd_handle_t s_bsl;

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int fat_read_block(uint32_t lba)
{
    return (bsl_sd_handle_read_block(s_bsl, lba, s_buf, FAT_BUF_BYTES) ==
            (int)BSL_OK)
               ? 0
               : -1;
}

/* FAT 表项：每簇 4 B，所以 512 B 一块里正好 128 项。 */
static int fat_next(uint32_t cluster, uint32_t *next)
{
    uint32_t lba = s_fat.fat_lba + (cluster * 4U) / FAT_BUF_BYTES;
    unsigned off = (unsigned)((cluster * 4U) % FAT_BUF_BYTES);

    if (fat_read_block(lba) != 0) {
        return -1;
    }
    *next = rd32(&s_buf[off]) & 0x0FFFFFFFUL;
    return 0;
}

static int cluster_lba(uint32_t cluster, uint32_t *lba)
{
    if (cluster < 2U) {
        return -1;
    }
    *lba = s_fat.data_lba + (cluster - 2U) * (s_fat.cluster_bytes / FAT_BUF_BYTES);
    return 0;
}

/* 名字比对：FAT 里是 11 B 定长（8 + 3），空格补位、大小写不敏感。 */
static int name_match(const uint8_t *ent, const uint8_t *want11)
{
    unsigned i;

    for (i = 0U; i < 11U; i++) {
        uint8_t a = ent[i];
        uint8_t b = want11[i];

        if (a >= 'a' && a <= 'z') {
            a = (uint8_t)(a - 32U);
        }
        if (b >= 'a' && b <= 'z') {
            b = (uint8_t)(b - 32U);
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

/* "FW.BIN" -> 11 B 定长；不合法（太长/没扩展名位）返回 -1。 */
static int name_to_11(const char *name, uint8_t out[11])
{
    const char *p = name;
    const char *dot = 0;
    unsigned i;

    for (i = 0U; i < 11U; i++) {
        out[i] = ' ';
    }
    for (i = 0U; p[i] != '\0'; i++) {
        if (p[i] == '.') {
            dot = &p[i];
            break;
        }
        if (i >= 8U) {
            return -1;
        }
        out[i] = (uint8_t)p[i];
    }
    if (dot == 0) {
        return (i < 8U) ? 0 : -1;
    }
    for (i = 0U; dot[1 + i] != '\0'; i++) {
        if (i >= 3U) {
            return -1;
        }
        out[8U + i] = (uint8_t)dot[1 + i];
    }
    return 0;
}

/* 扫一条目录链（起始簇由调用方给）：cb 返回非 0 就停。 */
typedef int (*fat_dir_cb_t)(const uint8_t *ent, void *ctx);

static int fat_walk_dir(uint32_t start, fat_dir_cb_t cb, void *ctx)
{
    uint32_t cluster = start;
    unsigned guard = 0U;

    while (cluster >= 2U && cluster < 0x0FFFFFF8UL && guard < 4096U) {
        uint32_t lba;
        unsigned blocks = s_fat.cluster_bytes / FAT_BUF_BYTES;
        unsigned b;

        guard++;
        if (cluster_lba(cluster, &lba) != 0) {
            return -1;
        }
        for (b = 0U; b < blocks; b++) {
            unsigned e;

            if (fat_read_block(lba + b) != 0) {
                return -1;
            }
            for (e = 0U; e < FAT_BUF_BYTES / 32U; e++) {
                const uint8_t *ent = &s_buf[e * 32U];

                if (ent[0] == 0x00U) {
                    return 0; /* 目录结束 */
                }
                if (ent[0] == 0xE5U || ent[11] == 0x0FU || ent[11] == 0x08U) {
                    continue; /* 已删 / LFN / 卷标 */
                }
                if (cb(ent, ctx) != 0) {
                    return 0;
                }
            }
        }
        if (fat_next(cluster, &cluster) != 0) {
            return -1;
        }
    }
    return 0;
}

/* 收集根目录下的子目录（最多 4 个）：FW.BIN 放在根或一级子目录都认。
 * 目录项首簇低 16 位在 26..27，高 16 位在 20..21（FAT32）。 */
#define FAT_DIR_MAX 4U

struct dir_list {
    unsigned count;
    uint32_t cluster[FAT_DIR_MAX];
    char name[FAT_DIR_MAX][9];
};

static int cb_collect_dir(const uint8_t *ent, void *ctx)
{
    struct dir_list *d = (struct dir_list *)ctx;
    unsigned i;

    if ((ent[11] & 0x10U) == 0U) {
        return 0; /* 不是目录 */
    }
    if (d->count >= FAT_DIR_MAX) {
        return 1;
    }
    /* 8.3 名是空格补位的，直接抄会把尾随空格带进输出（"IMAGES  "）。 */
    for (i = 0U; i < 8U; i++) {
        d->name[d->count][i] = (char)ent[i];
    }
    for (i = 8U; (i > 0U) && (d->name[d->count][i - 1U] == ' '); i--) {
        d->name[d->count][i - 1U] = '\0';
    }
    d->name[d->count][8] = '\0';
    d->cluster[d->count++] = (rd16(&ent[20]) << 16) | rd16(&ent[26]);
    return 0;
}

static int cb_find(const uint8_t *ent, void *ctx)
{
    uint8_t want[11];

    if (name_to_11((const char *)ctx, want) != 0) {
        return 1;
    }
    if (name_match(ent, want) != 0) {
        s_fat.fw_cluster = (rd16(&ent[20]) << 16) | rd16(&ent[26]);
        s_fat.fw_size = rd32(&ent[28]);
        return 1;
    }
    return 0;
}

int fml_sd_fat_mount(void)
{
    uint32_t p_lba = 0U;
    uint32_t spc;
    uint32_t reserved;
    uint32_t nfats;
    uint32_t fat_sz;
    unsigned i;

    if (s_fat.probed != 0U) {
        return (s_fat.state == FAT_ST_OK) ? 0 : -1;
    }
    s_fat.probed = 1U;

    if (s_bsl == 0) {
        s_bsl = bsl_sd_open(0U);
    }
    if (s_bsl == 0 || bsl_sd_handle_init(s_bsl) != (int)BSL_OK) {
        s_fat.state = FAT_ST_NO_CARD;
        return -1;
    }
    s_fat.blocks = bsl_sd_handle_blocks(s_bsl);

    if (fat_read_block(0U) != 0) {
        s_fat.state = FAT_ST_IO;
        return -1;
    }
    /* MBR：0x55AA 尾签 + 分区表；单分区 FAT32 用类型 0x0B/0x0C。 */
    if (s_buf[510] != 0x55U || s_buf[511] != 0xAAU) {
        s_fat.state = FAT_ST_NOT_FAT32;
        return -1;
    }
    for (i = 0U; i < 4U; i++) {
        const uint8_t *pe = &s_buf[446U + i * 16U];

        if ((pe[4] == 0x0BU || pe[4] == 0x0CU) && rd32(&pe[8]) != 0U) {
            p_lba = rd32(&pe[8]);
            break;
        }
    }
    if (p_lba == 0U) {
        s_fat.state = FAT_ST_NOT_FAT32;
        return -1;
    }
    s_fat.part_lba = p_lba;

    if (fat_read_block(p_lba) != 0) {
        s_fat.state = FAT_ST_IO;
        return -1;
    }
    if (s_buf[510] != 0x55U || s_buf[511] != 0xAAU ||
        rd16(&s_buf[11]) != 512U) {
        s_fat.state = FAT_ST_NOT_FAT32;
        return -1;
    }
    spc = s_buf[13];
    reserved = rd16(&s_buf[14]);
    nfats = s_buf[16];
    if (rd16(&s_buf[17]) != 0U || rd16(&s_buf[22]) != 0U) {
        s_fat.state = FAT_ST_NOT_FAT32; /* FAT16/12：根目录在保留区 */
        return -1;
    }
    fat_sz = rd32(&s_buf[36]);
    if (spc == 0U || nfats == 0U || fat_sz == 0U) {
        s_fat.state = FAT_ST_NOT_FAT32;
        return -1;
    }
    s_fat.cluster_bytes = spc * FAT_BUF_BYTES;
    s_fat.fat_bytes = fat_sz * FAT_BUF_BYTES;
    s_fat.fat_lba = p_lba + reserved;
    s_fat.data_lba = s_fat.fat_lba + nfats * fat_sz;
    s_fat.root_cluster = rd32(&s_buf[44]);
    s_fat.state = FAT_ST_OK;
    return 0;
}

const char *fml_sd_fat_state(void)
{
    (void)fml_sd_fat_mount();

    switch (s_fat.state) {
    case FAT_ST_OK:
        return "fat32";
    case FAT_ST_NO_CARD:
        return "no-card";
    case FAT_ST_NOT_FAT32:
        return "not-fat32";
    case FAT_ST_IO:
        return "io-error";
    default:
        return "unknown";
    }
}

struct ls_ctx {
    char *out;
    unsigned cap;
    unsigned used;
    unsigned count;
};

static int cb_ls(const uint8_t *ent, void *ctx)
{
    struct ls_ctx *c = (struct ls_ctx *)ctx;
    char name[13];
    unsigned i;
    unsigned n = 0U;
    unsigned k = 0U;
    char tmp[3];

    if (c->count >= FAT_MAX_ENTRIES) {
        return 1;
    }
    for (i = 0U; (i < 8U) && (ent[i] != ' ') && (n < 8U); i++) {
        name[n++] = (char)ent[i];
    }
    if (ent[8] != ' ') {
        name[n++] = '.';
        for (i = 8U; (i < 11U) && (ent[i] != ' '); i++) {
            name[n++] = (char)ent[i];
        }
    }
    name[n] = '\0';
    if (c->count != 0U) {
        name[n++] = ' ';
        name[n] = '\0';
    }
    if (c->used + n + 1U > c->cap) {
        return 1;
    }
    for (k = 0U; k < n; k++) {
        c->out[c->used++] = name[k];
    }
    c->out[c->used] = '\0';
    c->count++;
    (void)tmp;
    return 0;
}

int fml_sd_fat_ls(char *out, unsigned cap)
{
    struct ls_ctx c;

    if (out == 0 || cap == 0U || fml_sd_fat_mount() != 0) {
        return -1;
    }
    c.out = out;
    c.cap = cap;
    c.used = 0U;
    c.count = 0U;
    out[0] = '\0';
    if (fat_walk_dir(s_fat.root_cluster, cb_ls, &c) != 0) {
        return -1;
    }
    return (int)c.used;
}

/* 根目录没找到就翻一级子目录：卡上常见的目录是 IMAGES/ 这类，
 * 让用户必须把文件挪到根目录反而多一步操作。 */
static int fat_find_anywhere(const char *name)
{
    struct dir_list dirs;
    unsigned i;

    s_fat.fw_cluster = 0U;
    s_fat.fw_size = 0U;
    if (fat_walk_dir(s_fat.root_cluster, cb_find, (void *)name) != 0) {
        return -1;
    }
    if (s_fat.fw_cluster != 0U) {
        return 0;
    }
    dirs.count = 0U;
    if (fat_walk_dir(s_fat.root_cluster, cb_collect_dir, &dirs) != 0) {
        return -1;
    }
    for (i = 0U; i < dirs.count; i++) {
        if (fat_walk_dir(dirs.cluster[i], cb_find, (void *)name) != 0) {
            return -1;
        }
        if (s_fat.fw_cluster != 0U) {
            return 0;
        }
    }
    return 0;
}

int fml_sd_fat_ls_deep(char *out, unsigned cap)
{
    struct ls_ctx c;
    struct dir_list dirs;
    unsigned i;

    if (out == 0 || cap == 0U || fml_sd_fat_mount() != 0) {
        return -1;
    }
    c.out = out;
    c.cap = cap;
    c.used = 0U;
    c.count = 0U;
    out[0] = '\0';
    if (fat_walk_dir(s_fat.root_cluster, cb_ls, &c) != 0) {
        return -1;
    }
    dirs.count = 0U;
    if (fat_walk_dir(s_fat.root_cluster, cb_collect_dir, &dirs) != 0) {
        return (int)c.used;
    }
    for (i = 0U; i < dirs.count; i++) {
        if (c.used + 4U + 8U >= c.cap) {
            break;
        }
        c.out[c.used++] = ' ';
        c.out[c.used++] = '[';
        for (unsigned k = 0U; k < 8U && dirs.name[i][k] != '\0'; k++) {
            c.out[c.used++] = dirs.name[i][k];
        }
        c.out[c.used++] = ']';
        c.out[c.used++] = ':';
        c.out[c.used] = '\0';
        c.count = 0U;
        (void)fat_walk_dir(dirs.cluster[i], cb_ls, &c);
    }
    return (int)c.used;
}

int fml_sd_fat_find(const char *name, uint32_t *size, uint32_t *first_cluster)
{
    if (name == 0 || fml_sd_fat_mount() != 0) {
        return -1;
    }
    s_fat.fw_cluster = 0U;
    s_fat.fw_size = 0U;
    if (fat_find_anywhere(name) != 0) {
        return -1;
    }
    if (s_fat.fw_cluster == 0U) {
        return -1;
    }
    if (size != 0) {
        *size = s_fat.fw_size;
    }
    if (first_cluster != 0) {
        *first_cluster = s_fat.fw_cluster;
    }
    return 0;
}

/* CRC32（zlib 多项式 0xEDB88320，反射实现，与 boot_ota 的算法一致）。 */
static uint32_t crc_step(uint32_t crc, const uint8_t *p, unsigned len)
{
    unsigned i;
    unsigned b;

    for (i = 0U; i < len; i++) {
        crc ^= (uint32_t)p[i];
        for (b = 0U; b < 8U; b++) {
            crc = ((crc & 1U) != 0U) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
        }
    }
    return crc;
}

int fml_sd_fat_crc32(const char *name, uint32_t *size, uint32_t *crc)
{
    uint32_t cluster;
    uint32_t total = 0U;
    uint32_t left;
    uint32_t c = 0xFFFFFFFFUL;
    uint32_t want;

    if (fml_sd_fat_find(name, &want, &cluster) != 0) {
        return -1;
    }
    left = want;
    while (cluster >= 2U && cluster < 0x0FFFFFF8UL && left > 0U) {
        uint32_t lba;
        unsigned blocks = s_fat.cluster_bytes / FAT_BUF_BYTES;
        unsigned b;

        if (cluster_lba(cluster, &lba) != 0) {
            return -1;
        }
        for (b = 0U; b < blocks && left > 0U; b++) {
            unsigned take = (left < FAT_BUF_BYTES) ? (unsigned)left : FAT_BUF_BYTES;

            if ((bsl_sd_handle_read_blocks(s_bsl, lba + b, s_buf, 1U) !=
                 (int)BSL_OK)) {
                return -1;
            }
            c = crc_step(c, s_buf, take);
            left -= take;
            total += take;
        }
        if (left == 0U) {
            break;
        }
        if (fat_next(cluster, &cluster) != 0) {
            return -1;
        }
    }
    if (left != 0U) {
        return -1; /* 簇链没走完就断了：文件比目录项声明的短 */
    }
    if (size != 0) {
        *size = total;
    }
    if (crc != 0) {
        *crc = ~c;
    }
    return 0;
}

/* ---------------- VFS 节点 ---------------- */

static int fat_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    char tmp[16];

    (void)ctx;

    switch (arg) {
    case 0: /* state */
        return fml_vfs_util_text(buf, cap, fml_sd_fat_state());

    case 1: { /* ls：根目录里的 8.3 名，最多 8 个 */
        char list[160];

        if (fml_sd_fat_ls(list, sizeof(list)) < 0) {
            return fml_vfs_util_text(buf, cap, "none");
        }
        return fml_vfs_util_text(buf, cap, list);
    }

    case 2: { /* fw：FW.BIN 的大小，找不到回 absent */
        uint32_t size = 0U;
        uint32_t cluster = 0U;

        if (fml_sd_fat_mount() != 0) {
            return fml_vfs_util_text(buf, cap, fml_sd_fat_state());
        }
        if (fml_sd_fat_find("FW.BIN", &size, &cluster) != 0) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (fml_vfs_util_text(buf, cap, "FW.BIN size=") != 0 ||
            fml_vfs_util_u32(tmp, sizeof(tmp), size) != 0) {
            return -1;
        }
        return fml_vfs_util_append(buf, cap, tmp);
    }

    case 4: { /* lsdeep：根目录 + 一级子目录（看清卡里到底有什么） */
        char deep[160];

        if (fml_sd_fat_ls_deep(deep, sizeof(deep)) < 0) {
            return fml_vfs_util_text(buf, cap, "none");
        }
        return fml_vfs_util_text(buf, cap, deep);
    }

    case 3: { /* crc：整文件 CRC32（十进制，与 boot 的 imghash 同算法） */
        uint32_t size = 0U;
        uint32_t crc = 0U;

        if (fml_sd_fat_mount() != 0) {
            return fml_vfs_util_text(buf, cap, fml_sd_fat_state());
        }
        if (fml_sd_fat_crc32("FW.BIN", &size, &crc) != 0) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        return fml_vfs_util_u32(buf, cap, crc);
    }

    default:
        return -1;
    }
}

static const fml_vfs_node_t s_fat_nodes[] = {
    {"/dev/sd/fat/state", "r", "fat32 | not-fat32 | no-card | io-error",
     fat_vfs_read, 0, &s_fat, 0, 74},
    {"/dev/sd/fat/fw", "r", "FW.BIN size (absent = no file)", fat_vfs_read, 0,
     &s_fat, 2, 76},
    {"/dev/sd/fat/crc", "r", "CRC32 of FW.BIN (decimal)", fat_vfs_read, 0,
     &s_fat, 3, 77},
    {"/dev/sd/fat/lsdeep", "r", "root + one level of subdirs", fat_vfs_read, 0,
     &s_fat, 4, 78},
};

static void __attribute__((constructor)) fml_sd_fat_vfs_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fat_nodes) / sizeof(s_fat_nodes[0]));
         i++) {
        (void)fml_vfs_register(&s_fat_nodes[i]);
    }
}

void fml_sd_fat_register_node(void)
{
    fml_sd_fat_vfs_ctor();
}
