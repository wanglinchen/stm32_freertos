#ifndef FML_ALS_H
#define FML_ALS_H

/*
 * 光感/接近/红外功能层：把 bsl_ap3216c 的一次 6 字节样本摊成 /dev/als 下的节点。
 *
 * 只回答"现在读到多少"：light（ALS 原始 u16）、prox（PS 原始 u16）、ir（IR 原始 u16）、
 * state（present / absent）、selftest（一次样本读成功为 1）。
 *
 * 照度换算（lux）、接近阈值判定、手势识别都不在这里：阈值和使用场景是应用的决定，
 * 驱动只负责把同一时刻的三组原始值交出来。
 */

typedef struct fml_als_dev *fml_als_handle_t;

fml_als_handle_t fml_als_open(void);
int fml_als_handle_init(fml_als_handle_t self);
void fml_als_register_node(void);
int fml_als_selftest(void);

#endif /* FML_ALS_H */
