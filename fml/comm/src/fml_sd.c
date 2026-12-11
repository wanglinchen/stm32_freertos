/* SD 卡功能层：fml_sd.c
 * 把 bsl_sd 的认卡结果摊成 /dev/sd 节点；没有文件系统语义。
 */

#include "fml_sd.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_sd.h"

#include <stdint.h>

struct fml_sd_dev {
    bsl_sd_handle_t bsl;
    uint8_t probed;
    uint8_t present;
    uint8_t last_rc;
    uint32_t cur_lba; /* /dev/sd/lba 设置的"当前块"，供 /dev/sd/block 读 */
};

static struct fml_sd_dev s_fml_sd_dev = {
    0, 0U, 0U, 0, 0U,
};

/* 512 B 两头都不能放：
 *   - 放栈上会把 shell 栈顶穿（实测 panic code=7 STACK_OVERFLOW，
 *     task_name="shell"）；
 *   - 放 .bss 会把 bss 预算（16384）顶超 416 B。
 * 所以落到 CCM RAM 的固定首地址：SD 驱动是 CPU 轮询读（没开 DMA），CCM 对
 * CPU 可访问；本工程不启用 .ccmram 段（ld 里 /DISCARD/ 掉两条 *(.ccmram*)），
 * 0x10000000 起没有别的消费者。节点读由 shell 串行驱动，没有并发。 */
#define SD_BLOCK_BUF_ADDR 0x10000000UL
static uint8_t *const s_sd_block = (uint8_t *)SD_BLOCK_BUF_ADDR;
#define SD_BLOCK_BUF_BYTES 512U

static const char *sd_absent_reason(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_SD_NO_CARD:
        return "absent:no-card";
    case (int)BSL_ERR_SD_NODE:
        return "absent:bad-dtb-node";
    case (int)BSL_ERR_SD_CMD:
        return "absent:cmd";
    case (int)BSL_ERR_SD_CRC:
        return "absent:crc";
    case (int)BSL_ERR_SD_DATA:
        return "absent:data";
    default:
        return "absent:io";
    }
}

/* 认卡只在第一次读节点时做一次：卡可以拔插，但本工程没有插拔中断，
 * 重复 init 只会让每次 `cat` 都花 100+ ms 在 ACMD41 上。要重认就重启。 */
static int fml_sd_dev_probe(fml_sd_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->probed != 0U) {
        return self->last_rc;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_sd_open(0U);
    }
    if (self->bsl == 0) {
        self->last_rc = (int)BSL_ERR_INVAL;
        self->probed = 1U;
        return self->last_rc;
    }
    rc = bsl_sd_handle_init(self->bsl);
    self->last_rc = rc;
    self->present = (uint8_t)((rc == (int)BSL_OK) ? 1U : 0U);
    self->probed = 1U;
    return rc;
}

static int sd_check_aa55(int verbose);

static int fml_sd_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_sd_handle_t self = (fml_sd_handle_t)ctx;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }
    rc = fml_sd_dev_probe(self);

    switch (arg) {
    case 0: /* state：bsl 侧才是"卡真的应答过"的唯一来源 */
        if (bsl_sd_handle_is_present(self->bsl) != 0) {
            return fml_vfs_util_text(buf, cap, "present");
        }
        return fml_vfs_util_text(buf, cap, sd_absent_reason(rc));

    case 1: /* card：卡类型 */
        if (self->present == 0U) {
            return fml_vfs_util_text(buf, cap, "none");
        }
        return fml_vfs_util_text(buf, cap,
                                 (bsl_sd_handle_card_type(self->bsl) == 2U)
                                     ? "sdhc"
                                     : "sdsc");

    case 2: /* capacity：CSD 推出的块数（512 B/块） */
        if (self->present == 0U) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        return fml_vfs_util_u32(buf, cap,
                                bsl_sd_handle_blocks(self->bsl));

    case 3: /* rca：CMD3 拿到的相对地址，非 0 才说明进了数据传输态 */
        if (self->present == 0U) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        return fml_vfs_util_u32(buf, cap, bsl_sd_handle_rca(self->bsl));

    case 4: { /* block0：第 0 块前 16 字节，十六进制；读失败回 error */
        uint8_t *block = s_sd_block;
        char hexbuf[2 * 16 + 1];
        static const char hex[] = "0123456789abcdef";
        unsigned i;

        if (self->present == 0U) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (bsl_sd_handle_read_block(self->bsl, 0U, block,
                                     SD_BLOCK_BUF_BYTES) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "error");
        }
        for (i = 0U; i < 16U; i++) {
            hexbuf[i * 2U] = hex[(block[i] >> 4) & 0xFU];
            hexbuf[i * 2U + 1U] = hex[block[i] & 0xFU];
        }
        hexbuf[sizeof(hexbuf) - 1U] = '\0';
        return fml_vfs_util_text(buf, cap, hexbuf);
    }

    case 5: /* selftest：读第 0 块并验 0xAA55（VFS 路径不打日志：
             * 打日志要走 log 子系统的格式化与锁，栈上与时机上都不合适） */
        return fml_vfs_util_u32(buf, cap, (uint32_t)sd_check_aa55(0));

    case 6: /* lba：当前块号（写它来选块，任意块都能读） */
        return fml_vfs_util_u32(buf, cap, self->cur_lba);

    case 7: { /* block：当前块的 16 字节前导，hex */
        uint8_t *block = s_sd_block;
        char hexbuf[2 * 16 + 1];
        static const char hex[] = "0123456789abcdef";
        unsigned i;

        if (self->present == 0U) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (self->cur_lba >= bsl_sd_handle_blocks(self->bsl)) {
            return fml_vfs_util_text(buf, cap, "eof");
        }
        if (bsl_sd_handle_read_block(self->bsl, self->cur_lba, block,
                                     SD_BLOCK_BUF_BYTES) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "error");
        }
        for (i = 0U; i < 16U; i++) {
            hexbuf[i * 2U] = hex[(block[i] >> 4) & 0xFU];
            hexbuf[i * 2U + 1U] = hex[block[i] & 0xFU];
        }
        hexbuf[sizeof(hexbuf) - 1U] = '\0';
        return fml_vfs_util_text(buf, cap, hexbuf);
    }

    default:
        return -1;
    }
}

