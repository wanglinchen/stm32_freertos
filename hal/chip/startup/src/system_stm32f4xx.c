/**
 * @file system_stm32f4xx.c
 * @brief STM32F429 CMSIS 启动：只保留 SystemInit 与 CMSIS 全局量。
 *
 * 本仓库不使用 FMC 外扩 SRAM/SDRAM，也不在 CMSIS 启动阶段改时钟：
 * SystemInit 只打开 FPU，HSE/PLL 由 HAL_Init() 内部的
 * HAL_SystemClock_Config() 配置为 168 MHz（PLLQ=7 同时给 USB/SDIO 48 MHz），
 * 并由 HAL_RCC_ClockConfig() 同步更新 SystemCoreClock。启动瞬间（HAL_Init 之前）SystemCoreClock
 * 仍是复位值 16 MHz（HSI）。
 */

#include "stm32f4xx.h"

#ifndef STM32F429xx
#error "system_stm32f4xx.c in this tree is for STM32F429xx only"
#endif

/* 本文件只导出一条 CMSIS 启动函数；原型留在实现处，满足 -Wmissing-prototypes。 */
void SystemInit(void);

uint32_t SystemCoreClock = 16000000;

/* HAL_RCC 的分频表；stm32f429xx.h 已有 extern 声明。 */
const uint8_t AHBPrescTable[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 6, 7, 8, 9};
const uint8_t APBPrescTable[8] = {0, 0, 0, 0, 1, 2, 3, 4};

void SystemInit(void)
{
#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << 10 * 2) | (3UL << 11 * 2));
#endif
}

/* 不得在此保留 weak main：会破坏 libapl.a 强符号链接，见 .skills/工程规格.md */
