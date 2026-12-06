/* 故障播报的 fml 入口：fml_panic.c
 * 先倒 panic 环（一次性机会），再转 osl 的唯一播报实现；码表只有一份在 osl。
 */
#include "fml_panic.h"

#include "fml_log.h"
#include "osl_panic.h"

/*
 * 故障播报的 fml 入口。
 *
 * 码表只有一份，在 osl/inc/osl_panic.h，osl 与 fml 都调用 osl_panic_report()。
 * 本层不再自己实现闪灯：以前这里用“同步闪 N 次 + 常亮”，而 osl 用“逐位二进制 +
 * 全亮”，两套码表的 1 和 2 直接撞码（osl 1 = 栈溢出，fml 1 = 调度器起不来），
 * 现场看到闪 1 次分不出来源。现在播报方式唯一，来源靠 g_panic_record 区分。
 *
 * 本函数永不返回：三灯播报后进入 1 Hz 蜂鸣提醒，关中断自旋，直到 IWDG
 * 的 32.7 s 超时复位。关中断是必需的 —— 它可能从任务上下文调用
 * （例如后续应用任务创建失败），调度器还活着时其它任务下一拍就可能改写灯态，
 * 故障证据当场消失。
 */
void fml_panic(unsigned code)
{
    /* 先把环形里保留的日志倒出来：report 之后是关中断自旋（若要等 IWDG 复位
     * 才恢复），没有第二次机会。这一步必须在最前 —— 导致故障的那几行比故障码
     * 本身更能定位问题。 */
    fml_log_dump_ring();
    osl_panic_report((osl_panic_code_t)code);
}
