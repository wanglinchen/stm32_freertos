/* 故障现场采集：osl_panic_fault.c
 * 关中断栅栏、取异常帧、四个 fault handler 与主栈守卫上报。
 */
#include "osl_panic_fault.h"

#include "FreeRTOS.h"
#include "stm32f4xx_hal.h"
#include "osl_panic.h"
#include "osl_panic_record.h"

/* ------------------------------------------------------------------------- */
/* 进 panic 前的关中断栅栏                                                    */
/* ------------------------------------------------------------------------- */

/*
 * 关掉全部中断。写 record 与三灯播报（约 1.2–1.5 s）期间，任何能打断它的路径都会
 * 把现场撕坏：第二个未实现外设触发会重入 UnhandledIRQ_Handler 再走一遍 osl_panic_report，
 * 把同一份 record 交错写坏；SysTick 会切走任务上下文触发的播报，让别的任务把灯改掉。
 *
 * 分两类，各自用不同机制：
 *   0..89 号外部 IRQ —— NVIC 的 ICER/ICPR[0..PANIC_NVIC_WORDS-1]。
 *   16 号以下的系统异常 —— 它们不在 ICER 里，使能位在 SCB 层：
 *     - BASEPRI = configMAX_SYSCALL_INTERRUPT_PRIORITY 屏蔽所有数值 >= 0x50 的异常，
 *       SysTick / PendSV（都是 0xF0）必然落在里面；HardFault / NMI 优先级是 -1 / -2，
 *       不受 BASEPRI 约束，二次 fault 仍能进来落记录。
 *     - 已经挂起的 SysTick / PendSV 要在 BASEPRI 建立后清掉，否则那次切换会立刻补执行。
 * 顺序不能换：BASEPRI 必须是第一条，否则清 ICER 的途中就可能有 SysTick 进来。
 * ICER 与 ICPR 一起清：只关使能会留下挂起位，重入路径仍未完全关闭。
 */
/*
 * NVIC 的 ICER/ICPR 各是 8 个 32 位字，但 F429 只实现了 90 个外部 IRQ：
 *   (90 + 31) / 32 = 3 个字（第 3 个字只用到低 26 位，即 IRQ64..89）。
 * 系统异常（异常号 0..15）不在 ICER 的管辖里，它们的使能位在 SCB 层，所以这个
 * 上界只按 90 个外部 IRQ 算 —— 把 16 也加进去会多算一个字，而多写的第 4 个字是
 * 保留位：不报错、不生效，还把真实上限藏在一个看起来更大的数字里。
 */
#define PANIC_EXTI_IRQ_COUNT 90U
#define PANIC_NVIC_WORDS (((PANIC_EXTI_IRQ_COUNT) + 31U) / 32U)

void osl_panic_mask_all_irqs(void)
{
    uint32_t index;

    __set_BASEPRI(configMAX_SYSCALL_INTERRUPT_PRIORITY);

    for (index = 0U; index < PANIC_NVIC_WORDS; index++) {
        NVIC->ICER[index] = 0xFFFFFFFFU;
        NVIC->ICPR[index] = 0xFFFFFFFFU;
    }

    /* ICSR 里 PENDSVCLR / PENDSTCLR / PENDSTSET 都是写 1 有效，其余位写 0 无副作用。 */
    SCB->ICSR = SCB_ICSR_PENDSVCLR_Msk | SCB_ICSR_PENDSTCLR_Msk;
}

