#ifndef FML_CORE_H
#define FML_CORE_H

#include <stdint.h>

/*
 * fml 核心节点链表 + 功能句柄。
 *
 * 节点用静态侵入式单链表保存：每个功能模块提供一个 static fml_node_t，
 * 节点自带 next；fml_core_register_node() 只改链表指针，不 malloc。
 * fml_led.c 等具体模块在自己的构造函数里注册，核心不再维护硬编码 bind
 * 列表，后续新增功能只要在自己的源文件里登记即可。
 *
 * 当前节点：
 *   - "core"：fml_core，核心初始化，缓存 bsl core 句柄（板级实体）；
 *   - "led" ：fml_led，缓存 bsl_led 句柄（见 fml_led.h）。
 *
 * fml_core_init() 只跑核心节点；LED 等具体功能由 apl 任务拿句柄后初始化。
 * 返回值与 g_boot_stage 对齐：
 *   0 = 成功
 *   1 = HAL_Init 失败
 *   3 = DTB 头部校验失败
 */

typedef struct fml_node {
    const char *name;
    const void *ops;
    void *data;
    struct fml_node *next;
} fml_node_t;

struct fml_core_dev;
typedef struct {
    int (*init)(struct fml_core_dev *self);
} fml_core_ops_t;

/* 注册/查表；注册返回 0=成功，1=空指针/重名/节点已在链表里。 */
int fml_core_register_node(fml_node_t *node);
const fml_node_t *fml_core_find_node(const char *name);

/* 核心实体注册入口；由 fml_core.c 的构造函数调用。 */
void fml_core_register_self(void);

/* 核心入口：找到 "core" 节点并执行其 init。 */
int fml_core_init(void);

#endif
