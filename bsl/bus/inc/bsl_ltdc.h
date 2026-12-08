#ifndef BSL_LTDC_H
#define BSL_LTDC_H

/* 板级显示控制器（LTDC）：bsl_ltdc.h
 * 只负责"把一块 RGB565 帧缓冲稳定地扫到并行 RGB 总线上"：PLLSAI 像素时钟、
 * 时序寄存器、Layer1、背光 GPIO。不做画点/画线/字体/RGB888，也不做双缓冲同步，
 * 那些属于上层（apl）。帧缓冲地址与时序全部来自 DTB。
 */

#include <stdint.h>

#define BSL_LTDC_MAX_INSTANCES 1U

/* 像素格式：目前只落 RGB565（16 位，2 字节/像素）。 */
#define BSL_LTDC_FMT_RGB565 0x2U

typedef struct bsl_ltdc_dev *bsl_ltdc_handle_t;

bsl_ltdc_handle_t bsl_ltdc_open(unsigned index);
int bsl_ltdc_handle_init(bsl_ltdc_handle_t self);

uint32_t bsl_ltdc_handle_width(bsl_ltdc_handle_t self);
uint32_t bsl_ltdc_handle_height(bsl_ltdc_handle_t self);
uint32_t bsl_ltdc_handle_pclk_hz(bsl_ltdc_handle_t self);
uint32_t bsl_ltdc_handle_fb_addr(bsl_ltdc_handle_t self);
uint32_t bsl_ltdc_handle_fb_bytes(bsl_ltdc_handle_t self);

/* 整屏填单色（RGB565）。这两条都会真写帧缓冲，调用方必须先确认 SDRAM 可用 ——
 * init 里已经查过一遍，这里只在 ready 时放行。 */
int bsl_ltdc_handle_clear(bsl_ltdc_handle_t self, uint16_t rgb565);
int bsl_ltdc_handle_color_bars(bsl_ltdc_handle_t self);

/* 背光：PD7 经 R166 拉 J32 的 12 V 使能，高电平点亮。上电默认关，避免屏上显示
 * 帧缓冲里还没清掉的随机内容。 */
int bsl_ltdc_handle_set_backlight(bsl_ltdc_handle_t self, uint32_t on);
uint32_t bsl_ltdc_handle_backlight(bsl_ltdc_handle_t self);

/* 寄存器快照：GCR SSCR BPCR AWCR TWCR L1CR L1PFCR L1CFBAR L1CFBLR L1CFBLNR */
#define BSL_LTDC_REGS_COUNT 10U
int bsl_ltdc_handle_regs(bsl_ltdc_handle_t self, uint32_t *out, unsigned count);

#endif /* BSL_LTDC_H */