/* ------------------------------------------------------------------------- */
/* 硬件异常：Cortex-M4 的四个 fault 入口必须由本工程接管                      */
/* ------------------------------------------------------------------------- */
/*
 * startup_stm32f429xx.s 把 HardFault_Handler / MemManage_Handler / BusFault_Handler /
 * UsageFault_Handler 都 .weak 别名到 Default_Handler，而 Default_Handler 只是
 * `Infinite_Loop: b Infinite_Loop`。也就是说：一旦空指针、非对齐访问、除零、非法
 * 指令真的发生，板子只会"安静地不动"，g_panic_record 里什么都不会留下 —— 前面
 * 做的三灯播报对最容易发生的一类故障完全无效。
 *
 * 这里给出强定义来压过 startup 的弱别名。能压过的前提是**本文件的 .o 真的被拉进
 * 链接集合**：强定义只存在于归档成员里时，没人引用就没人提取，向量表仍然解析到
 * weak 别名（链接器不报错、镜像照常生成）。所以 osl_fault_monitor_init() 必须留在
 * 本文件 —— osl_boot.c 无条件调用它，由它把 osl_panic_fault.o 整块拉进来，四个
 * handler 随之进镜像。把这些入口拆到别的编译单元、或把 monitor_init 挪走，都会
 * 让这条拉取链断掉。
 *
 * 现场信息按"先能读到寄存器，再谈可读性"的顺序落盘：
 *   CFSR / HFSR / MMFAR / BFAR —— 说明是哪类 fault、访问了哪个地址；
 *   EXC_RETURN + 异常帧 —— 说明 %PC 停在哪条指令、%LR 来自哪次调用。
 * 三灯只闪 code 6（3 位编码装不下 4 类细分），具体类别读 fault_kind。
 */
#define FAULT_KIND_HARD 1
#define FAULT_KIND_MEM 2
#define FAULT_KIND_BUS 3
#define FAULT_KIND_USAGE 4

/*
 * 默认 SHCSR 里 MemManage / BusFault / UsageFault 是关闭的，三类都升级成 HardFault，
 * 现场只剩一个 CFSR 说明不了来源。这里显式打开，让 fault_kind 真的能区分。
 * 由 HAL_InitTick() 调用（main 的 HAL_Init 必经），不额外引入新的启动顺序依赖。
 */
void osl_fault_monitor_init(void)
{
    SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk |
                  SCB_SHCSR_USGFAULTENA_Msk;
    __DSB();
    __ISB();
}

/* 扩展帧 26 字 = 0x68 字节（S0..S15 + FPSCR + 保留字 + R0..xPSR） */
#define PANIC_FRAME_MAX_BYTES 0x68U
/* 扩展帧与基本帧的偏移差必须正好是 24 字（S0..S15 + FPSCR + 保留字）：
 * 下面 fault_report 用 frame_offset + 8 字算上界，若有人只改偏移、忘了改这个常量，
 * 两条上界就有一处是错的，而那种错误只在真 fault 现场才看得见。 */
_Static_assert(PANIC_FRAME_MAX_BYTES == 0x48U + (8U * 4U),
               "extended frame = 0x48 offset + 8 regs");

/* RAM 边界由链接脚本给出：`_sdata` = .data 起点（RAM 低端），`_estack` = RAM 顶端。
 * SP 合法性判据必须跟着布局走。写死地址会在改 RAM 容量 / 换芯片 / 启用 CCMRAM
 * 之后静默失效，而且两头都不报错：判小了把合法帧判成"栈已崩"（现场直接留空），
 * 判大了把越界 SP 当合法去读（读本身又是一次 fault）。 */
extern char _sdata[];
extern char _estack[];

/*
 * 帧位置必须取**硬件进异常那一刻**的 SP，两个都不能在 C 函数里读。
 *
 * `fault_report` 是普通 C 函数：它的 prologue 先把自己要用的寄存器压到 MSP 上，
 * 之后 `__get_MSP()` 拿到的已经是「压过之后」的值 —— 而 PSP 路径恰好不受影响
 * （handler 模式永远用 MSP，任务帧在 PSP 上，两者不重叠），所以 PSP 现场一直是对的，
 * **MSP 路径却整组读错**。这一点在 ST-LINK 实测里暴露得很干净：同一份固件，
 * 任务上下文里写 `pc = 0xfffffffe` 触发 fault，record 的 fault_pc 正好等于
 * 0xFFFFFFFE；改成在 MSP 上下文（中断里）触发同一件事，fault_pc 变成一段无关
 * 内存里的垃圾值 —— 差分就是函数自己的栈帧 delta。
 *
 * 所以 SP 在 naked 入口取，此时一个字节都还没压。参数按 AAPCS 就位：
 *   fault_entry_stub: r0 = EXC_RETURN（lr）、r1 = MSP、r2 = PSP；
 *   四个 handler 先把 r3 填成本次 fault 类，再跳到同一个 stub。
 */
