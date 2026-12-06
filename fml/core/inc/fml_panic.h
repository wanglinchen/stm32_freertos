#ifndef FML_PANIC_H
#define FML_PANIC_H

/*
 * 故障播报：转调 osl_panic_report()，三灯逐位二进制闪 4 轮 + 全亮，随后进入
 * 1 Hz 蜂鸣（每声 100 ms）、关中断自旋，永不返回。用在调度器起不来、任务创建失败、
 * 系统时钟失败这类“本来会静默失败”的路径上。
 *
 * 为什么在这里停机而不是把“负责停机”留给调用方：调用方一旦继续往下走，
 * 应用任务（后续 app 层创建的周期任务）会立刻改写 LED/灯态，
 * 现场唯一的故障证据就没了；在降级状态下继续运行对使用者也没有任何价值。
 * 停机 + 三灯 + 1 Hz 蜂鸣 + g_panic_record 才是证据。
 *
 * 本函数与 LED/蜂鸣器驱动无关：三灯与 1 Hz 节拍都由 osl 在停机环里直接实现，
 * 这里只做码的语义映射。早先它叫 fml_led_panic 并定义在 fml_led.c —— 名字带 led，
 * 函数体却一行都不碰 LED，读名字的人会以为播报里含 LED 逻辑，按键模块为了一行调用
 * 还得 include 整个 LED 头。名字与处所都改掉之后，“为什么停机”这条设计判断
 * 才有一个说得通的家。（fml_led.c / app_sample.c 的演示行为已随骨架重构删除；
 * 当前 LED 与 key 两个 app 任务。）
 *
 * code 的取值见 osl_panic_code_t（唯一一份码表）：
 *   1 调度器启动失败 / 2 FreeRTOS 堆不足或原 malloc 失败 / 3 configASSERT /
 *   4 HAL_Init（含系统时钟）失败 / 5 newlib 堆耗尽 / 6 硬件异常 / 7 任务栈溢出。
 * app 任务创建或 LED 初始化失败只记 g_boot_stage=4，不调用本函数。
 * 本层只做语义映射，播报与停机都由 osl 实现，不再有两套码表。
 */
void fml_panic(unsigned code) __attribute__((noreturn));

#endif
