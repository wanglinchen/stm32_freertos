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

/* 蜂鸣器在 PI11，而 GPIOI 复位默认是**模拟输入 = 悬空**：板上驱动级在悬空时被拉高，
 * 所以只要固件还没把它钉成输出（复位后到 bsl_beep 初始化之间、以及 DAP 把芯片停在
 * 复位向量上的整段时间），蜂鸣器就会一直响。启动第一条就把它压成输出低电平，
 * 让"悬空窗口"缩到几条指令。不引 HAL：这里 HAL_Init 还没跑，也不能依赖它的时钟表。 */
static void board_early_beep_quiet(void)
{
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOIEN;
    (void)RCC->AHB1ENR; /* 读回一次，等时钟真的开门再动寄存器 */
    GPIOI->BSRR = (1UL << (11U + 16U));            /* ODR11 = 0：先写"不响"电平 */
    GPIOI->MODER = (GPIOI->MODER & ~(3UL << (11U * 2U))) | (1UL << (11U * 2U)); /* 01 = 输出 */
    GPIOI->OTYPER &= ~(1UL << 11U);                /* 推挽 */
}

void SystemInit(void)
{
#if (__FPU_PRESENT == 1) && (__FPU_USED == 1)
    SCB->CPACR |= ((3UL << 10 * 2) | (3UL << 11 * 2));
#endif
    board_early_beep_quiet();
}

/* 不得在此保留 weak main：会破坏 libapl.a 强符号链接，见 .skills/工程规格.md */