static void fault_report(uint32_t exc_return, uint32_t msp, uint32_t psp,
                         uint32_t kind)
    __attribute__((noreturn, noinline, used));

void fault_entry_stub(void) __attribute__((naked));
void fault_entry_stub(void)
{
    __asm volatile("mov r0, lr\n\t"
                   "mrs r1, msp\n\t"
                   "mrs r2, psp\n\t"
                   "b fault_report\n\t");
}

static void fault_report(uint32_t exc_return, uint32_t msp, uint32_t psp,
                         uint32_t kind)
{
    uint32_t sp;
    uint32_t *frame;
    uint32_t frame_type;
    uint32_t frame_offset;
    uint32_t frame_need;
    uint32_t cfsr;

    /* 全局屏蔽要早于对 g_panic_record 的第一次写入（含 osl_panic_record_clear_fault_scene）。 */
    osl_panic_mask_all_irqs();

    /*
     * 先清整族再填自己那一份。不清的下场：下面 SP 非法时会跳过读帧，8 个帧字段
     * 保留上一次 panic 的值，调试器把上一次的 PC 当成本次的现场 —— 本文件上方
     * 已经写过「错误的 PC 比没有更糟」。
     */
    osl_panic_record_clear_fault_scene();
    g_panic_record.fault_kind = kind;
    cfsr = SCB->CFSR;
    g_panic_record.fault_cfsr = cfsr;
    g_panic_record.fault_hfsr = SCB->HFSR;
    /*
     * MMFAR / BFAR 只在对应 VALID 位置位时有效（ARMv7-M ARM：MMFSR.MMARVALID bit7、
     * BFSR.BFARVALID bit15）。IACCVIOL / INVSTATE / UNDEFINSTR 这一类根本不产生访问
     * 地址，此时抄下来的是未定义内容 —— 在 STM32F429 上实测读到的是寄存器**自身的
     * 地址**（MMFAR 记成 0xE000ED34、BFAR 记成 0xE000ED38），拿去查等于把排查方向
     * 指向 SCB。与本工程「错误的地址比没有更糟」是同一条原则：没有地址就记 0，
     * 让「没有」本身成为一条证据，原因由 CFSR 里的 VALID 位说明。
     */
    g_panic_record.fault_mmfar = ((cfsr & (1U << 7)) != 0U) ? SCB->MMFAR : 0U;
    g_panic_record.fault_bfar = ((cfsr & (1U << 15)) != 0U) ? SCB->BFAR : 0U;
    g_panic_record.fault_exc_return = exc_return;

    /* EXC_RETURN 的 bit2 选择异常帧所在的栈：0 = MSP，1 = PSP。
     * 两个值都是 naked 入口在压栈之前取的，见 fault_entry_stub 上面的说明。 */
    sp = ((exc_return & 0x4U) != 0U) ? psp : msp;
    g_panic_record.fault_sp = sp;

    /*
     * EXC_RETURN 的 bit4 决定帧类型：
     *   1 = 基本帧（8 字）：R0 在 +0x00、LR 在 +0x14、PC 在 +0x18；
     *   0 = 扩展帧（26 字）：硬件先把 S0..S15/FPSCR 压到低地址，
     *       R0 在 +0x48、LR 在 +0x5C、PC 在 +0x60。
     * M4F port 开了 FPU 且默认懒压栈：只要被中断的上下文用过浮点，硬件就压
     * 扩展帧。以前恒按 8 字取值，这时 fault_pc 里存的是 S6 —— 错误的 PC 比没有更糟。
     */
    frame_type = ((exc_return & 0x10U) != 0U) ? 1U : 2U;
    frame_offset = (frame_type == 1U) ? 0U : 0x48U;
    g_panic_record.fault_frame_type = frame_type;

    /* SP 必须留在 RAM 且整帧不越过栈顶，否则说明栈已经崩了，再去读只会二次 fault，
     * 宁可留空。边界取自链接脚本的 _sdata / _estack，不写死地址。
     *
     * 上界必须按**本次的帧类型**算，不能统一拿扩展帧的 0x68 去判：
     *   基本帧 frame_offset = 0x00，实际占 8 字 = 0x20；
     *   扩展帧 frame_offset = 0x48，实际占 0x48 + 0x20 = 0x68。
     * 统一按 0x68 判会漏掉一整类现场 —— 启动早期的 fault 恰恰落在栈很浅的地方：
     * MSP 从 _estack 向下只压了几十字，此时 sp 与栈顶只差 0x20..0x60，完全合法的
     * 基本帧被判成"栈已崩"、8 个帧字段全部留空。而 HAL_Init 阶段的 configASSERT、
     * SystemClock_Config 失败（码 4）正是"没有 PC 就查不下去"的场景 —— 留空等于
     * 把唯一的线索丢掉。
     */
    frame_need = frame_offset + (8U * 4U);
    if (sp >= (uint32_t)(uintptr_t)_sdata &&
        sp <= (uint32_t)(uintptr_t)_estack - frame_need) {
        frame = (uint32_t *)(sp + frame_offset);
        g_panic_record.fault_r0 = frame[0];
        g_panic_record.fault_r1 = frame[1];
        g_panic_record.fault_r2 = frame[2];
        g_panic_record.fault_r3 = frame[3];
        g_panic_record.fault_r12 = frame[4];
        g_panic_record.fault_lr = frame[5];
        g_panic_record.fault_pc = frame[6];
        g_panic_record.fault_xpsr = frame[7];
    }

    osl_panic_report(OSL_PANIC_HARDWARE_FAULT);
}

