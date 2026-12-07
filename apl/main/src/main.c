/* 应用层入口：main.c
 * 启动链 main → apl_core_init → fml_core → bsl_core，四个 app 任务在调度器起来后各自就绪；
 * 失败只落 g_boot_stage（粘滞），不在这里直接 panic 除 HAL 失败与任务创建失败外的情形。
 *
 * 本文件只做「按顺序点火」：任务链表的实现搬回了 apl_core.c（`apl/main` 只放入口，
 * `apl/core` 放链表与核心初始化），这样 apl_core.h 又有了自己的实现文件，
 * 不再是"声明在 core、实现藏在 main"的跨目录特例。
 */
#include "main.h"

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
     * apl_core_init() 返回 1 / 2 / 3，main 把它原样写进 g_boot_stage：
     *   1 = HAL_Init 失败，2 = DTB clocks 节点与 HAL 的 HSE_VALUE/LSE_VALUE 不一致，
     *   3 = DTB 校验失败。
     * 1 与 2 都是"整机时基已经不对"：串口波特率、PWM、tick、IWDG 超时全偏，
     * 继续跑只是把配置错误伪装成偶发通信错，所以和 HAL 失败一样 panic(4)。
     * 3 不 panic：单块 DTB 异常不应把整机拖进复位循环，g_boot_stage 与
     * g_bsl_last_error 已写进 RAM，调试器可直接读。 */
    rc = apl_core_init();
    if (rc == OSL_BOOT_STAGE_HAL || rc == OSL_BOOT_STAGE_CLOCK) {
        osl_boot_stage_note((uint32_t)rc);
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