/* bsl 核心节点链表与板级实体句柄：bsl_core.c
 * 目标板：野火 F429 挑战者 V2。
 *
 * 公共接口只维护一条静态侵入式节点链表：core 节点（板级实体）由本文件注册，
 * led 等设备节点由各自的 bsl_*.c 在构造函数里注册；不 malloc、不维护硬编码 bind。
 */

#include "bsl_core.h"

#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#include <stdint.h>

struct bsl_core_dev {
    const bsl_core_ops_t *ops;
};

static bsl_node_t *s_node_head;
static bsl_node_t *s_node_tail;

volatile bsl_err_t g_bsl_last_error;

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

    if (node == 0 || node->name == 0 || node->ops == 0) {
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

    /* 当前没有设备注册表/驱动层，板级外设初始化只剩内嵌 DTB 的可用性校验。
     * DTB 是后续所有设备事实的入口：头部校验失败不能当成成功返回，否则后面
     * 每个消费者都会在“表里查不到节点”时给出互不相干的错误。 */
    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }
    g_bsl_last_error = BSL_OK;
    return BSL_OK;
}

static const bsl_core_ops_t s_bsl_core_ops = {
    bsl_core_dev_init,
    bsl_core_dev_peripheral_init,
};

static struct bsl_core_dev s_bsl_core_dev = {
    &s_bsl_core_ops,
};

static bsl_node_t s_bsl_core_node = {
    "core",
    &s_bsl_core_ops,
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

    if (self == 0 || self->ops == 0 || self->ops->init == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return 1;
    }
    rc = self->ops->init();
    g_bsl_last_error = (rc == 0) ? BSL_OK : BSL_ERR_IO;
    return rc;
}

bsl_err_t bsl_core_handle_peripheral_init(bsl_core_handle_t self)
{
    bsl_err_t rc;

    if (self == 0 || self->ops == 0 || self->ops->peripheral_init == 0) {
        g_bsl_last_error = BSL_ERR_INVAL;
        return BSL_ERR_INVAL;
    }
    rc = self->ops->peripheral_init();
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
