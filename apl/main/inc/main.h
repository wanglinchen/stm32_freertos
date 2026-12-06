#ifndef APL_MAIN_H
#define APL_MAIN_H

/*
 * 应用层入口：main.h
 *
 * 声明就这一条 —— `main.c` 里也只有这一个外部可见函数。`main.h` 存在的理由不是
 * "给 main 一个头"，而是让入口也遵守全局约定：`.c` 与 `.h` 一一对应、`.c` 的
 * 第一个 include 是自己的头（`check` 的形状判据对每个 TU 一视同仁，入口没有
 * 豁免）。`apl/main` 只放入口，`apl/core` 放任务链表与核心初始化。
 *
 * 启动顺序与失败码（`g_boot_stage` 的粘滞写入口径）见 `.skills/工程规格.md`
 * 的「四、运行时与驱动 → 启动顺序」。
 */

int main(void);

#endif