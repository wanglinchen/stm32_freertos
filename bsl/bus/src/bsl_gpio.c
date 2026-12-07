/* 板级 GPIO 公共配置：bsl_gpio.c
 * led/key/beep 与两路串口都要"给端口开时钟 + 填 GPIO_InitTypeDef"，
 * 原先在三个设备文件里各抄一份 A–K 的 if-else 链。三份同源文本一旦
 * 分叉，症状是"别的口都通、就这个口没反应"，且不看全三份查不出来。
 * 本文件是唯一一份。
 */

#include "bsl_gpio.h"

void bsl_gpio_clock_enable(GPIO_TypeDef *port)
{
    if (port == GPIOA) {
        __HAL_RCC_GPIOA_CLK_ENABLE();
    } else if (port == GPIOB) {
        __HAL_RCC_GPIOB_CLK_ENABLE();
    } else if (port == GPIOC) {
        __HAL_RCC_GPIOC_CLK_ENABLE();
    } else if (port == GPIOD) {
        __HAL_RCC_GPIOD_CLK_ENABLE();
    } else if (port == GPIOE) {
        __HAL_RCC_GPIOE_CLK_ENABLE();
    } else if (port == GPIOF) {
        __HAL_RCC_GPIOF_CLK_ENABLE();
    } else if (port == GPIOG) {
        __HAL_RCC_GPIOG_CLK_ENABLE();
    } else if (port == GPIOH) {
        __HAL_RCC_GPIOH_CLK_ENABLE();
    } else if (port == GPIOI) {
        __HAL_RCC_GPIOI_CLK_ENABLE();
#ifdef GPIOJ_BASE
    } else if (port == GPIOJ) {
        __HAL_RCC_GPIOJ_CLK_ENABLE();
#endif
#ifdef GPIOK_BASE
    } else if (port == GPIOK) {
        __HAL_RCC_GPIOK_CLK_ENABLE();
#endif
    }
}

GPIO_TypeDef *bsl_gpio_port_from_base(uint32_t base)
{
    switch (base) {
    case GPIOA_BASE:
        return GPIOA;
    case GPIOB_BASE:
        return GPIOB;
    case GPIOC_BASE:
        return GPIOC;
    case GPIOD_BASE:
        return GPIOD;
    case GPIOE_BASE:
        return GPIOE;
    case GPIOF_BASE:
        return GPIOF;
    case GPIOG_BASE:
        return GPIOG;
    case GPIOH_BASE:
        return GPIOH;
    case GPIOI_BASE:
        return GPIOI;
#ifdef GPIOJ_BASE
    case GPIOJ_BASE:
        return GPIOJ;
#endif
#ifdef GPIOK_BASE
    case GPIOK_BASE:
        return GPIOK;
#endif
    default:
        return NULL;
    }
}

void bsl_gpio_output(GPIO_TypeDef *port, uint16_t pin, uint32_t mode,
                     uint32_t pull)
{
    GPIO_InitTypeDef init = {0};

    /* 端口时钟开在配置入口，而不是指望每个调用方记得开：时钟没开时 MODER/AFR
     * 的写会被静默丢弃，症状是"配置一路返回成功、脚却还是复位态"。 */
    bsl_gpio_clock_enable(port);
    init.Pin = pin;
    init.Mode = mode;
    init.Pull = pull;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port, &init);
}

void bsl_gpio_input(GPIO_TypeDef *port, uint16_t pin, uint32_t pull)
{
    GPIO_InitTypeDef init = {0};

    bsl_gpio_clock_enable(port);
    init.Pin = pin;
    init.Mode = GPIO_MODE_INPUT;
    init.Pull = pull;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port, &init);
}

void bsl_gpio_alternate(GPIO_TypeDef *port, uint16_t pin, uint32_t alternate,
                        uint32_t pull, uint32_t speed)
{
    GPIO_InitTypeDef init = {0};

    bsl_gpio_clock_enable(port);
    init.Pin = pin;
    init.Mode = GPIO_MODE_AF_PP;
    init.Pull = pull;
    init.Speed = speed;
    init.Alternate = alternate;
    HAL_GPIO_Init(port, &init);
}
