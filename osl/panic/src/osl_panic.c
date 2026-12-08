/* 故障播报唯一实现：osl_panic.c
 * 三位二进制闪码 + 全亮，关中断自旋等 IWDG 复位；码表定义在 osl_panic.h。
 */
#include "osl_panic.h"

#include <stddef.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32f4xx_hal.h"
#include "board_panic_hw.h"
#include "osl_boot.h"
#include "osl_health.h"
#include "osl_panic_record.h"
#include "osl_panic_fault.h"

/*
 * 本文件只做「播报与入口」：三灯 / 蜂鸣、osl_panic_report()，以及 FreeRTOS 钩子与
 * assert 落点。记录存储与字段写入在 osl_panic_record.c，硬件异常取帧与四个 handler
 * 在 osl_panic_fault.c —— 三份各自一对 inc/src，谁也不替谁背实现。
 */

/*
 * panic 通道的重入闸。放 .bss 而不是 .noinit：.noinit 跨复位保留，第二次真 panic
 * 会被当成"已在播报"直接停住，记录永远写不进去；.bss 由 Reset_Handler 清零，
 * 正好只挡"同一次运行内"的重入。
 */
static volatile uint32_t g_panic_reporting;

/*
 * 灯脚 / 掩码：见 osl/panic/inc/board_panic_hw.h —— 由 update 从 fire.dts 的
 * leds / beep 节点生成（入库保存，refcheck 复算比对），板级事实仍只有 DTS 一份（勿手改生成物）。
 * 这里故意绕过 HAL_GPIO / 板级驱动：栈可能已溢出，只写寄存器。
 */
#define PANIC_SPIN 2000000U    /* 未校时的粗延时：只求肉眼可辨，主频越高闪得越快 */

/*
 * 停机环的蜂鸣上限（次数，1 Hz 节拍下 ≈ 8 s）。
 * 判据来自现场：panic 每 32.7 s 被 IWDG 复位一次，若故障每次上电必现，1 Hz 节拍会
 * 一轮接一轮地响，听起来就是"蜂鸣器一直响"，现场还会被误判成 GPIO 默认态/驱动的锅。
 * 所以只响有限声：之后只剩三灯心跳，故障本身由 LED 码与 g_panic_record 承载。
 */
#define PANIC_BEEP_BEATS 8U

static void panic_beep_on(void)
{
    PANIC_BEEP_GPIO->BSRR = 1U << PANIC_BEEP_PIN;
}

static void panic_beep_off(void)
{
    PANIC_BEEP_GPIO->BSRR = (1U << PANIC_BEEP_PIN) << 16U;
}

/*
 * panic 后的 1 Hz 节拍不能再用 osl_thread_delay_ms()：调度器可能根本没起来，
 * 且本函数末尾会关中断，SysTick 不再推进。DWT CYCCNT 由内核时钟直接计数，
 * 不依赖中断；osl_boot 的时基已经会打开它，这里再兜底一次，保证启动早期
 * 的 panic（HAL_Init / 时钟失败）也能走。
 *
 * ms 只用于 100 / 900，cycles 最大约 162M（180 MHz × 0.9 s），32 位不溢出；
 * CYCCNT 的 25.6 s 回绕也远大于一个节拍。
 */
static void panic_delay_ms(uint32_t ms)
{
    uint32_t cycles_per_ms = SystemCoreClock / 1000U;
    uint32_t start;
    uint32_t cycles;

    /* 先确保调试域打开，再碰 DWT：TRCENA=0 时读 DWT 寄存器并不保证返回，
     * 启动早期（HAL 时基尚未初始化）的 panic 必须走这条兜底。 */
    if ((CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk) == 0U) {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    }
    if ((DWT->CTRL & DWT_CTRL_CYCCNTENA_Msk) == 0U) {
        DWT->CYCCNT = 0U;
        DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    }
    if (cycles_per_ms == 0U) {
        /* 只在时钟尚未配置好的极端早期走到；没有可用的周期标度，退化为粗等。 */
        for (volatile uint32_t i = 0U; i < ms; i++) {
            for (volatile uint32_t j = 0U; j < 1000U; j++) {
                __asm volatile("nop");
            }
        }
        return;
    }
    start = DWT->CYCCNT;
    cycles = ms * cycles_per_ms;
    while ((uint32_t)(DWT->CYCCNT - start) < cycles) {
        __asm volatile("nop");
    }
}

