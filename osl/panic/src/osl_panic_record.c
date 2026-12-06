/* 故障记录：osl_panic_record.c
 * .noinit 里的 g_panic_record 与逐字段写入；复位后仍可读，是唯一的跨复位证据。
 */
#include "osl_panic_record.h"

#include <stddef.h>

/* ------------------------------------------------------------------------- */
/* 故障现场：钩子必须留下证据，否则板子只会“安静地不动”                      */
/* ------------------------------------------------------------------------- */
/*
 * 本文件只负责「记录」：.noinit 里的两个缓冲，以及往外写字段的三个入口。
 * 播报（三灯/蜂鸣）在 osl_panic.c，取帧在 osl_panic_fault.c —— 三者都不含
 * FreeRTOS.h，panic 路径不依赖内核头，也不走任何分配/格式化。
 */

/*
 * 放 .noinit 而不是 .bss：panic 记录是复位后唯一还剩的证据。
 * Reset_Handler 只清 _sbss.._ebss（链接脚本的 .noinit 段在 .bss 之外、NOLOAD），
 * 所以 IWDG 复位后重启时，上一次的 code / task_name / fault_pc 仍在 RAM 里。
 * 首次上电内容随机，因此一律以 magic 作为"这里真的有记录"的判据。
 */
volatile osl_panic_record_t g_panic_record __attribute__((section(".noinit")));
/*
 * 同样放 .noinit：_write 是 panic 播报之外唯一的调试出口（只把最近 64 B 抄进这里，
 * 既不打印也不走串口）。放 .bss 时 IWDG 复位后调试器连上来读到的是一片零，
 * 上一次运行最后写的那段就丢了——而这正是想看的东西。
 * 首次上电内容随机，没有 magic 可判，读到非零即视为上一次运行留下的。
 */
volatile char g_last_write[64] __attribute__((section(".noinit")));

/*
 * 尺寸下限是硬契约，不是建议值。osl_panic_record_note() 的前缀段
 * （'P' + code 一位 + ' ' + 'S' + seq 至多 4 位 + ' '）共 9 B 且**无条件写**，
 * 之后还要写 1 B 终止符 —— 缓冲小于 10 B 时写就越过末尾。
 *
 * 为什么这不是"最多截断几个字符"的小事：g_last_write 与 g_panic_record 同在
 * .noinit 段、紧邻排列（64 B 配置下实测 +0x64 恰好是 g_panic_record 的起点，
 * 中间没有对齐填充），而 osl_panic_record_t 的第一个字段就是 magic。越界那一字节
 * 会直接清掉 magic，让这条记录被读成"从未发生过"。缩到非 4 倍数尺寸时链接器
 * 会插入 0–3 B 对齐填充吸收越界 —— 但那是运气，不是保证。
 *
 * 所以用编译期断言把它钉在这里：尺寸被改小时构建就失败，而不是等到某一次
 * 真正的 panic 现场才暴露（panic 不返回、不可重试，那一次就是最后一次机会）。
 */
_Static_assert(sizeof(g_last_write) >= 10U,
               "g_last_write needs >= 10 bytes: 9-byte prefix + NUL");

/* 功能门槛：不截断任务名需要有 9 + 15 + 1 = 25 B（见 osl_panic_record_note 的 name 循环）。 */
_Static_assert(sizeof(g_last_write) >= 10U + (PANIC_TASK_NAME_MAX - 1U),
               "g_last_write needs >= 25 bytes: 9 prefix + 15 task name + NUL");

/*
 * 把一行定长摘要写进 .noinit 的 g_last_write。
 *
 * 为什么需要：这个 64 B 缓冲是本工程唯一的"复位后能读到上一轮现场"通道 ——
 * 没有串口、没有 SEGGER RTT、printf 家族也不在镜像里（nm 实测 printf /
 * vprintf / iprintf / puts / fwrite 一个都没有）。但它唯一的写入方 _write
 * 没有任何调用方，所以调试器连上来读到的永远是初值或上一轮的遗留值。
 * panic 是不返回的（末尾关中断自旋），摘要必须落在三灯播报之前，否则永远没机会写。
 *
 * 格式：P<code> S<seq> <task_name>，例如 "P7 S3 led_blink"。
 *   code 只占一位：>9 统一写成 9（P9 表示「9 及以上」，与真栈溢出的 P7 不同），
 *   原始值仍在 g_panic_record.code；
 *   seq 是同一故障反复复位后的累计次数，>1 说明不是一次性事件；
 *   task_name 最多抄 PANIC_TASK_NAME_MAX - 1 字节，不依赖它自带 '\0'。
 *
 * 参数用 const volatile：g_panic_record 整体是 volatile（它在 .noinit，取值必须
 * 真的从内存读，不能被优化成寄存器缓存），所以 task_name 退化成 volatile char[]。
 *
 * 全部手写拼接：调 snprintf 会把格式化引擎整个拉进镜像（text 一次涨几千字节），
 * 而这里只需要十进制与 ASCII。写入目标是 volatile char[]，每次写入都是字节写
 * ——原门禁据此判"有人在写"而不是"符号还在"，该判据已随 2026-11-22 删除。
 */
