/* bsl 核心节点链表与板级实体句柄：bsl_core.c
 * 目标板：野火 F429 挑战者 V2。
 *
 * 公共接口只维护一条静态侵入式节点链表：core 节点（板级实体）由本文件注册，
 * led 等设备节点由各自的 bsl_*.c 在构造函数里注册；不 malloc、不维护硬编码 bind。
 */

#include "bsl_core.h"

#include "bsl_clock.h"
#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

struct bsl_core_dev {
    uint8_t present; /* 不透明句柄的占位字段；状态仍在文件级单实例里。 */
};

static bsl_node_t *s_node_head;
static bsl_node_t *s_node_tail;

/*
 * 现场错误码：**只记录失败**，成功路径一律不写。
 *
 * 以前每条成功返回都写一次 BSL_OK，而按键 10 ms 轮询一次 —— 于是任何真实
 * 错误码只活到下一次成功调用为止，调试器连上来几乎只能读到 0，这个变量等于
 * 白设。现在它表示“上电以来最近一次失败码”，成功不会把它洗掉；要清零只有
 * 复位。bsp 各模块的失败分支照旧写它，不许在成功分支写 BSL_OK。
 */
volatile bsl_err_t g_bsl_last_error __attribute__((aligned(4)));

static int bsl_name_eq(const char *a, const char *b)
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

int bsl_core_register_node(bsl_node_t *node)
{
    const bsl_node_t *p;

    if (node == 0 || node->name == 0 || node->data == 0) {
        return 1;
    }
    for (p = s_node_head; p != 0; p = p->next) {
        if (p == node || bsl_name_eq(p->name, node->name)) {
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

const bsl_node_t *bsl_core_find_node(const char *name)
{
    const bsl_node_t *p;

    if (name == 0) {
        return 0;
    }
    for (p = s_node_head; p != 0; p = p->next) {
        if (bsl_name_eq(p->name, name)) {
            return p;
        }
    }
    return 0;
}

static int bsl_core_dev_init(void)
{
    if (HAL_Init() != HAL_OK) {
        return 1;
    }
    return 0;
}

static bsl_err_t bsl_core_dev_peripheral_init(void)
{
    int rc;
    bsl_err_t crc;

    /* 当前没有设备注册表/驱动层，板级外设初始化只剩内嵌 DTB 的可用性校验。
     * DTB 是后续所有设备事实的入口：头部校验失败不能当成成功返回，否则后面
     * 每个消费者都会在“表里查不到节点”时给出互不相干的错误。 */
    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }
    /* 时钟事实是 DTB 与 HAL 编译期常量唯一的重叠处，也是唯一会“各自都对、
     * 合起来跑错”的地方：核对不上就返回细分错误码，让上层拒绝启动。
     * 真正的拦截点在 fml_core 的 HAL_Init 之前（本函数在 HAL_Init 之后），
     * 这里保留一次是为了让直接调用 core 句柄的路径也拿到同一条契约。 */
    crc = bsl_clock_check();
    if (crc != BSL_OK) {
        g_bsl_last_error = crc;
        return crc;
    }
    return BSL_OK;
}

static struct bsl_core_dev s_bsl_core_dev = {
    0U,
};

static bsl_node_t s_bsl_core_node = {
    "core",
    &s_bsl_core_dev,
    0,
};

static void __attribute__((constructor)) bsl_core_register_self(void)
{
    (void)bsl_core_register_node(&s_bsl_core_node);
}

bsl_core_handle_t bsl_core_open(void)
{
    const bsl_node_t *node;

    (void)bsl_core_register_node(&s_bsl_core_node);
    node = bsl_core_find_node("core");
    if (node == 0 || node->data == 0) {
        return 0;
    }
    return (bsl_core_handle_t)node->data;
}

int bsl_core_handle_init(bsl_core_handle_t self)
{
    int rc;

    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return 1;
    }
    rc = bsl_core_dev_init();
    g_bsl_last_error = (rc == 0) ? BSL_OK : BSL_ERR_IO;
    return rc;
}

bsl_err_t bsl_core_handle_peripheral_init(bsl_core_handle_t self)
{
    bsl_err_t rc;

    if (self == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    rc = bsl_core_dev_peripheral_init();
    g_bsl_last_error = rc;
    return rc;
}

int bsl_core_init(void)
{
    return bsl_core_handle_init(bsl_core_open());
}

bsl_err_t bsl_core_peripheral_init(void)
{
    return bsl_core_handle_peripheral_init(bsl_core_open());
}

