#ifndef FML_LCD_H
#define FML_LCD_H

/* 显示功能层：fml_lcd.h
 * 把 LTDC 摊成 /dev/lcd 下的节点：状态、时序参数、整屏填色、彩条、背光、寄存器。
 * 不做字符/图形绘制，也不做双缓冲同步 —— 那些属于 apl。
 */

#include "bsl_ltdc.h"

typedef struct fml_lcd_dev *fml_lcd_handle_t;

fml_lcd_handle_t fml_lcd_open(void);
int fml_lcd_selftest(void);
void fml_lcd_register_node(void);

#endif /* FML_LCD_H */
