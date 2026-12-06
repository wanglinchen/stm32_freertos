#ifndef OSL_SYSCALLS_H
#define OSL_SYSCALLS_H

#include <stddef.h>

/*
 * libc / newlib 钩子与调试出口（实现全部在 osl/core/src/osl_syscalls.c）。
 *
 * 为什么必须声明在头里：这些是 libc 在链接期取用的符号，自己本来没有公共头
 * （_sbrk / __malloc_lock / _write 在 newlib 里是弱桩或内部分号），于是
 * "定义有、声明无"成了常态 —— 签名漂移（例如 _sbrk 的入参从 ptrdiff_t 改成
 * int）编译期一声不响，只有链接期/运行期才可能出问题。开启 -Wmissing-prototypes
 * 后它们正是被报出来的那批；在这里声明既拿回类型检查，也让"谁实现了哪个钩子"一处可见。
 *
 * 约束：这些符号只允许 osl_syscalls.c 定义一次；上层不得重复定义或改签名。
 * `__malloc_lock` / `__malloc_unlock` 用 newlib 的 `struct _reent` 前向声明，
 * 避免为了两个指针类型把整份 newlib 头拉进来。
 *
 * 与 osl_boot.h 的分界：那里是"启动期事实"（复位原因、启动阶段、IWDG、时基），
 * 这里是"libc 交界"（堆、malloc 锁、printf 出口）。两块互不引用，拆开之后
 * osl_boot.c 只剩启动状态机与时基。
 */
struct _reent;

void *_sbrk(ptrdiff_t incr);
void __malloc_lock(struct _reent *ptr);
void __malloc_unlock(struct _reent *ptr);
int _write(int file, char *ptr, int len);

/*
 * 调试出口：weak 定义在 osl_syscalls.c（默认不写外设）。fml_log 在启动 banner 时
 * 通过 osl_debug_uart_set_writer() 注册 bsl_serial_write_bytes；注册方向是
 * fml → osl + fml → bsl，bsl 不实现 osl 符号，也不 include 本头。
 */
int osl_debug_uart_write(const char *buf, int len);
void osl_debug_uart_set_writer(int (*writer)(const char *buf, int len));

#endif