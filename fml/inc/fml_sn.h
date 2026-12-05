#ifndef FML_SN_H
#define FML_SN_H

/* 板卡 SN：由芯片 UID 派生，规则见 fml_sn.c。
 * 形如 `F429-0048003C51013101`，固定 21 字符 + NUL。 */
#define FML_SN_LEN 22U

/* 返回只读的 SN 字符串（静态生命周期）。首次调用会自动生成，
 * 因此不依赖初始化顺序，构造期之后任何时候都能用。 */
const char *fml_sn_text(void);

#endif