/* 写路径只有一处：echo 1 < /dev/sd/lba，把"当前块"挪到任意 LBA。
 * 这是"任意块读"的入口——没有它，卡上只有第 0 块能看。 */
static int fml_sd_vfs_write(void *ctx, int arg, const char *value)
{
    fml_sd_handle_t self = (fml_sd_handle_t)ctx;
    uint32_t lba = 0U;

    if (self == 0 || value == 0 || arg != 6) {
        return -1;
    }
    if (fml_sd_dev_probe(self) != (int)BSL_OK) {
        return -1;
    }
    if (fml_vfs_util_parse_u32(value, &lba) != 0) {
        return -1;
    }
    if (lba >= bsl_sd_handle_blocks(self->bsl)) {
        return -1;
    }
    self->cur_lba = lba;
    return 0;
}

static const fml_vfs_node_t s_fml_sd_vfs_nodes[] = {
    {"/dev/sd/state", "r", "present | absent:reason",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 0, 68},
    {"/dev/sd/card", "r", "sdhc | sdsc | none",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 1, 69},
    {"/dev/sd/capacity", "r", "blocks of 512 B (0 = no card)",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 2, 70},
    {"/dev/sd/rca", "r", "relative card address (0 = no card)",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 3, 71},
    {"/dev/sd/block0", "r", "first 16 bytes of block 0, hex",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 4, 72},
    {"/dev/sd/selftest", "r", "1 = block0 read ok and 0xAA55 at 510",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 5, 73},
    {"/dev/sd/lba", "rw", "current block (write to seek)",
     fml_sd_vfs_read, fml_sd_vfs_write, &s_fml_sd_dev, 6, 73},
    {"/dev/sd/block", "r", "first 16 bytes of current block, hex",
     fml_sd_vfs_read, 0, &s_fml_sd_dev, 7, 74},
};

static void __attribute__((constructor)) fml_sd_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_sd_vfs_nodes) /
                               sizeof(s_fml_sd_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_sd_vfs_nodes[i]);
    }
}

static int fml_sd_node_init(void *data)
{
    (void)data;
    (void)fml_sd_selftest();
    return 0;
}

static fml_node_t s_fml_sd_node = {
    "sd",
    &s_fml_sd_dev,
    fml_sd_node_init,
    0,
};

static void __attribute__((constructor)) fml_sd_register_node_ctor(void)
{
    fml_sd_register_node();
}

fml_sd_handle_t fml_sd_open(void)
{
    const fml_node_t *node;

    fml_sd_register_node();
    node = fml_core_find_node("sd");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_sd_handle_t)node->data;
}

void fml_sd_register_node(void)
{
    (void)fml_core_register_node(&s_fml_sd_node);
}

/* 读第 0 块并验尾签。verbose=1 由 boot 时的节点初始化调用（可以打日志），
 * verbose=0 由 VFS 节点 read 调用（只回结果）。分级的原因：日志格式化会吃
 * shell 栈，而 read 本身已经在这个栈上。 */
static int sd_check_aa55(int verbose)
{
    fml_sd_handle_t self = fml_sd_open();
    int rc;

    rc = fml_sd_dev_probe(self);
    if (rc == (int)BSL_ERR_SD_NO_CARD) {
        if (verbose != 0) {
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM,
                             "no card inserted");
        }
        g_bsl_last_error = BSL_OK;
        return 0;
    }
    if (rc != (int)BSL_OK) {
        if (verbose != 0) {
            fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM,
                             "card probe failed");
        }
        return 0;
    }
    if (bsl_sd_handle_read_block(self->bsl, 0U, s_sd_block,
                                 SD_BLOCK_BUF_BYTES) != (int)BSL_OK) {
        if (verbose != 0) {
            fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_COMM,
                             "block0 read failed");
        }
        return 0;
    }
    if (s_sd_block[510] != 0x55U || s_sd_block[511] != 0xAAU) {
        if (verbose != 0) {
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM,
                             "block0 read ok, no 0xaa55");
        }
        return 0;
    }
    if (verbose != 0) {
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_COMM,
                         "block0 read ok, 0xaa55");
    }
    return 1;
}

/* 自检：读第 0 块，验尾签 0xAA55。MBR/GPT 都会带这个尾签；未分区或
 * 全 0xFF 的空卡读得出来但没有尾签——那种情况报 0，因为"读通"与
 * "卡上有结构化数据"是两件事，混在一起会让空卡看起来像坏卡。 */
int fml_sd_selftest(void)
{
    return sd_check_aa55(1);
}
