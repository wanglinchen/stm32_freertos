/* 板级时钟事实（DTB clocks 节点）与 HAL 常量的核对：bsl_clock.c
 *
 * 只做两件事：把 `brd,board-clocks` 的 hse-frequency / lse-frequency 读出来，
 * 再和 `stm32f4xx_hal_conf.h` 的 HSE_VALUE / LSE_VALUE 比一次。不配置 RCC、
 * 不算 PLL —— 时钟树仍归 HAL，本文件只是给"两份事实"加一道必然执行的闸门。
 * 为什么不能让 HAL 直接读 DTB：见 bsl_clock.h 的说明。
 */

#include "bsl_clock.h"

#include "bsl_core.h"
#include "bsl_fdt.h"
#include "stm32f4xx_hal.h"

#define CLOCK_NODE_COMPATIBLE "brd,board-clocks"

bsl_err_t bsl_clock_board_facts(uint32_t *hse_hz, uint32_t *lse_hz)
{
    bsl_fdt_node_t node;
    uint32_t hse = 0U;
    uint32_t lse = 0U;
    int rc;

    /* 读 DTB 不需要任何外设：hsi 16 MHz 下、HAL_Init 之前都能解析。 */
    rc = bsl_fdt_init();
    if (rc != 0) {
        g_bsl_last_error = (bsl_err_t)rc;
        return (bsl_err_t)rc;
    }

    node = bsl_fdt_find(CLOCK_NODE_COMPATIBLE, 0U);
    if (node == NULL) {
        g_bsl_last_error = BSL_ERR_CLOCK_NODE;
        return BSL_ERR_CLOCK_NODE;
    }
    /* 0 Hz 不是"没配"，是"配错了"：HSE 为 0 时 PLL 无法起振，LSE 为 0 时
     * RTC/IWDG 的换算全错。两种都当事实不完整拒绝，而不是拿 0 去比。 */
    if (bsl_fdt_prop_u32(node, "hse-frequency", &hse) == 0 ||
        bsl_fdt_prop_u32(node, "lse-frequency", &lse) == 0 ||
        hse == 0U || lse == 0U) {
        g_bsl_last_error = BSL_ERR_CLOCK_NODE;
        return BSL_ERR_CLOCK_NODE;
    }

    if (hse_hz != NULL) {
        *hse_hz = hse;
    }
    if (lse_hz != NULL) {
        *lse_hz = lse;
    }
    return BSL_OK;
}

bsl_err_t bsl_clock_check(void)
{
    uint32_t hse = 0U;
    uint32_t lse = 0U;
    bsl_err_t rc;

    rc = bsl_clock_board_facts(&hse, &lse);
    if (rc != BSL_OK) {
        return rc;
    }
    /* 先比 HSE：它决定 PLL 与全部外设时基，错了 HSE 就不用再看 LSE。 */
    if (hse != (uint32_t)HSE_VALUE) {
        g_bsl_last_error = BSL_ERR_CLOCK_HSE;
        return BSL_ERR_CLOCK_HSE;
    }
    if (lse != (uint32_t)LSE_VALUE) {
        g_bsl_last_error = BSL_ERR_CLOCK_LSE;
        return BSL_ERR_CLOCK_LSE;
    }
    return BSL_OK;
}
