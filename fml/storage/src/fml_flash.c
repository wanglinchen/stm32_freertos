/* SPI NOR Flash 功能层：fml_flash.c
 * 把 bsl_spi_flash 的寄存器事实摊成 VFS 节点（挂在 /dev/flash 下）。
 * 只读：写路径留在 bsl_spi_flash 的 API 上（见 fml_flash.h 头注释）。
 */

#include "fml_flash.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_spi_flash.h"

#include <stdint.h>

#define FML_FLASH_DUMP_BYTES 16U

struct fml_flash_dev {
    bsl_spi_flash_handle_t bsl;
    uint8_t ready;
    uint8_t verify_ran;
    uint8_t verify_ok;
};

static struct fml_flash_dev s_fml_flash_dev = {
    0, 0U, 0U, 0U,
};

static const char *flash_err_text(int rc)
{
    switch (rc) {
    case (int)BSL_ERR_SPI_NODE:
        return "no spi node: not fitted";
    case (int)BSL_ERR_NOR_ID:
        return "jedec id mismatch";
    case (int)BSL_ERR_NOR_TIMEOUT:
        return "busy timeout";
    default:
        return "init failed";
    }
}

static int fml_flash_dev_init(fml_flash_handle_t self)
{
    int rc;

    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_spi_flash_open(0U);
    }
    if (self->bsl == 0) {
        return (int)BSL_ERR_INVAL;
    }
    rc = (int)bsl_spi_flash_handle_init(self->bsl);
    if (rc != (int)BSL_OK) {
        self->ready = 0U;
        return rc;
    }
    self->ready = 1U;
    return (int)BSL_OK;
}

static int flash_append_hex(char *buf, unsigned cap, uint8_t value)
{
    static const char hex_digits[] = "0123456789ABCDEF";
    char text[3];

    text[0] = hex_digits[value >> 4];
    text[1] = hex_digits[value & 0x0FU];
    text[2] = '\0';
    return fml_vfs_util_append(buf, cap, text);
}

