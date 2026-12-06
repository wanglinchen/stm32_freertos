#ifndef FML_SHELL_H
#define FML_SHELL_H

/*
 * 功能层 shell：面向 /dev 设备节点的最小命令行。
 *
 * 输入来自 bsl_shell（USART3），输出也直接写回同一个口，不经过日志
 * 总开关/等级过滤。本层只做行缓冲、分词、命令分发和设备节点表；具体设备
 * 读写仍走 fml_led / fml_beep 和 bsl_key。
 *
 * 第一版命令：
 *   help
 *   ls /dev
 *   cat /dev/key/key1/state | /dev/led/r | /dev/beep/state | ...
 *   echo <value> > /dev/...
 *   write /dev/... <value>
 *
 * 设备节点表是静态的，不引入通用文件系统；后续加设备只扩 fml_shell.c 的
 * s_fml_shell_nodes[]。
 */

int fml_shell_init(void);
void fml_shell_poll(void);

#endif
