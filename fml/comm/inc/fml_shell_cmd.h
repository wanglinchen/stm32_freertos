#ifndef FML_SHELL_CMD_H
#define FML_SHELL_CMD_H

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
void fml_shell_cmd_logcat(const char *arg);

int fml_shell_logcat_active(void);
int fml_shell_logcat_poll(void);

#endif