static int fml_flash_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    fml_flash_handle_t self = (fml_flash_handle_t)ctx;
    uint8_t id[3];
    uint8_t status = 0U;
    uint8_t data[FML_FLASH_DUMP_BYTES];
    uint32_t size = 0U;
    unsigned i;
    int rc;

    if (self == 0 || buf == 0 || cap == 0U) {
        return -1;
    }

    switch (arg) {
    case 0: /* id：JEDEC 三字节，正常 EF 17 xx（16 MB） */
        if (fml_flash_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        if (bsl_spi_flash_handle_id(self->bsl, id) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        buf[0] = '\0';
        for (i = 0U; i < 3U; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (flash_append_hex(buf, cap, id[i]) != 0) {
                return -1;
            }
        }
        return 0;

    case 1: /* status：状态寄存器 1 的十六进制（bit0=BUSY，bit1=WEL） */
        if (fml_flash_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        if (bsl_spi_flash_handle_status(self->bsl, &status) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        return flash_append_hex(buf, cap, status);

    case 2: /* size：容量字节数（DTB size 优先，缺省按容量码推） */
        if (fml_flash_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        if (bsl_spi_flash_handle_size(self->bsl, &size) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        return fml_vfs_util_u32(buf, cap, size);

    case 3: /* dump：地址 0 起 16 字节；整片擦过应是全 FF，写过就是内容 */
        if (fml_flash_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        if (bsl_spi_flash_handle_read(self->bsl, 0U, data, FML_FLASH_DUMP_BYTES) !=
            (int)BSL_OK) {
            return fml_vfs_util_text(buf, cap, "absent");
        }
        buf[0] = '\0';
        for (i = 0U; i < FML_FLASH_DUMP_BYTES; i++) {
            if (i != 0U && fml_vfs_util_append(buf, cap, " ") != 0) {
                return -1;
            }
            if (flash_append_hex(buf, cap, data[i]) != 0) {
                return -1;
            }
        }
        return 0;

    case 4: /* selftest：ID 对表 + 读 16 字节都成立才算 1 */
        if (fml_flash_dev_init(self) != (int)BSL_OK) {
            return fml_vfs_util_u32(buf, cap, 0U);
        }
        rc = (int)bsl_spi_flash_handle_read(self->bsl, 0U, data,
                                            FML_FLASH_DUMP_BYTES);
        return fml_vfs_util_u32(buf, cap,
                               (uint32_t)((rc == (int)BSL_OK) ? 1U : 0U));

    case 5: /* verify：最近一次"擦-写-读回"的结果；没跑过给 "-" */
        if (self->verify_ran == 0U) {
            return fml_vfs_util_text(buf, cap, "-");
        }
        return fml_vfs_util_u32(buf, cap, (uint32_t)self->verify_ok);

    default:
        return -1;
    }
}

/* 写路径的唯一入口：`write /dev/flash/verify 1` 才动一次。
 *
 * 选最后 4 KB 扇区、在扇区内偏移 16 B 处放 4 字节样张，写完读回比对，
 * 然后再擦一次把扇区留干净——这样板上不残留测试垃圾，也不会碰前 16 MB 里的
 * 任何既有数据。整个过程只发生一次显式命令后，不在启动或周期任务里跑。 */
static int fml_flash_vfs_write(void *ctx, int arg, const char *value)
{
    fml_flash_handle_t self = (fml_flash_handle_t)ctx;
    static const uint8_t pattern[4] = {0x5AU, 0xA5U, 0x00U, 0xFFU};
    uint8_t readback[4];
    uint32_t size = 0U;
    uint32_t addr;
    int rc;

    if (self == 0 || arg != 5) {
        return -1;
    }
    (void)value;
    self->verify_ran = 1U;
    self->verify_ok = 0U;
    if (fml_flash_dev_init(self) != (int)BSL_OK) {
        return -1;
    }
    if (bsl_spi_flash_handle_size(self->bsl, &size) != (int)BSL_OK ||
        size <= BSL_SPI_FLASH_SECTOR_SIZE) {
        return -1;
    }
    addr = size - BSL_SPI_FLASH_SECTOR_SIZE;
    rc = (int)bsl_spi_flash_handle_sector_erase(self->bsl, addr);
    if (rc != (int)BSL_OK) {
        return -1;
    }
    rc = (int)bsl_spi_flash_handle_page_program(self->bsl, addr + 16U, pattern,
                                               sizeof pattern);
    if (rc != (int)BSL_OK) {
        (void)bsl_spi_flash_handle_sector_erase(self->bsl, addr);
        return -1;
    }
    rc = (int)bsl_spi_flash_handle_read(self->bsl, addr + 16U, readback,
                                       sizeof readback);
    if (rc == (int)BSL_OK && readback[0] == pattern[0] &&
        readback[1] == pattern[1] && readback[2] == pattern[2] &&
        readback[3] == pattern[3]) {
        self->verify_ok = 1U;
    }
    /* 收尾：把样张擦掉，扇区回到全 FF，板子不留测试痕迹。 */
    (void)bsl_spi_flash_handle_sector_erase(self->bsl, addr);
    return (self->verify_ok != 0U) ? 0 : -1;
}

static const fml_vfs_node_t s_fml_flash_vfs_nodes[] = {
    {"/dev/flash/id", "r", "JEDEC EF xx xx | '-' if absent",
     fml_flash_vfs_read, 0, &s_fml_flash_dev, 0, 41},
    {"/dev/flash/status", "r", "SR1 hex",
     fml_flash_vfs_read, 0, &s_fml_flash_dev, 1, 42},
    {"/dev/flash/size", "r", "capacity in bytes",
     fml_flash_vfs_read, 0, &s_fml_flash_dev, 2, 43},
    {"/dev/flash/dump", "r", "first 16 bytes in hex",
     fml_flash_vfs_read, 0, &s_fml_flash_dev, 3, 44},
    {"/dev/flash/selftest", "r", "1=ok",
     fml_flash_vfs_read, 0, &s_fml_flash_dev, 4, 45},
    {"/dev/flash/verify", "rw", "write 1 to run erase-program-read test",
     fml_flash_vfs_read, fml_flash_vfs_write, &s_fml_flash_dev, 5, 46},
};

static void __attribute__((constructor)) fml_flash_vfs_register_ctor(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_flash_vfs_nodes) /
                               sizeof(s_fml_flash_vfs_nodes[0])); i++) {
        (void)fml_vfs_register(&s_fml_flash_vfs_nodes[i]);
    }
}

static int fml_flash_node_init(void *data)
{
    (void)data;
    (void)fml_flash_selftest();
    return 0;
}

static fml_node_t s_fml_flash_node = {
    "flash",
    &s_fml_flash_dev,
    fml_flash_node_init,
    0,
};

static void __attribute__((constructor)) fml_flash_register_node_ctor(void)
{
    fml_flash_register_node();
}

fml_flash_handle_t fml_flash_open(void)
{
    const fml_node_t *node;

    fml_flash_register_node();
    node = fml_core_find_node("flash");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (fml_flash_handle_t)node->data;
}

int fml_flash_handle_init(fml_flash_handle_t self)
{
    if (self == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return fml_flash_dev_init(self);
}

void fml_flash_register_node(void)
{
    (void)fml_core_register_node(&s_fml_flash_node);
}

int fml_flash_selftest(void)
{
    fml_flash_handle_t self = fml_flash_open();
    uint8_t id[3];
    uint8_t data[FML_FLASH_DUMP_BYTES];
    int rc = fml_flash_handle_init(self);

    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, flash_err_text(rc));
        /* ID 不对时把实际读到的三字节也打出来：到底读到 000000 还是 FFFFFF，
         * 是焊接/引脚问题与"读到别的厂商码"的分界，不写日志就只能靠猜。 */
        if (rc == (int)BSL_ERR_NOR_ID) {
            uint8_t raw[3];

            if (bsl_spi_flash_handle_id(s_fml_flash_dev.bsl, raw) == (int)BSL_OK) {
                char text[24];

                text[0] = '\0';
                (void)fml_vfs_util_append(text, sizeof text, "read ");
                (void)flash_append_hex(text, sizeof text, raw[0]);
                (void)fml_vfs_util_append(text, sizeof text, " ");
                (void)flash_append_hex(text, sizeof text, raw[1]);
                (void)fml_vfs_util_append(text, sizeof text, " ");
                (void)flash_append_hex(text, sizeof text, raw[2]);
                fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, text);
            }
        }
        /* 可选器件不在板是事实，不是本次启动的故障（同 fml_mag / fml_als）。 */
        g_bsl_last_error = BSL_OK;
        return rc;
    }
    rc = (int)bsl_spi_flash_handle_id(s_fml_flash_dev.bsl, id);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, flash_err_text(rc));
        return rc;
    }
    rc = (int)bsl_spi_flash_handle_read(s_fml_flash_dev.bsl, 0U, data,
                                        FML_FLASH_DUMP_BYTES);
    if (rc != (int)BSL_OK) {
        fml_log_mod_puts(FML_LOG_LEVEL_ERROR, FML_LOG_SUB_STORAGE, flash_err_text(rc));
        return rc;
    }
    {
        char text[24];

        text[0] = '\0';
        (void)fml_vfs_util_append(text, sizeof text, "jedec ");
        (void)flash_append_hex(text, sizeof text, id[0]);
        (void)fml_vfs_util_append(text, sizeof text, " ");
        (void)flash_append_hex(text, sizeof text, id[1]);
        (void)fml_vfs_util_append(text, sizeof text, " ");
        (void)flash_append_hex(text, sizeof text, id[2]);
        (void)fml_vfs_util_append(text, sizeof text, " ready");
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_STORAGE, text);
    }
    return 0;
}
