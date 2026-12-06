#ifndef FML_SHELL_LOGCAT_H
#define FML_SHELL_LOGCAT_H

/*
 * shell 的 logcat 命令：把 fml 日志缓冲（2 KB）喂到 shell 口。
 *
 * 与其它命令分开成文件/头，是因为它是命令集里唯一带跨调用状态的：
 * 一个跟随标记 + 一个游标，生命周期跨多条命令，由 REPL 的 poll 驱动。
 *
 *   fml_shell_cmd_logcat()  —— `logcat` / `logcat -d` / `logcat -c`
 *   fml_shell_logcat_active() 问"还在跟随吗"（REPL 每周期先问这一句）
 *   fml_shell_logcat_poll()   推进一周期，返回 1 表示用户按键结束跟随
 *
 * 收尾文案、行缓冲清理和提示符重画都留在 fml_shell.c，命令侧不碰编辑器状态。
 */

/* arg 为 0 或指向已切好的参数（可能为 NULL）。语义照 Android logcat：
 * 不带参数 = 补已有缓冲后持续跟随；`-d` 只补一次；`-c` 清空。 */
void fml_shell_cmd_logcat(const char *arg);

/* 1 = 仍在跟随；0 = 已结束（或从未开始）。 */
int fml_shell_logcat_active(void);

/* 跟随模式：每周期续吐新日志；读到任意键就结束跟随并清空 RX 残留。
 * 返回 1 表示"用户按了键"，由 fml_shell.c 负责收尾。 */
int fml_shell_logcat_poll(void);

#endif /* FML_SHELL_LOGCAT_H */