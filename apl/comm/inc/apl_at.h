#ifndef APL_AT_H
#define APL_AT_H

/*
 * AT 控制通道的 app 任务。任务只做两件事：初始化 fml_at、按 10 ms 周期
 * 把 USART1 RX 环形缓冲里的命令行交给 fml_at_poll()。
 */
int apl_at_register_task(void);

#endif
