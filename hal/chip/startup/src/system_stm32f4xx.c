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

/* 链接脚本给出的 ROM 基址（app 侧 = Slot A 0x08010000，boot 侧 = 0x08000000）。
 * 复位值 VTOR 是 0x08000000，正好等于 boot 的位置；app 被 boot 跳进去后必须
 * 重新指向自己，否则外设中断会跑进 boot 的向量表——症状是"串口能打印、
 * 所有中断都不响应"，因为 boot 的中断表里全是 Default_Handler 的死循环。 */
extern const uint32_t __rom_start[];

uint32_t SystemCoreClock = 16000000;

/* HAL_RCC 的分频表；stm32f429xx.h 已有 extern 声明。 */
const uint8_t AHBPrescTable[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 6, 7, 8, 9};
const uint8_t APBPrescTable[8] = {0, 0, 0, 0, 1, 2, 3, 4};

/* 蜂鸣器：PI11，高电平响。电路见底板原理图第 10 页「蜂鸣器」块：
 * PI11 --R25 10K--> Q2(SS8050) 基极，基极另有 R26 10K 下拉到地，集电极接 PZ1
 * （PZ1 另一端到 3V3，D5 LL4148 续流）=> 只有 PI11 被拉高，Q2 才导通发声。
 *
 * 手册依据（RM0090 第 4 版 §7.3.1 与表 28）：
 *   复位期间与复位刚完成时，I/O 一律是**输入浮空**（MODER=00、PUPDR=00）；
 *   ANALOG 是 MODER=11，只给 ADC/DAC 通道用，不是"复位默认"。
 * 所以「复位悬空 -> 板上驱动级被拉高 -> 长鸣」这个说法站不住：浮空脚经过 R26 的
 * 10K 下拉，Q2 基极是 0 V。真会持续响的只有一条：软件把 PI11 写成 1 之后没人清
 * （panic 停机环的 1 Hz 蜂鸣、`/dev/beep/state` 写 1、调试器直接写 BSRR 置高）。
 *
 * 这里仍然把 PI11 钉成确定的输出低电平 —— 不把"这块板一定焊了 R26、下拉一定够"
 * 当固件的前提，让"上电到 bsl_beep 初始化之间"这段完全不依赖默认态。
 * 不引 HAL：这里 HAL_Init 还没跑，也不能依赖它的时钟表。 */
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
    SCB->VTOR = (uint32_t)__rom_start;
}

/* 不得在此保留 weak main：会破坏 libapl.a 强符号链接，见 .skills/工程规格.md */
