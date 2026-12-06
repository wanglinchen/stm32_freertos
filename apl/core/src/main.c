/* 应用层入口：main.c
 * 启动链 main → apl_core → fml_core → bsl_core，四个 app 任务在调度器起来后各自就绪；
 * 失败只落 g_boot_stage（粘滞），不在这里直接 panic 除 HAL 失败与任务创建失败外的情形。
 */
#include "apl_core.h"
#include "fml_eeprom.h"
#include "fml_log.h"
#include "fml_panic.h"
#include "fml_tpad.h"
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

        /* 电容键上电自检：只判基线是否落在合理窗口（J78 跳帽未盖、焊盘开路/
         * 短路都会越界）。失败只打一行日志，不动 g_boot_stage —— 单颗非接触
         * 键异常不该把整机判成启动失败，读数仍可从 /dev/tpad* 继续查。 */
        (void)fml_tpad_selftest();

        /* EEPROM 上电自检：初始化 I2C1 + 发地址探测。器件不在（NACK/总线被
         * 拉死）只打一行错误，同样不动 g_boot_stage —— 一块可选存储芯片缺失
         * 不该让整机起不来，读写仍可用 /dev/eeprom 下的节点单独复查。 */
        (void)fml_eeprom_selftest();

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