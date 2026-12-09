#ifndef FML_SHELL_CMD_H
#define FML_SHELL_CMD_H

/* logcat 单独一个头/一个源：它是唯一带跨调用状态的命令（跟随标记 + 游标），
 * 声明与实现都在 fml_shell_logcat.{h,c}。这里转发一次，调用方
 * （fml_shell.c）不必同时 include 两个头。 */
#include "fml_shell_logcat.h"

/*
 * fml_shell 的命令集：help / pwd / cd / ls / cat·read / echo / write /
 * uname / uptime / clear / logcat。
 *
 * 由 fml_shell.c 的 shell_execute() 按首词分发；命令只拿已切好的参数指针，
 * 不认识行缓冲、光标与提示符，输出一律走 fml_shell_io.h。
 *
 * logcat 的跟随模式由 REPL 的 poll 驱动：active() 问"还在跟随吗"，
 * poll() 每周期推进一次，返回 1 表示用户按键结束跟随——收尾文案、
 * 行缓冲清理和提示符重画都留在 fml_shell.c，命令侧不碰编辑器状态。
 */

void fml_shell_cmd_help(void);
void fml_shell_cmd_pwd(void);
void fml_shell_cmd_cd(const char *arg);
void fml_shell_cmd_ls(int long_format, const char *arg);
void fml_shell_read_node(const char *path);
void fml_shell_cmd_echo(char *args);
void fml_shell_cmd_write_cmd(char *args);
void fml_shell_cmd_uname(void);
void fml_shell_cmd_uptime(void);
void fml_shell_cmd_clear(void);


#endif