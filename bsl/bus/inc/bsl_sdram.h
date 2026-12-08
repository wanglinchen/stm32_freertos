#ifndef BSL_SDRAM_H
#define BSL_SDRAM_H

/* 片内 FMC 的 SDRAM 控制器：bsl_sdram.h
 * 控制器（FMC Bank5/6）在片内，颗粒（W9825G6KH-6 / IS42S16400J）在板外。
 * 引脚、容量、行/列/体位宽、时钟分频与七个时序参数全部来自 DTB —— 换颗粒或换板
 * 只改 dts 一行，本层不写引脚常量、也不写死时序。
 *
 * 没有 ID 寄存器可读：SDRAM 是"哑"器件，身份只能靠"按这套几何与时序写进去、
 * 再原样读回来"证明。所以判据就是图案自检，不造 id()。
 */

#include "bsl_err.h"

#include <stdint.h>

#define BSL_SDRAM_MAX_INSTANCES 1U
#define BSL_SDRAM_NO_ERROR 0xFFFFFFFFU

typedef struct bsl_sdram_dev *bsl_sdram_handle_t;

/* 配 FMC + 走完上电时序（时钟使能 → 预充电全部 → 自动刷新 ×8 → 装载模式寄存器 → 刷新计数）。
 * 只在第一次真做，之后调只回报上次结果。**不访存**：颗粒没贴或时序不对时，
 * 一次访存就可能把 FMC 的 AHB 事务挂死，整片停住。 */
bsl_err_t bsl_sdram_handle_init(bsl_sdram_handle_t self);

/* 真碰一次内存窗口：按地址派生图案写读比对，结果记进 present/errors。
 * 只在人显式要求验证时调（/dev/sdram/verify），不在启动路径上。 */
int bsl_sdram_handle_verify(bsl_sdram_handle_t self);

/* DTB 声明的容量（字节）。未 init 时为 0。 */
uint32_t bsl_sdram_handle_size(bsl_sdram_handle_t self);

/* 1 = 已通过图案自检（这套几何与时序在这颗颗粒上成立）。 */
int bsl_sdram_handle_present(bsl_sdram_handle_t self);

/* 把控制器里真正落下去的那几个寄存器抄出来（SDCR/SDTR/SDRTR/SDSR）。
 * 现场判"到底配成什么样"只能靠寄存器回读：dts 写对了不等于寄存器写对了，
 * 中间还有引脚组解析、字段编码两道会改值的手。buf 至少 32 字节。 */
bsl_err_t bsl_sdram_handle_regs(bsl_sdram_handle_t self, uint32_t out[4]);

/* 首个失配偏移；全对返回 0xFFFFFFFF。现场靠它区分"整片不通"（0）与
 * "某根地址线粘连"（非 0 且是页对齐的倍数）。 */
uint32_t bsl_sdram_handle_errors(bsl_sdram_handle_t self);

bsl_sdram_handle_t bsl_sdram_open(unsigned index);
void bsl_sdram_register_node(void);

#endif /* BSL_SDRAM_H */
