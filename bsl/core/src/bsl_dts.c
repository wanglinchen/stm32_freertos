/* DTS 预留节点扫描：bsl_dts.c
 *
 * 见 bsl_dts.h：把 DTS 里 status="disabled" 的顶层节点在启动日志里点名，
 * 让"为什么这颗器件没有驱动"印在现场日志里，而不是只躺在文档里。
 *
 * 清单只登记「有明确互斥关系或硬件缺失」的五类，不含 can / rs232 这类
 * 有驱动、只靠 status 切换的节点（它们由各自驱动自己读 status 并报 absent）。
 *
 * 体积说明：本工程 text 预算只余 ~300 B（Slot B 512 KB 里的 app 段），
 * 所以日志只给一行汇总（名字串 + 计数），不给每颗器件各一行。
 */

#include "bsl_dts.h"

#include "bsl_fdt.h"

#include <stdint.h>

typedef struct {
    const char *compatible; /* DTS compatible，必须与 fire_board.dtsi 一致 */
} bsl_dts_entry_t;

static const bsl_dts_entry_t s_reserved[] = {
    {"micron,w29n01"},        /* nand：与 sdram 共用 fmc 总线，sdram 胜 */
    {"brcm,bcm43362"},        /* wifi：无固件 + sdio/shell 冲突 */
    {"brd,ltdc-rgb"},         /* lcd：面板型号未知 + pc7/pb8/pb9 被占 */
    {"brd,dcmi"},             /* camera：无模组 + ph10/11/12 是 rgb 灯 */
    {"honeywell,hmc5883l"},   /* mag：0x1e 在本板是 ap3216c */
};

unsigned bsl_dts_reserved_check(void)
{
    unsigned i;
    unsigned found = 0U;

    if (bsl_fdt_init() != 0) {
        return 0U;
    }
    for (i = 0U; i < (unsigned)(sizeof(s_reserved) / sizeof(s_reserved[0])); i++) {
        if (bsl_fdt_find(s_reserved[i].compatible, 0U) != 0) {
            found++;
        }
    }
    return found;
}
