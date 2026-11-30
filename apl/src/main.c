#include "apl_core.h"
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

    /* apl_core_init 成功后先标“LED 任务进行中”。任务本身在调度器启动后才跑，
     * 任务入口里调 fml_led_handle_init()/fml_led_handle_set_level() 并写 0/4；在此之前读到 5 表示 LED 链
     * 还没走完，不会误读成“启动成功”。 */
    if (rc == 0) {
        osl_boot_stage_note(OSL_BOOT_STAGE_LED_BUSY);
        fml_log_startup_banner();

        /* 按 apl_core 任务链表遍历创建全部 app 任务；当前只有 LED 一个任务，
         * 创建失败就等于没有任何 app 任务在跑。写 4（粘滞失败态）后直接
         * fml_panic(4)：三灯播报结束即进入 1 Hz 蜂鸣，不再依赖已删除的 mon。 */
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