/*
 * 四个入口都是 naked：只把「本次是哪类 fault」放进 r3 就跳走，自己不做任何压栈。
 * 时间点很关键 —— `mov r0, lr` 必须在进入异常后**第一条**，那时 LR 还是硬件写入的
 * EXC_RETURN；一旦先执行过 BL，LR 就被改成返回地址。naked 同时保证 stub 里的
 * `mrs r1, msp` 读到的是还没被任何 prologue 动过的栈指针。
 */
#define FAULT_STR_(x) #x
#define FAULT_STR(x) FAULT_STR_(x)

#define DEFINE_FAULT_HANDLER(name, kind)                                        \
    void name(void) __attribute__((naked));                                     \
    void name(void)                                                             \
    {                                                                           \
        __asm volatile("movs r3, #" FAULT_STR(kind) "\n\t"                      \
                       "b fault_entry_stub\n\t");                               \
    }

DEFINE_FAULT_HANDLER(HardFault_Handler, FAULT_KIND_HARD)
DEFINE_FAULT_HANDLER(MemManage_Handler, FAULT_KIND_MEM)
DEFINE_FAULT_HANDLER(BusFault_Handler, FAULT_KIND_BUS)
DEFINE_FAULT_HANDLER(UsageFault_Handler, FAULT_KIND_USAGE)

/*
 * startup_stm32f429xx.s 的 Default_Handler 原本是 `b Infinite_Loop`：90 个没有实现的
 * 中断、以及向量表里未定义的槽位全落在那里，表现和硬故障一模一样——板子安静停住，
 * 什么都不留。现在 .s 里改成跳到这里：记录中断号后按 code 6 播报停机。
 * 中断号可以对照启动文件里的 .thumb_set 顺序，或直接看 SCB->ICSR 的 VECTACTIVE。
 */
