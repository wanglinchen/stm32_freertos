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

/*
 * 节点 = 一个功能实体 + 一个可选的自初始化钩子。
 *
 * 为什么要 init 钩子：main() 早先按固定次序逐个调 fml_tpad_selftest() /
 * fml_eeprom_selftest()，于是"关掉一个模块"必须同时改 main —— 调用点就是
 * 悬空引用的源头，裁剪粒度被迫停在"整块功能栈"。钩子把这件事倒过来：模块
 * 自己在构造函数里登记"我怎么初始化我"，fml_core_init() 按注册顺序走一遍链表
 * 就完事，main 里不再出现任何具体模块的名字。删掉一个 fml_*.c + 把它的
 * CONFIG 开关关掉，调用方无需改动（见 FEATURE_MODULES）。
 *
 * 约束：钩子只能做"模块自己的初始化"（拿句柄 + 配硬件 + 自检），不得依赖
 * 其它功能节点已完成初始化——注册顺序由链接顺序决定，跨模块依赖在这里不可靠。
 * 初始化失败由模块自己打日志；钩子返回值只用于让 fml_core_init 记账，
 * 不改变 g_boot_stage（可选模块缺失不该让整机判成启动失败）。
 */
typedef struct fml_node {
    const char *name;
    void *data;
    int (*init)(void *data);
    struct fml_node *next;
} fml_node_t;

/* 注册/查表；注册返回 0=成功，1=空指针/重名/节点已在链表里。 */
int fml_core_register_node(fml_node_t *node);
const fml_node_t *fml_core_find_node(const char *name);

/* 核心实体注册入口；由 fml_core.c 的构造函数调用。 */
void fml_core_register_self(void);

/* 核心入口：找到 "core" 节点并执行核心初始化实体，随后遍历链表跑各节点的
 * init 钩子（tpad / eeprom / beep 靠它自初始化，main 不必点名）。 */
int fml_core_init(void);

/* 只跑节点钩子，不碰 core 实体：供需要"分两步初始化"的场景与宿主机用例使用。
 * 返回失败节点数（失败由节点自己打日志，不影响启动判定）。 */
int fml_core_init_nodes(void);

#endif
