/* 宿主机单元测试入口：ut_main.c
 * 只跑纯逻辑模块；需要板子的那部分在 scripts/test/test.py（探针 + 串口回归）。
 */
#include "ut.h"

int main(void)
{
#ifdef UT_SHELL
    /* shell 组单独一个二进制：fml_shell.c 的构造函数会把 3 个 /dev/uart/shell
     * 节点注册进全局 vfs 表，和 fml_vfs 用例的表满/计数断言互相污染。 */
    test_fml_shell_io();
    test_fml_shell_repl();
#elif defined(UT_LOG)
    /* 日志环也单独编：fml_at / shell_cmd 的用例各自带 fml_log 桩，
     * 和真身放同一个二进制里必然重定义。 */
    test_fml_log_ring();
#elif defined(UT_CMD)
    /* 命令侧再单独编一个：它要 fml_vfs 真身 + 一组内存节点，
     * 而 shell 组里的 repl 用例把命令集换成了记录桩。 */
    test_fml_shell_cmd();
#elif defined(UT_KEY)
    /* 按键状态机单独编：它自带 bsl_key / fml_core 桩，
     * 和 fml_at 那组的 bsl_serial 桩互不相干，但都占 fml_core 的节点表。 */
    test_fml_key();
#elif defined(UT_HMI)
    /* LED/SN 单独编：它们的构造函数会往 vfs 表登记 5 个 /dev 节点，
     * 和 fml_vfs 用例的"表满/计数"断言互相污染；这里只要 fml_core/fml_vfs
     * 的登记桩，不需要真身。 */
    test_fml_hmi();
#elif defined(UT_UART)
    /* UART 环单独编：它带自己的 HAL 寄存器替身和 osl 临界区桩，
     * 和别的组（真 fml_vfs / 真的节点表）放一起必然撞符号。 */
    test_bsl_uart();
#else
#ifndef UT_ONLY_FDT
    test_fml_vfs();
    test_fml_at();
#endif
    test_bsl_fdt();
#endif
    return ut_report();
}