/* 板卡 SN 与它的 VFS 节点：fml_sn.c
 *
 * 规则（唯一、重启与重刷都不变、不占 Flash、不依赖 EEPROM 在位）：
 *
 *     SN = "F429-" + hex8(UID[0]) + hex8(UID[1])
 *
 * 共 21 字符，大写。取的是 UID 里真正带区分度的两个字：
 *   - UID[0] 低位是芯片在晶圆上的 X、高位是 Y（本例 0x0048003C → X=60、Y=72）；
 *   - UID[1] 低位是晶圆号、高位是批次号（ASCII 编码，如 0x31335101 → 批次 "13Q"、晶圆 1）。
 * 批次 + 晶圆 + 位置合起来就是"哪一片"，比只取 UID[2]（编码信息，同批多片可能相同）
 * 稳。ST 保证 96 位整体唯一，这里取其中 64 位的区分字段。
 *
 * 为什么不是"上电随机生成一个写进 EEPROM"：那要多一条写路径、一个掉电窗口，
 * 还要处理 EEPROM 不在位的板子（本板 24C02 是可选件）。UID 是芯片固化值，
 * 读一次就有，天然满足"唯一"和"重启不变"，掉电、刷机都不会把它弄丢。
 *
 * 节点 /dev/sn/state 只读；shell 的提示符把同一个字符串放在 ':' 前面
 * （见 fml_shell.c 的 shell_prompt），一眼能看出手里是哪块板。
 */

#include "fml_sn.h"
#include "fml_vfs.h"

#include "bsl_uid.h"

#include "fml_vfs_util.h"

#include <stdint.h>

static char s_fml_sn_text[FML_SN_LEN];

static void sn_put_hex(char *out, uint32_t value, unsigned digits)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned i;

    for (i = digits; i > 0U; i--) {
        out[i - 1U] = hex[value & 0xFU];
        value >>= 4;
    }
}

static void sn_build(void)
{
    uint32_t words[3];

    bsl_uid_read(words);
    s_fml_sn_text[0] = 'F';
    s_fml_sn_text[1] = '4';
    s_fml_sn_text[2] = '2';
    s_fml_sn_text[3] = '9';
    s_fml_sn_text[4] = '-';
    sn_put_hex(&s_fml_sn_text[5], words[0], 8U);
    sn_put_hex(&s_fml_sn_text[13], words[1], 8U);
    s_fml_sn_text[21] = '\0';
}

const char *fml_sn_text(void)
{
    if (s_fml_sn_text[0] == '\0') {
        sn_build();
    }
    return s_fml_sn_text;
}

/* ---- /dev/sn VFS 节点 ---- */

static int sn_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    return fml_vfs_util_text(buf, cap, fml_sn_text());
}

static const fml_vfs_node_t s_fml_sn_node = {
    "/dev/sn/state", "r", "board serial (from chip UID)",
    sn_vfs_read, 0,
    0, 0, 19,
};

static void __attribute__((constructor)) fml_sn_register_ctor(void)
{
    (void)sn_build();
    (void)fml_vfs_register(&s_fml_sn_node);
}