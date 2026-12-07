#ifndef FML_MAG_H
#define FML_MAG_H

/*
 * 三轴磁力计功能层：把 bsl_hmc5883l 的寄存器事实摊成 /dev/mag 下的节点。
 *
 * 只回答三个问题：这颗片子是谁（id）、三个轴现在读到多少（field，原始 int16，
 * 按芯片的 X/Z/Y 顺序）、配置与一次突发读是否都成立（selftest）。
 *
 * 航向解算、磁偏角、软硬铁补偿、单位换算（LSB → Ga）都不在这里——增益是可写
 * 配置，把 LSB 换成人话是使用者的知识；采样频率也由应用决定，本层不开任务。
 */

typedef struct fml_mag_dev *fml_mag_handle_t;

fml_mag_handle_t fml_mag_open(void);
int fml_mag_handle_init(fml_mag_handle_t self);
void fml_mag_register_node(void);
int fml_mag_selftest(void);

#endif /* FML_MAG_H */
