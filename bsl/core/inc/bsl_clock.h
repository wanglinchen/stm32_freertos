#ifndef BSL_CLOCK_H
#define BSL_CLOCK_H

#include "bsl_err.h"

#include <stdint.h>

/*
 * 板级时钟事实：DTB 里 `brd,board-clocks` 节点的 hse-frequency / lse-frequency。
 *
 * 为什么要有这一层：引脚/外设实例早就"只写在 DTS 里"，唯独晶振频率还是两份事实
 * ——DTS 的 clocks 节点写一份，`hal/periph/inc/stm32f4xx_hal_conf.h` 的 HSE_VALUE
 * 再写一份。换板时改了 DTS 忘了改 HAL，编译、链接、check 全绿，上板就是整机
 * 跑在错频率：串口波特率、PWM 频率、tick 累计、IWDG 超时一起偏，现象看着像
 * "偶发通信错"而不像配置错。所以这里把 DTS 那份读出来，和 HAL 的编译期常量核对。
 *
 * 为什么 HAL 那一份不删：HSE_VALUE 是芯片级 HAL 的编译期配置，PLL/VCO 的计算
 * 在 stm32f4xx_hal_rcc*.c 里到处直接用它，必须编译期可知。让它从 DTS 来就等于
 * 让 hal 反过来 include 板级头，依赖方向变成 hal→bsl，而且生成物又要进 hal
 * 源树。所以保留两份，但**加一条必然执行的核对**：不一致就拒绝启动，
 * 而不是让它静默跑错。`check` 里另有一条静态判据（refcheck D 段）挡同一类漂移。
 *
 * 本文件只读 DTB、只比对，不配置 RCC：时钟树的 PLL 参数仍归 HAL，这里不做
 * "把 M/N/P 也搬进 DTS"的扩展——单板收益为零，牵动的是整个 HAL 时钟配置。
 */

/* 读 `brd,board-clocks` 的 hse-frequency / lse-frequency（单位 Hz）。
 * 两个出参都可以传 NULL（只取其中一个）。返回：
 *   BSL_OK              两个属性都在且非 0
 *   BSL_ERR_FDT_*       DTB 自身不可用（头部/块结构），原样透出具体失败点
 *   BSL_ERR_CLOCK_NODE  clocks 节点缺失，或属性缺失/值为 0（视为板级事实不完整） */
bsl_err_t bsl_clock_board_facts(uint32_t *hse_hz, uint32_t *lse_hz);

/* 板级时钟事实与 HAL 编译期常量的一致性：
 *   DTS hse-frequency != HSE_VALUE → BSL_ERR_CLOCK_HSE
 *   DTS lse-frequency != LSE_VALUE → BSL_ERR_CLOCK_LSE
 * 读 DTB 失败时原样返回 bsl_clock_board_facts() 的错误码。
 *
 * 调用时机必须是 **HAL_Init() 之前**：HAL_Init 内部就用 HSE_VALUE 算 PLL，先算
 * 完再比只能判"已经跑错了"，拦不住错的时钟树。DTB 解析只读内存，HSI 16 MHz 下
 * 可用，不需要任何 HAL 驱动。幂等，重复调用只是重复比对。 */
bsl_err_t bsl_clock_check(void);

#endif /* BSL_CLOCK_H */
