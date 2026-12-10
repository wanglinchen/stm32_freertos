/* 参数分区接口：fml_cfg.h
 * 在 AT24C02 上做 A/B 双份 key-value 小分区，对外只暴露"按键名读/写"与体检文本；
 * 记录格式、CRC、哪一份生效都在实现里，调用方不感知 EEPROM 偏移。
 */

#ifndef FML_CFG_H
#define FML_CFG_H

#include <stdint.h>

/* 键名。改键名等于改对外契约：shell 的 cfg get/set 与 /dev/cfg 节点都按这三条走。
 * 返回值统一 0 成功、负错误码失败（透传 BSL 错误，解析错为 -1）。 */
int fml_cfg_init(void);

/* 读一个键的十进制文本，例如 "3"。键名未知返回 -1。 */
int fml_cfg_get_text(const char *name, char *buf, unsigned cap);

/* 写一个键：值按十进制解析并落盘（A/B 轮换 + 回读校验）。键名未知或值越界返回 -1。 */
int fml_cfg_set_text(const char *name, const char *value);

/* 一次列出全部键："loglevel=3 led=0 bootcnt=7"，给 /dev/cfg/list 与 cfg list 用。 */
int fml_cfg_list_text(char *buf, unsigned cap);

/* 恢复出厂默认并立即落盘。 */
int fml_cfg_reset(void);

/* 体检："ok seq=3 copy=A boot=7" / "blank"（还没写过）。 */
int fml_cfg_state_text(char *buf, unsigned cap);

/* 注册 /dev/cfg 节点；由构造函数调用，重复调用幂等。 */
void fml_cfg_register_node(void);

#endif /* FML_CFG_H */
