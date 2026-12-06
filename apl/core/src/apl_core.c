/* 应用层核心节点链表 + 核心初始化：apl_core.c
 *
 * 公共接口维护一条静态侵入式任务链表；apl_led.c / apl_key.c / apl_at.c /
 * apl_shell.c 在各自的构造函数里登记任务。apl_core_init() 触发 fml 核心
 * 初始化，入口 main 不直接碰 fml/bsl。所有注册都发生在调度器启动前，
 * 链表不需要并发保护。
 *
 * 第十八轮曾把这份实现并进 main.c（理由：链表只有入口一个使用者）；第十九轮
 * 还原成独立 TU —— 入口迁到 apl/main 后，apl_core.h 的实现在 core 里才有
 * 意义，且 `a *b` 这类链表代码与启动顺序混在一个文件里，读的人要在两种
 * 关注点之间来回跳。
 */

#include "apl_core.h"

#include "fml_core.h"

#include "osl_thread.h"

static apl_task_t *s_task_head;
static apl_task_t *s_task_tail;

static int apl_name_eq(const char *a, const char *b)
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

int apl_core_register_task(apl_task_t *task)
{
    const apl_task_t *p;

    if (task == 0 || task->name == 0 || task->entry == 0) {
        return 1;
    }
    for (p = s_task_head; p != 0; p = p->next) {
        /* 名字就是 FreeRTOS 里的 pxTaskGetName()，也是 g_panic_record.task_name
         * 的内容。允许同名不同入口，会让"栈溢出发生在哪个任务"在记录里无法
         * 区分（两个任务共用同一行名字），所以按名字去重，不看 entry。 */
        if (p == task || apl_name_eq(p->name, task->name)) {
            return 1;
        }
    }
    task->next = 0;
    if (s_task_tail == 0) {
        s_task_head = task;
    } else {
        s_task_tail->next = task;
    }
    s_task_tail = task;
    return 0;
}

int apl_core_init(void)
{
    return fml_core_init();
}

int apl_core_start_tasks(void)
{
    const apl_task_t *task;
    uint32_t failed = 0U;

    if (s_task_head == 0) {
        return 1;
    }
    for (task = s_task_head; task != 0; task = task->next) {
        if (task->entry == 0) {
            failed++;
            continue;
        }
        if (osl_thread_create(
                task->entry,
                task->name,
                task->stack_words,
                0,
                task->priority) != 0) {
            failed++;
        }
    }
    return (failed == 0U) ? 0 : 1;
}