/* 应用层入口：main.c
 * 启动链 main → apl_core_init → fml_core → bsl_core，四个 app 任务在调度器起来后各自就绪；
 * 失败只落 g_boot_stage（粘滞），不在这里直接 panic 除 HAL 失败与任务创建失败外的情形。
 *
 * 任务节点链表也在这个文件里：链表只有入口一个使用者，注册发生在调度器启动前，
 * 拆成独立 TU 只会多一个"谁先执行"的疑问（构造函数 vs main）。apl_core.h 只留
 * 类型与声明，实现在下面。
 */
#include "apl_core.h"

#include "fml_core.h"
#include "fml_log.h"
#include "fml_panic.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_thread.h"

int main(void)
{
    int rc;

    /* 冷上电 .noinit 初值随机；第一行先落一个明确的“启动未完成”哨兵，
     * 这样 HAL_Init 早期挂死/HardFault 时调试器读到的不是随机数。 */
    osl_boot_stage_note(OSL_BOOT_STAGE_EARLY);
    osl_health_init();

    /* 初始化链：main → apl_core → fml_core → bsl_core（板级实体 core 句柄）。
     * apl_core_init() 返回 1 / 3，main 把它原样写进 g_boot_stage：1 = HAL_Init 失败，
     * 3 = DTB 校验失败。
     * DTB 失败不 panic：单块 DTB 异常不应把整机拖进复位循环，但也不能静默吞掉——
     * g_boot_stage=3 与 g_bsl_last_error 已写进 RAM，调试器可直接读。 */
    rc = apl_core_init();
    if (rc == OSL_BOOT_STAGE_HAL) {
        osl_boot_stage_note(OSL_BOOT_STAGE_HAL);
        fml_panic(4U);
    }
    if (rc != 0) {
        osl_boot_stage_note((uint32_t)rc);
    }

    /* apl_core_init 成功后先标“app 任务进行中”。四个 app 任务（led/key/at/shell）
     * 在调度器启动后才跑，各自就绪后写 0 或自己的失败码；在此之前读到 5 表示
     * 还没走完，不会误读成“启动成功”。 */
    if (rc == 0) {
        osl_boot_stage_note(OSL_BOOT_STAGE_LED_BUSY);
        /* USART1 起不来 = AT 通道与日志同时没有：落 8，别让启动日志的空白
         * 变成唯一线索。 */
        if (fml_log_startup_banner() != 0) {
            osl_boot_stage_note(OSL_BOOT_STAGE_AT_FAIL);
        }

        /* 电容键 / EEPROM 的上电自检不再在这里点名：它们各自在自己的
         * fml_*.c 里登记了 init 钩子，由 fml_core_init() 的节点遍历跑
         * （见 fml_core.h 的 fml_node_t）。这样关掉一个模块只需要不编它的
         * .c + 关掉 CONFIG 开关，main 不用跟着改。 */

        /* 按 apl_core 任务链表遍历创建全部 app 任务（当前 4 个：led/key/at/shell）；
         * 创建失败等于少一条腿，写 4（粘滞失败态）后直接 fml_panic(4)：三灯播报
         * 结束即进入 1 Hz 蜂鸣，不再依赖已删除的 mon。 */
        if (apl_core_start_tasks() != 0) {
            osl_boot_stage_note(OSL_BOOT_STAGE_LED_FAIL);
            fml_panic(4U);
        }
    }

    osl_scheduler_start();

    fml_panic(1U);
    for (;;) {
    }
}

/* ---- 任务节点链表 ---------------------------------------------------------
 * 公共接口维护一条静态侵入式链表；apl_led.c / apl_key.c / apl_at.c / apl_shell.c
 * 在各自的构造函数里登记任务。所有注册都发生在调度器启动前，链表不需要并发保护。
 */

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