#ifndef OSL_PANIC_RECORD_H
#define OSL_PANIC_RECORD_H

#include <stdint.h>

#include "osl_health.h"

/*
 * 本文件只 include `<stdint.h>` 与 osl 自己的头：**不引 FreeRTOS.h**。
 * 记录结构里唯一的内核相关字段 `task` 存的是任务句柄的数值（原 TaskHandle_t
 * 就是 `struct tskTaskControlBlock *`，在 32 位 ARM 上与 uintptr_t 同宽同布局），
 * 换成本类型后：
 *   - 调试器 / capture.py 的布局解析完全不变（字段偏移一个字节都不动）；
 *   - 这份记录头将来若被 bsl 或 debug 工具引用，不会连带把整个内核头树拉进来。
 * 现在它只被 osl_panic_internal.h 与 osl_panic.c 包含，但"只在内部用"不该靠
 * 记忆维持 —— 让头本身不依赖内核才是硬约束。
 */

/* panic 记录里的任务名固定 16 B，**故意**不与 configMAX_TASK_NAME_LEN 耦合 */
#define PANIC_TASK_NAME_MAX 16U

typedef struct {
    uint32_t magic;
    uint32_t code;
    uintptr_t task;              /* 任务句柄数值；0 = 未知 */
    char task_name[PANIC_TASK_NAME_MAX];
    const char *assert_file;
    uint32_t assert_line;
    uint32_t fault_kind;
    uint32_t fault_cfsr;
    uint32_t fault_hfsr;
    uint32_t fault_mmfar;
    uint32_t fault_bfar;
    uint32_t fault_exc_return;
    uint32_t fault_frame_type;
    uint32_t unhandled_irq;
    uint32_t fault_sp;
    uint32_t fault_r0;
    uint32_t fault_r1;
    uint32_t fault_r2;
    uint32_t fault_r3;
    uint32_t fault_r12;
    uint32_t fault_lr;
    uint32_t fault_pc;
    uint32_t fault_xpsr;
    uint32_t seq;
    uint32_t reset_cause;
    uint32_t ipsr;
    uint32_t reset_csr;
    uint32_t wd_sync_fail;
    uint32_t heap_free_min;
    uint32_t stack_free_min[OSL_HEALTH_STACK_SLOTS];
    uint32_t stack_slot_err;
} osl_panic_record_t;

#define PANIC_MAGIC 0x50414E43UL /* "PANC" */

extern volatile osl_panic_record_t g_panic_record;
extern volatile char g_last_write[64];

/* 以下三个入口都由 osl_panic_record.c 实现，写的是 .noinit 里的记录本身。 */

/* 把一行定长摘要（"P<code> S<seq> <task_name>"）写进 g_last_write。 */
void osl_panic_record_note(uint32_t code, uint32_t seq,
                           const volatile char *task_name);

/* 把「故障族」字段整族清成无证据值（跨代际继承值不动）。 */
void osl_panic_record_clear_fault_scene(void);

/* 抄任务名进记录；limit 是调用方给的上限（通常 configMAX_TASK_NAME_LEN）。 */
void osl_panic_record_copy_task_name(const char *name, uint32_t limit);

#endif
