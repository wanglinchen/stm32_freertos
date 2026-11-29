#ifndef BSL_CORE_H
#define BSL_CORE_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * bsl 核心节点链表 + 板级句柄。
 *
 * 节点用静态侵入式单链表保存：每个设备模块提供一个 static bsl_node_t，
 * 节点自带 next；bsl_core_register_node() 只改链表指针，不 malloc。
 * bsl_led.c 等具体模块在自己的构造函数里调用注册接口，核心不再维护硬编码
 * bind 列表，后续新增设备只要在自己的源文件里注册即可。
 *
 * 当前节点：
 *   - "core"：HAL_Init + DTB 校验，句柄 bsl_core_handle_t；
 *   - "led" ：TIM5 PWM，句柄 bsl_led_handle_t（见 bsl_led.h）。
 */

typedef struct bsl_node {
    const char *name;
    const void *ops;
    void *data;
    struct bsl_node *next;
} bsl_node_t;

typedef struct {
    int (*init)(void);                    /* HAL_Init；0 = 成功，1 = 失败 */
    bsl_err_t (*peripheral_init)(void);   /* DTB 头部校验；BSL_OK / BSL_ERR_INVAL */
} bsl_core_ops_t;

/* 注册/查表；注册返回 0=成功，1=空指针/重名/节点已在链表里。 */
int bsl_core_register_node(bsl_node_t *node);
const bsl_node_t *bsl_core_find_node(const char *name);

/* 核心句柄（板级实体）：HAL_Init + DTB 校验。 */
struct bsl_core_dev;
typedef const struct bsl_core_dev *bsl_core_handle_t;

bsl_core_handle_t bsl_core_open(void);
int bsl_core_handle_init(bsl_core_handle_t self);
bsl_err_t bsl_core_handle_peripheral_init(bsl_core_handle_t self);

/* 核心入口：等价于 core 句柄的 init / peripheral_init。 */
int bsl_core_init(void);
bsl_err_t bsl_core_peripheral_init(void);

/* 最近一次 bsl 初始化/外设初始化的细分错误码；成功时清 BSL_OK。
 * fml/main 的启动阶段只保留 3/4，现场读这个变量才能区分 FDT magic/结构/
 * 字符串块与 LED 节点/GPIO 失败。 */
extern volatile bsl_err_t g_bsl_last_error;

#endif