static void panic_beep_silence(void)
{
    /* 蜂鸣器 PI11 高有效：先配成推挽输出，再输出低电平。 */
    PANIC_BEEP_RCC_CLK_ENABLE();
    PANIC_BEEP_GPIO->MODER = (PANIC_BEEP_GPIO->MODER & ~PANIC_BEEP_MODE_MASK)
        | PANIC_BEEP_MODE_OUT;
    PANIC_BEEP_GPIO->OTYPER &= ~(1U << PANIC_BEEP_PIN);
    PANIC_BEEP_GPIO->OSPEEDR &= ~PANIC_BEEP_MODE_MASK;
    PANIC_BEEP_GPIO->PUPDR &= ~PANIC_BEEP_MODE_MASK;
    panic_beep_off();
}

static void panic_leds(uint16_t low_mask)
{
    uint32_t spin;

    PANIC_LED_RCC_CLK_ENABLE();

    /* 蜂鸣器静音：野火 F429 挑战者 V2 直驱 PI11，高有效；实现于 panic_beep_silence()。 */
    panic_beep_silence();

    /*
     * 复位后 GPIOH 的 MODER 是 0（输入态），此时只写 BSRR 不会驱动引脚，
     * 三灯根本不会亮。故障如果发生在 bsl 的 LED 初始化之前（HAL_Init /
     * SystemClock_Config 阶段的 configASSERT、早期 HardFault、_sbrk 越界），
     * 播报就完全失效，只剩一个没人看得见的死循环。
     *
     * 这里直接把三脚配成“推挽输出 / 低速 / 无上下拉”，与 bsl 早期 LED 初始化
     * 一致，但只写寄存器、不走 HAL_GPIO_Init：栈溢出时不能再压栈调用多层函数。
     */
    PANIC_LED_GPIO->MODER = (PANIC_LED_GPIO->MODER & (uint32_t)~PANIC_LED_MODE_MASK)
        | (uint32_t)PANIC_LED_MODE_OUT;
    PANIC_LED_GPIO->OTYPER &= ~(uint32_t)PANIC_LED_MASK;
    PANIC_LED_GPIO->OSPEEDR &= ~(uint32_t)PANIC_LED_MODE_MASK;
    PANIC_LED_GPIO->PUPDR &= ~(uint32_t)PANIC_LED_MODE_MASK;

    /* BSRR 低 16 位给 1 = 该脚置高（共阳接法下为灭），高 16 位给 1 = 置低（亮）。 */
    PANIC_LED_GPIO->BSRR = (uint32_t)PANIC_LED_MASK & ~(uint32_t)low_mask;
    PANIC_LED_GPIO->BSRR = ((uint32_t)low_mask & (uint32_t)PANIC_LED_MASK) << 16U;
    for (spin = 0U; spin < PANIC_SPIN; spin++) {
        __asm volatile("nop");
    }
}

/*
 * 以“闪灯次数 = 错误码”输出，3 位二进制用三颗灯，
 * 末段全亮表示故障码播报结束，之后停机。
 * 对外入口，fml 的 fml_panic 也走这里（码表见 osl/panic/inc/osl_panic.h）。
 * 注意：本函数会自己配灯脚，所以不依赖 bsl 的 LED 初始化是否已经跑过。
 */
/* 禁止内联：发布构建（-Os）会把入口并进调用者，"先关中断、再置重入闸"这个顺序
 * 就再也证明不了（原按指令流核对该顺序的产物断言已随 2026-11-22 门禁删除，
 * noinline 保留给人工反汇编核对）。 */
