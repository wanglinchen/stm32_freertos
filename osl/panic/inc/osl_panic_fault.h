#ifndef OSL_PANIC_FAULT_H
#define OSL_PANIC_FAULT_H

/*
 * panic 的「入口族」：硬件异常入口 + 进 panic 前的关中断栅栏 + 主栈守卫上报。
 *
 * 为什么这些声明必须放在头里：向量表（startup_stm32f429xx.s）是按**符号名**引用
 * 四个 fault 入口的，名字拼错时那个槽位会落到 Default_Handler（本工程改成
 * UnhandledIRQ_Handler），现场只剩"码 6，fault_kind 说不清入口"，而且构建、链接、
 * size 全都不报异常。声明放在这里之后，-Wmissing-prototypes 拿回类型检查，
 * 改签名或写错名字在编译期就能看出来。
 *
 * noreturn 是事实：fault_report() → osl_panic_report() 全程不返回（关中断自旋，
 * 由 IWDG 收尾）。
 */

/* 打开 MemManage/BusFault/UsageFault 独立入口（默认都升级成 HardFault）。
 * 由 HAL_InitTick() 调用；实现在 osl_panic_fault.c。 */
void osl_fault_monitor_init(void);

/*
 * 关掉全部中断：BASEPRI 提到 configMAX_SYSCALL_INTERRUPT_PRIORITY，并清空
 * NVIC 的 ICER/ICPR、清掉挂起的 SysTick / PendSV。
 *
 * 调用方：osl_panic_report / fault_report / UnhandledIRQ_Handler / 栈溢出与
 * malloc 失败钩子 / assert 落点，以及 osl_boot.c 的 _sbrk 越界与主栈守卫。
 * 幂等：重复设同一个 BASEPRI、重复清同一批位都无害。
 */
void osl_panic_mask_all_irqs(void);

/* 码 7 的第二个来源：MSP 主栈越界。先清任务族再报告，让「没有任务」成为证据。 */
void osl_panic_stack_guard_report(void);

void HardFault_Handler(void) __attribute__((noreturn));
void MemManage_Handler(void) __attribute__((noreturn));
void BusFault_Handler(void) __attribute__((noreturn));
void UsageFault_Handler(void) __attribute__((noreturn));
void UnhandledIRQ_Handler(void) __attribute__((noreturn));

#endif