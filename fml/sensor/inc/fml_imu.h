#ifndef FML_IMU_H
#define FML_IMU_H

#include "bsl_err.h"

/*
 * 六轴 IMU（MPU6050）功能层：把 bsl_mpu6050 的寄存器级事实摊成"一属性一节点"，
 * 挂到 /dev/imu 下：state（在位）、who-am-i（芯片身份）、accel / gyro / temp
 * （一次突发读的原始读数）、selftest（身份 + 读数两件事都成立）。
 *
 * 不做（有意）：姿态解算、零偏标定、单位换算、采样任务。本模块不占任务槽，
 * 采样由使用者按需调用 fml_imu_handle_read_axes()；这样"要不要 100 Hz 的 IMU
 * 任务"是应用层的决定，不是驱动层强加的。
 */

typedef struct fml_imu_dev *fml_imu_handle_t;

fml_imu_handle_t fml_imu_open(void);
void fml_imu_register_node(void);

int fml_imu_handle_init(fml_imu_handle_t self);
int fml_imu_selftest(void);

#endif /* FML_IMU_H */