__attribute__((noinline)) void osl_panic_report(osl_panic_code_t code)
{
    uint32_t bit;
    uint32_t round;
    uint32_t beat;
    uint32_t raw = (uint32_t)code;
    uint32_t shown;
    uint16_t mask;
    uint32_t slot;
    uint32_t heap_min;

    /*
     * 入口的顺序：先关中断，再判重入 —— 不能换。
     *
     * osl_panic_mask_all_irqs() 用的是 BASEPRI = configMAX_SYSCALL_INTERRUPT_PRIORITY（0x50），
     * 只屏蔽数值 >= 5 的异常；HardFault / NMI 优先级是 -1 / -2，不受 BASEPRI 约束，
     * 任何时候都能进来。若先判重入、后关中断，那么判的瞬间 g_panic_reporting 还是 0
     * 而 BASEPRI 还没建立 —— 一个 HardFault 就能插进这几条指令之间：它自己先
     * osl_panic_mask_all_irqs() 再进本函数，读到的仍然是 0，于是两层都通过重入闸、都去写
     * g_panic_record，.noinit 里的现场被撕成一半旧一半新（code / seq / ipsr 互相覆盖）。
     *
     * 这条路是可达的：stack_guard_check() 在 vApplicationTickHook() 里跑（SysTick
     * 上下文，BASEPRI 此时为 0），它判的正是"MSP 已越过 _estack - _Min_Stack_Size" ——
     * MSP 越界本身就是压栈失败，HardFault 多半已经挂起，会在下一条指令边界立刻进来。
     * 缺陷态反汇编实测：第一条条件分支在第 3 条指令、置位在第 7 条、
     * osl_panic_mask_all_irqs 在第 9 条 —— 前 8 条指令全在无屏蔽状态下执行。
     *
     * mask 是幂等的（重复设同一个 BASEPRI、重复清同一批 ICER/ICPR 位），提前执行的代价
     * 只有几条指令；fault 入口里已经先 mask 过一次的路径会调两遍，同样无害。
     */
    osl_panic_mask_all_irqs();
    if (g_panic_reporting != 0U) {
        for (;;) {
            __asm volatile("nop");
        }
    }
    g_panic_reporting = 1U;

    /*
     * 三灯只有 3 位，码值空间是 0..7（码表见 osl/panic/inc/osl_panic.h）。传进来的值若越界
     * （例如将来有人写 fml_panic(9U)），直接拿去闪灯会被 `& 0x7` 截成 1，读灯的人
     * 就会去查"调度器起不来"——方向直接错。这里把**播报值**钳到上界 7，而
     * g_panic_record.code 仍记原始值：从调试器读到 >7 就知道这是传参越界，不是真栈溢出。
     */
    shown = (raw > (uint32_t)OSL_PANIC_STACK_OVERFLOW) ? (uint32_t)OSL_PANIC_STACK_OVERFLOW : raw;

    /* 先把看门狗超时拉到最长再播报：否则 1 s 后就复位，三灯还没来得及闪完。 */
    osl_watchdog_relax();

    /*
     * seq / reset_cause 都以"上一次留在 .noinit 里的 magic 是否有效"为前提：
     * 同一个故障把板子复位后再次触发 panic 时，seq 会累加（现场能分清第一次和第 N 次），
     * reset_cause 把 g_reset_cause（从 RCC->CSR 采到的复位原因）写进现场 ——
     * 这是该全局唯一的消费点，否则它就是"采集了没人读"。
     *
     * 同一处把"这次是任务还是中断触发的 panic"（IPSR）、CSR 原始值、
     * 以及看门狗超时是否真的改成功（wd_sync_fail）一起落盘：
     * 所有入口（assert / 栈溢出 / malloc 失败 / HardFault / 未实现中断 / _sbrk）
     * 最终都走到这里，一处写入即覆盖全部路径，不必让每个钩子各写一遍。
     */
    /*
     * 这一行必须在 magic 被写成 PANIC_MAGIC **之前**执行，且各入口都不许抢在前面写。
     *
     * 判据是「上一轮有没有留下记录」：.noinit 跨复位保留，上一轮 panic 结束时
     * magic 已经是 PANIC_MAGIC。若入口在调用本函数之前就把 magic 写掉，判据恒真 ——
     * 首次上电（.noinit 是随机内容）读到的 seq 会是「随机值 + 1」，看起来像已经
     * 反复复位过几亿次，而实际是第一次。magic 只在下面落盘时统一写一次。
     */
    g_panic_record.seq = (g_panic_record.magic == PANIC_MAGIC) ? (g_panic_record.seq + 1U) : 1U;
    g_panic_record.reset_cause = (uint32_t)g_reset_cause;
    g_panic_record.ipsr = (uint32_t)__get_IPSR();
    g_panic_record.reset_csr = g_reset_csr;
    g_panic_record.wd_sync_fail = g_iwdg_sync_fail;
    /*
     * 「别的族」在这里清掉（故障族由各硬件入口调 osl_panic_record_clear_fault_scene 清，
     * 因为码 6 有两种来源、fault 与 unhandled 各清自己那一半）。判据是「本次码是否
     * 属于该族」：属于就保留（入口已经填好），不属于就清空。
     *
     *   * assert_file / assert_line 只有 vAssertFailed 写；
     *   * task / task_name 只有 malloc 钩子、栈溢出钩子、vAssertFailed 写，
     *     而 fml_panic(1U/4U) 这类直调路径完全不写。
     *
     * 不清的下场与故障族同源：.noinit 里上一次的 assert 行号、上一次的任务名会留到
     * 这一次的现场里，把人指向错误的创建点。
     */
    /*
     * 不是硬件 fault 的码必须自己清故障族。
     *
     * 故障族（fault_kind / fault_pc / fault_sp …）只在两个硬件入口里由
     * osl_panic_record_clear_fault_scene() 清。本函数是**所有**码的汇合点，码 1/2/3/4/5/7
     * 都不经过那两个入口 —— 于是「上一次是 HardFault、这一次是栈溢出」的记录里，
     * code = 7 却带着上一次的 fault_kind = 1 和上一次的 fault_pc，
     * 读到的人会把栈溢出当成硬件异常去查那条早已不存在的访存指令。
     *
     * 码 6 不能清：两条入口已经在调用前清过并填好现场，这里再清一次会把刚取到的
     * 异常帧整个冲掉（fault_report 的清理必须早于读帧，同理这里必须晚于填字段）。
     */
    if (raw != (uint32_t)OSL_PANIC_HARDWARE_FAULT) {
        osl_panic_record_clear_fault_scene();
    }
    if (raw != (uint32_t)OSL_PANIC_ASSERT) {
        g_panic_record.assert_file = NULL;
        g_panic_record.assert_line = 0U;
    }
    if ((raw != (uint32_t)OSL_PANIC_CREATE_FAILED) &&
        (raw != (uint32_t)OSL_PANIC_ASSERT) &&
        (raw != (uint32_t)OSL_PANIC_STACK_OVERFLOW)) {
        g_panic_record.task = 0U;
        g_panic_record.task_name[0] = '\0';
    }
    /*
     * 堆水位一起落盘：码 2 只说“创建失败 / 堆不足”，说不了“当时还剩多少”。
     * 码 7 的栈余量与槽号计数在下面单独搬 —— 那两项的源变量仍在 .bss，
     * 必须显式拷进 .noinit 才能跨复位，光在结构体里声明字段不够。
     *
     * 码 1 / 码 2 必须补采：g_heap_free_min 由 tick hook 更新，而 tick 只在调度器跑
     * 起来之后才走；码 1（调度器起不来）与启动期码 2 时变量仍为 OSL_HEALTH_UNSET。
     *
     * 补采用 xPortGetMinimumEverFreeHeapSize()：heap_4.c 里它只是
     * `return xMinimumEverFreeBytesRemaining;` —— 一次全局变量读，不遍历空闲链表、
     * 不加锁、不压栈调用多层函数，在 panic 上下文（栈可能已坏）里安全。
     */
    if (g_heap_free_min == (uint32_t)OSL_HEALTH_UNSET) {
        heap_min = (uint32_t)xPortGetMinimumEverFreeHeapSize();
    } else {
        heap_min = g_heap_free_min;
    }
    /*
     * 补采源本身也可能「没有读数」：heap_4 的 xMinimumEverFreeBytesRemaining
     * 初值就是 0，prvHeapInit() 要等第一次 pvPortMalloc 才跑。码 4（时钟失败）
     * 发生在任何 malloc 之前，此时它返回 0 —— 而 0 在 heap_4 里的语义是
     * 「堆正好抽干」，比一个无意义的初值更像一条结论，会把排查方向带偏。
     * 只有从未采到过非 0 下界（g_heap_free_seen==0）时，0 才改判成 UNSET；
     * 已经用过堆后真把堆耗尽，0 必须保留成 0。
     */
    if (heap_min == 0U && g_heap_free_seen == 0U) {
        heap_min = (uint32_t)OSL_HEALTH_UNSET;
    }
    g_panic_record.heap_free_min = heap_min;
    /*
     * 码 7 的根因一起落盘。两个来源都在 .bss：一次复位就清零，而 panic 之后
     * 板子必然复位（末尾关中断自旋 + IWDG），所以这里必须搬一份到 .noinit。
     * 只读全局、不调 FreeRTOS API —— panic 上下文里栈可能已经坏了，
     * uxTaskGetStackHighWaterMark 之类的调用不再安全。
     */
    for (slot = 0U; slot < (uint32_t)OSL_HEALTH_STACK_SLOTS; slot++) {
        g_panic_record.stack_free_min[slot] = g_stack_free_min[slot];
    }
    g_panic_record.stack_slot_err = g_stack_slot_err;
    g_panic_record.magic = PANIC_MAGIC;
    g_panic_record.code = raw;
    /* 三灯播报之后就再没有机会了（末尾关中断自旋），摘要必须在播报之前落盘。 */
    osl_panic_record_note(raw, g_panic_record.seq, g_panic_record.task_name);
    for (round = 0U; round < 4U; round++) {
        for (bit = 0U; bit < 3U; bit++) {
            mask = (uint16_t)(1U << panic_led_pin[bit]);
            panic_leds(((shown >> bit) & 1U) != 0U ? mask : 0U);
        }
    }
    panic_leds(PANIC_LED_MASK); /* 全亮收尾：按实际 PH10/11/12 掩码，不能写 0x0007 */
    taskDISABLE_INTERRUPTS();
    /*
     * 进入故障提醒：最多响 PANIC_BEEP_BEATS 声，每声 100 ms、间隔 900 ms。
     * 三灯已经按码播报完，蜂鸣器只承担"系统已 panic"的提示；有上限是刻意的——
     * panic 会被 IWDG 每 32.7 s 复位一次，若故障每次上电必现，无限节拍就等于
     * "蜂鸣器一直响"，既盖住三灯码、又容易被当成驱动的缺陷。响完只做灯心跳。
     */
    for (beat = 0U; beat < PANIC_BEEP_BEATS; beat++) {
        panic_beep_on();
        panic_delay_ms(100U);
        panic_beep_off();
        panic_delay_ms(900U);
    }
    panic_beep_off();
    /* 静默期：三灯每 1 s 交替全亮/全灭，直到 IWDG 复位；不再发声。 */
    for (;;) {
        panic_leds(PANIC_LED_MASK);
        panic_delay_ms(500U);
        panic_leds(0U);
        panic_delay_ms(500U);
    }
}