void osl_panic_record_note(uint32_t code, uint32_t seq,
                           const volatile char *name)
{
    uint32_t i = 0U;
    uint32_t value;
    uint32_t divisor;
    uint32_t digit;
    uint32_t name_chars = 0U;

    g_last_write[i++] = 'P';
    value = (code > 9U) ? 9U : code;
    g_last_write[i++] = (char)('0' + value);

    g_last_write[i++] = ' ';
    g_last_write[i++] = 'S';
    value = (seq > 9999U) ? 9999U : seq;
    divisor = 1000U;
    while ((divisor > 1U) && (value < divisor)) {
        divisor /= 10U;
    }
    while (divisor != 0U) {
        digit = value / divisor;
        g_last_write[i++] = (char)('0' + digit);
        value -= digit * divisor;
        divisor = (divisor == 1U) ? 0U : (divisor / 10U);
    }

    g_last_write[i++] = ' ';
    while ((name[name_chars] != '\0') &&
           (name_chars + 1U < PANIC_TASK_NAME_MAX) &&
           (i + 1U < (uint32_t)(sizeof(g_last_write)))) {
        g_last_write[i++] = name[name_chars];
        name_chars++;
    }
    g_last_write[i] = '\0';
}

/*
 * 把「故障族」字段整族清成无证据值。
 *
 * g_panic_record 在 .noinit：Reset_Handler 不清它，而 panic 之后板子必然复位。
 * 于是 magic 只能证明「这里有过一条记录」，证明不了「这些字段属于本次故障」——
 * 上一次 HardFault 的 fault_pc / fault_kind 会原地冒充这一次栈溢出或未实现中断的
 * 现场。本工程自己写过「错误的 PC 比没有更糟」，所以读不到就留 0。
 *
 * 必须是「一次清整族」，不许各入口各清几条：漏掉的那条就是旧值，而漏了哪条无法
 * 从现场反推。以下字段不在清理范围内 —— 它们是 osl_panic_report 统一落盘的
 * 「跨代际继承值」，清掉就等于丢历史：seq / magic / reset_cause / reset_csr /
 * ipsr / wd_sync_fail / heap_free_min / stack_free_min[] / stack_slot_err。
 */
void osl_panic_record_clear_fault_scene(void)
{
    g_panic_record.fault_kind = 0U;
    g_panic_record.fault_cfsr = 0U;
    g_panic_record.fault_hfsr = 0U;
    g_panic_record.fault_mmfar = 0U;
    g_panic_record.fault_bfar = 0U;
    g_panic_record.fault_exc_return = 0U;
    g_panic_record.fault_frame_type = 0U;
    g_panic_record.fault_sp = 0U;
    g_panic_record.fault_r0 = 0U;
    g_panic_record.fault_r1 = 0U;
    g_panic_record.fault_r2 = 0U;
    g_panic_record.fault_r3 = 0U;
    g_panic_record.fault_r12 = 0U;
    g_panic_record.fault_lr = 0U;
    g_panic_record.fault_pc = 0U;
    g_panic_record.fault_xpsr = 0U;
    g_panic_record.unhandled_irq = 0U;
}

/* 把任务名抄进 panic 记录。上限取调用方给的最大长度，且不超过 record 自己的
 * PANIC_TASK_NAME_MAX——两者独立：前者跟实际任务名收窄，后者是产物尺寸判据。 */
void osl_panic_record_copy_task_name(const char *name, uint32_t limit)
{
    uint32_t i;

    if (name == NULL) {
        return;
    }
    for (i = 0U; i + 1U < limit && i + 1U < PANIC_TASK_NAME_MAX; i++) {
        g_panic_record.task_name[i] = name[i];
        if (name[i] == '\0') {
            break;
        }
    }
    g_panic_record.task_name[i] = '\0';
}