/* fml 核心节点链表 + 核心初始化实体：fml_core.c
 *
 * 公共接口只维护一条静态侵入式节点链表；core 节点由本文件注册，led 等功能
 * 节点由各自的 fml_*.c 在构造函数里注册。fml_core_init() 从链表里取 "core"
 * 节点，缓存 bsl core 句柄（板级实体）后完成 HAL_Init + DTB 校验。
 */

#include "fml_core.h"
#include "fml_vfs.h"
#include "fml_log.h"

#include "bsl_core.h"
#include "bsl_clock.h"
#include "bsl_dts.h"
#include "bsl_nand.h"
#include "bsl_wifi.h"

#include "fml_vfs_util.h"

/* 与 osl_boot.h 的 g_boot_stage 口径一致，供 apl/main 原样落盘。 */
#define FML_CORE_STAGE_BSL        1
#define FML_CORE_STAGE_CLOCK      2
#define FML_CORE_STAGE_PERIPHERAL 3
#define FML_CORE_STAGE_VFS        6

struct fml_core_dev {
    bsl_core_handle_t bsl;
};

static fml_node_t *s_node_head;
static fml_node_t *s_node_tail;

static struct fml_core_dev s_fml_core_dev;

static int fml_name_eq(const char *a, const char *b)
{
    if (a == 0 || b == 0) {
        return 0;
    }
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (*a == '\0') && (*b == '\0');
}

int fml_core_register_node(fml_node_t *node)
{
    const fml_node_t *p;

    if (node == 0 || node->name == 0 || node->data == 0) {
        return 1;
    }
    for (p = s_node_head; p != 0; p = p->next) {
        if (p == node || fml_name_eq(p->name, node->name)) {
            return 1;
        }
    }
    node->next = 0;
    if (s_node_tail == 0) {
        s_node_head = node;
    } else {
        s_node_tail->next = node;
    }
    s_node_tail = node;
    return 0;
}

const fml_node_t *fml_core_find_node(const char *name)
{
    const fml_node_t *p;

    if (name == 0) {
        return 0;
    }
    for (p = s_node_head; p != 0; p = p->next) {
        if (fml_name_eq(p->name, name)) {
            return p;
        }
    }
    return 0;
}

static int fml_core_dev_init(struct fml_core_dev *self)
{
    bsl_err_t crc;

    if (self == 0) {
        return FML_CORE_STAGE_BSL;
    }
    if (self->bsl == 0) {
        self->bsl = bsl_core_open();
    }
    if (self->bsl == 0) {
        return FML_CORE_STAGE_BSL;
    }
    /* 时钟闸门必须在 HAL_Init 之前：HAL_Init 内部就用 HSE_VALUE 算 PLL 并切换
     * 时钟，算完再比只能判"已经跑错了"。DTB 解析不需要外设，这一步在 16 MHz
     * HSI 下就能做。返回码分两类：
     *   CLOCK_HSE / CLOCK_LSE —— 两份事实互相矛盾，记 2 并 panic；
     *   其余（DTB 自身坏 / clocks 节点缺失）—— 与 DTB 校验同口径，记 3。 */
    crc = bsl_clock_check();
    if (crc != BSL_OK) {
        if (crc == BSL_ERR_CLOCK_HSE || crc == BSL_ERR_CLOCK_LSE) {
            return FML_CORE_STAGE_CLOCK;
        }
        return FML_CORE_STAGE_PERIPHERAL;
    }
    if (bsl_core_handle_init(self->bsl) != 0) {
        return FML_CORE_STAGE_BSL;
    }
    if (bsl_core_handle_peripheral_init(self->bsl) != BSL_OK) {
        return FML_CORE_STAGE_PERIPHERAL;
    }
    return 0;
}

static fml_node_t s_fml_core_node = {
    "core",
    &s_fml_core_dev,
    0,
    0,
};

void fml_core_register_self(void)
{
    (void)fml_core_register_node(&s_fml_core_node);
}

static void __attribute__((constructor)) fml_core_register_self_ctor(void)
{
    fml_core_register_self();
}

int fml_core_init(void)
{
    const fml_node_t *node;
    int rc;

    fml_core_register_self();
    node = fml_core_find_node("core");
    if (node == 0 || node->data == 0) {
        return 1;
    }
    rc = fml_core_dev_init((struct fml_core_dev *)node->data);
    if (rc != 0) {
        return rc;
    }
    /* WiFi（AP6181/BCM43362，SDIO）的枚举必须排在节点自初始化之前：
     * 它最后会 CMD0 把总线还给 idle，跑在 SD 卡之后会把已经选中的卡弹回 idle，
     * /dev/sd 立刻断。节点 disabled 是工程决定，探测只读命令，结论进 logcat。 */
    {
        bsl_wifi_info_t wi;
        char wt[168];

        if (bsl_wifi_probe(&wi) == 0) {
            bsl_wifi_text(&wi, wt, sizeof(wt));
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_CORE, wt);
            bsl_wifi_text_cc(&wi, wt, sizeof(wt));
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_CORE, wt);
            bsl_wifi_text_erom(&wi, wt, sizeof(wt));
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_CORE, wt);
            bsl_wifi_text_erom2(&wi, wt, sizeof(wt));
            fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_CORE, wt);
        }
    }
    /* 其余节点按注册顺序自初始化：main 不再点名任何具体模块，
     * 关掉一个模块（.c 不编）就只剩"它没来登记"这一个后果。 */
    (void)fml_core_init_nodes();
    /* 板级预留节点点名放在这里（所有驱动都打过日志之后）：DTS 里按拍板挂着
     * status="disabled" 的器件（nand/wifi/lcd/camera/mag）最后统一报一行，
     * 保证 logcat 环形缓冲里它还活着。纯读 DTB，不影响启动成败。 */
    if (bsl_dts_reserved_check() != 0U) {
        fml_log_mod_puts(FML_LOG_LEVEL_INFO, FML_LOG_SUB_CORE,
                         "reserved(disabled): nand wifi lcd camera mag");
    }
    /* NAND：节点 disabled 时 probe 只读 DTB 立刻返回，不碰 FMC（碰了会打断
     * SDRAM 的同一组 DQ）。这里留一次调用是为了驱动符号不被 gc 掉，将来改
     * 成 okay 才真正走寄存器路径。 */
    (void)bsl_nand_selftest(0, 0);
    /* 所有 /dev 节点都在构造函数里注册，走到这里已经注册完。注册失败意味着
     * 有设备不会出现在 ls /dev 里；把这件事抬到 g_boot_stage=6，别让它只表现
     * 为“少一行输出”。 */
    if (fml_vfs_register_errors() != 0U) {
        return FML_CORE_STAGE_VFS;
    }
    return 0;
}

int fml_core_init_nodes(void)
{
    const fml_node_t *node;
    int failed = 0;

    for (node = s_node_head; node != 0; node = node->next) {
        if (node->init == 0) {
            continue;   /* core 已在 fml_core_init 里显式跑过；led/key 由 apl 任务初始化 */
        }
        if (node->init(node->data) != 0) {
            failed++;
        }
    }
    return failed;
}
/* ---- /dev/board VFS 节点：板级身份由 core 模块负责 ---- */

static int fml_core_vfs_read_board(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    return fml_vfs_util_text(buf,
                             cap,
                             "WYF429-Challenger-V2 / STM32F429IGT6");
}

static const fml_vfs_node_t s_fml_core_vfs_board_node = {
    "/dev/board/state", "r", "board id",
    fml_core_vfs_read_board, 0,
    0, 0, 7,
};

static void __attribute__((constructor)) fml_core_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_core_vfs_board_node);
}


