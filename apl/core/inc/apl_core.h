#ifndef APL_CORE_H
#define APL_CORE_H

#include <stdint.h>

/*
 * 应用层核心节点链表 + 核心初始化（实现在 apl/core/src/apl_core.c）。
 *
 * 任务节点用静态侵入式单链表保存：每个 app 模块提供一个 static apl_task_t，
 * 节点自带 next；apl_core_register_task() 只改链表指针，不 malloc。
 * 各模块在自己的构造函数里登记任务，apl_core_start_tasks() 只遍历链表创建任务，
 * 不再维护硬编码任务列表。
 *
 * 入口在另一处：`apl/main/src/main.c` 只负责按顺序点火（启动阶段码、banner、
 * 建任务、起调度器），链表本身留在本目录。入口与链表分属两个目录后，
 * 两边的关注点各归各位，谁都不必为了看另一半而翻整个文件。
 *
 * 返回值：
 *   apl_core_init()          0=成功；1=HAL_Init 失败；3=DTB 头部校验失败。
 *   apl_core_register_task() 0=已登记；1=空指针/重复/节点已在链表里。
 *   apl_core_start_tasks()   0=所有已登记任务都创建成功；
 *                            1=没有登记任务，或任一任务创建失败。
 */

typedef struct apl_task {
    const char *name;                 /* FreeRTOS 任务名 */
    void (*entry)(void *arg);         /* 任务入口；内部调 fml_led_handle_init/set_level 等 */
    uint32_t stack_words;             /* 静态栈字数，须在 [min, default] */
    unsigned priority;                /* 0..configMAX_PRIORITIES-1 */
    struct apl_task *next;
} apl_task_t;

int apl_core_register_task(apl_task_t *task);
int apl_core_init(void);
int apl_core_start_tasks(void);

/* 各 app 模块由自己的构造函数调用；保留公开符号用于兼容和显式重注册。 */
int apl_led_register_task(void);
int apl_key_register_task(void);

#endif