void UnhandledIRQ_Handler(void)
{
    uint32_t irq = SCB->ICSR & SCB_ICSR_VECTACTIVE_Msk;
    uint32_t irqn;

    /* 全局屏蔽要早于下面两条写：只关 VECTACTIVE 那一个源，挡不住其它未实现外设。 */
    osl_panic_mask_all_irqs();
    /*
     * fault_kind 归故障族：上一次 HardFault 留下 fault_kind = 1 时，这一次的未实现
     * 中断现场会被读成「硬件框架帧故障」，归因方向直接错。整族清掉，只写中断号。
     */
    osl_panic_record_clear_fault_scene();
    g_panic_record.unhandled_irq = irq;

    /*
     * 先关掉这个中断源再播报。osl_panic_report 里的 taskDISABLE_INTERRUPTS 只把
     * BASEPRI 提到 configMAX_SYSCALL_INTERRUPT_PRIORITY(=0x50)，优先级 0..4 的中断
     * 仍然可以进来。如果引发本次异常的外设一直拉着中断线（最典型的是"没人清标志
     * 的未实现外设"），这里会被反复重入，把 MSP 压穿后变成二次 HardFault，
     * 三灯播报就永远闪不完。
     *
     * 索引必须先从**异常号**换算成 **IRQn**：ICSR.VECTACTIVE 给的是异常号
     * （16..105 才是外部 IRQ），而 NVIC->ICER[n] 的 n 是 IRQn >> 5，IRQn = 异常号 - 16。
     * 少减 16 就整体偏 16 位：异常号 53（IRQ37）会去清 ICER[1] 的 bit21（= IRQ53），
     * 而真正在拉线的 IRQ37 仍开着 —— 正是这一步要防的重入没有被挡住。
     * 写法对照 core_cm4.h 的 NVIC_DisableIRQ：索引取自 IRQn，不是异常号。
     *
     * 16 以下编号是系统异常（VECTACTIVE 只可能是真正的 IRQ，0..15 不会走到
     * Default_Handler），所以只对 IRQ 操作；上界取 16 + 90 = 106，与
     * PANIC_EXTI_IRQ_COUNT 同源，不再写 128 这种与芯片无关的魔法数。
     */
    if (irq >= 16U && irq < (16U + PANIC_EXTI_IRQ_COUNT)) {
        irqn = irq - 16U;
        NVIC->ICER[irqn >> 5U] = (uint32_t)1U << (irqn & 0x1FU);
        NVIC->ICPR[irqn >> 5U] = (uint32_t)1U << (irqn & 0x1FU);
    }

    osl_panic_report(OSL_PANIC_HARDWARE_FAULT);
}

/*
 * 码 7 的第二个来源：MSP 主栈越界（osl_boot.c 的 stack_guard_check）。
 *
 * 第一个来源 vApplicationStackOverflowHook 自己写 task / task_name；而
 * osl_panic_report() 的清理条件把码 7 归进「入口已把身份填好」那一类，因此
 * 不清任务族。这个前提对钩子成立、对 MSP 越界不成立 —— 后者在中断上下文里
 * 压穿主栈，根本拿不到任何任务身份。
 *
 * 所以这里先清、再报告，让「没有任务」本身成为一条证据（task == NULL、
 * task_name 为空串）。不清的后果就是读错方向：上一次 led_blink 栈溢出、
 * 这一次主栈压穿，现场记成「led_blink 又溢出」，task 还指向一个可能已失效的 TCB。
 *
 * 清理放在 mask 之后：BASEPRI 挡不住 HardFault / NMI，先关中断再写，
 * 两个来源之间不留可插进来的窗口（与 report 入口「先关中断再判重入」同一条约束）。
 */
void osl_panic_stack_guard_report(void)
{
    osl_panic_mask_all_irqs();
    g_panic_record.task = 0U;
    g_panic_record.task_name[0] = '\0';
    osl_panic_report(OSL_PANIC_STACK_OVERFLOW);
}