/* configCHECK_FOR_STACK_OVERFLOW == 2 要求应用提供该钩子，否则 tasks.c 无法链接。 */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    osl_panic_mask_all_irqs();
    g_panic_record.task = (uintptr_t)xTask;
    osl_panic_record_copy_task_name(pcTaskName, (uint32_t)configMAX_TASK_NAME_LEN);
    osl_panic_report(OSL_PANIC_STACK_OVERFLOW);
}

/* 任务/堆创建失败：同样要看得见，否则“什么都没发生”是唯一的症状。 */
void vApplicationMallocFailedHook(void)
{
    TaskHandle_t current;

    osl_panic_mask_all_irqs();
    g_panic_record.code = (uint32_t)OSL_PANIC_CREATE_FAILED;
    /*
     * 码 2 是最需要“哪个任务”的场合：失败可能发生在启动期建任务，也可能是某个
     * 运行中的任务再建任务。这里**不能**直接 pcTaskGetName(NULL)——它解引用
     * pxCurrentTCB，而调度器启动前那个指针还是 NULL，会二次 fault 把现场盖掉。
     * 所以先取 handle 判空；拿不到就留空名，绝不猜。
     */
    current = xTaskGetCurrentTaskHandle();
    if (current != NULL) {
        g_panic_record.task = (uintptr_t)current;
        osl_panic_record_copy_task_name(pcTaskGetName(current),
                                        (uint32_t)configMAX_TASK_NAME_LEN);
    } else {
        /*
         * 拿不到就**留空名**，不是留上一次的名字。.noinit 不清零，什么都不写等于
         * 把上一次 panic 的任务名搬进这一次的现场 —— 正是上面注释说的「指向错误的
         * 创建点」。这一条与 osl_panic_report 里按码清空互为兜底，两条都必须在。
         */
        g_panic_record.task = 0U;
        g_panic_record.task_name[0] = '\0';
    }
    osl_panic_report(OSL_PANIC_CREATE_FAILED);
}

/*
 * FreeRTOS configASSERT 与 HAL assert_param 的共用落点：只写 record、走 panic，不再调 HAL。
 * assert_failed() 在 USE_FULL_ASSERT 打开时由 HAL 驱动调用；默认宏关闭时符号仍保留，
 * 便于一键启用而不改链接。
 */
static void __attribute__((noreturn)) panic_assert_from(const char *file, uint32_t line)
{
    TaskHandle_t current;

    osl_panic_mask_all_irqs();
    g_panic_record.assert_file = file;
    g_panic_record.assert_line = line;
    current = xTaskGetCurrentTaskHandle();
    if (current != NULL) {
        g_panic_record.task = (uintptr_t)current;
        osl_panic_record_copy_task_name(pcTaskGetName(current),
                                        (uint32_t)configMAX_TASK_NAME_LEN);
    } else {
        g_panic_record.task = 0U;
        g_panic_record.task_name[0] = '\0';
    }
    osl_panic_report(OSL_PANIC_ASSERT);
}

void vAssertFailed(const char *file, uint32_t line)
{
    panic_assert_from(file, line);
}

void assert_failed(uint8_t *file, uint32_t line)
{
    panic_assert_from((const char *)(uintptr_t)file, line);
}