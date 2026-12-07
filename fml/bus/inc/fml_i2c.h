#ifndef FML_I2C_H
#define FML_I2C_H

/*
 * I2C 总线体检：把"这条总线上到底挂了谁"变成可读的一行文本。
 *
 * 动机很具体：新驱动接上去读不到 WHO_AM_I 时，第一件事要分清"器件不在"
 * 与"器件在但地址/时序不对"。EEPROM 在 0x50 有应答只能证明总线活着，
 * 不能证明传感器区也有件；反过来，扫到 0x1E/0x3C/0x68 而没有 0x50，
 * 说明是总线被别的器件占着。scan 就是这一步的判据。
 *
 * 只读、只发地址不读写寄存器：探测用 bsl_i2c_handle_probe()，任一步 NACK
 * 都算"该地址无人"，不会对器件产生副作用。
 */

typedef struct fml_i2c_dev *fml_i2c_handle_t;

void fml_i2c_register_node(void);

/* 扫 7 位地址 0x08–0x77，把有应答的写成 "0x50 0x68 " 形式（末尾带空格）；
 * 一个都没有写 "none"。缓冲不足时截断，返回写入字节数。 */
int fml_i2c_scan(char *buf, unsigned cap);

#endif /* FML_I2C_H */
