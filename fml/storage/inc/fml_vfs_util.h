#ifndef FML_VFS_UTIL_H
#define FML_VFS_UTIL_H

#include <stdint.h>

/* 供 fml 内部 VFS 节点回调使用的 static inline 工具。
 * 放在 fml/storage/inc 只是为了让各功能模块能直接 include；不产生外部符号，
 * 不属于公开 API。 */

static inline unsigned fml_vfs_util_len(const char *text)
{
    unsigned len = 0U;

    if (text == 0) {
        return 0U;
    }
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

static inline int fml_vfs_util_text(char *buf, unsigned cap, const char *text)
{
    unsigned i;

    if (buf == 0 || cap == 0U || text == 0) {
        return -1;
    }
    for (i = 0U; text[i] != '\0'; i++) {
        if (i + 1U >= cap) {
            return -1;
        }
        buf[i] = text[i];
    }
    buf[i] = '\0';
    return 0;
}

static inline int fml_vfs_util_append(char *buf, unsigned cap, const char *text)
{
    unsigned pos;
    unsigned i;

    if (buf == 0 || cap == 0U || text == 0) {
        return -1;
    }
    pos = fml_vfs_util_len(buf);
    for (i = 0U; text[i] != '\0'; i++) {
        if (pos + i + 1U >= cap) {
            return -1;
        }
        buf[pos + i] = text[i];
    }
    buf[pos + i] = '\0';
    return 0;
}

static inline int fml_vfs_util_u32(char *buf, unsigned cap, uint32_t value)
{
    char digits[10];
    unsigned count = 0U;
    unsigned i;

    if (buf == 0 || cap == 0U) {
        return -1;
    }
    if (value == 0U) {
        if (cap < 2U) {
            return -1;
        }
        buf[0] = '0';
        buf[1] = '\0';
        return 0;
    }
    while (value != 0U && count < sizeof(digits)) {
        digits[count] = (char)('0' + (value % 10U));
        value /= 10U;
        count++;
    }
    if (count + 1U > cap) {
        return -1;
    }
    for (i = 0U; i < count; i++) {
        buf[i] = digits[count - 1U - i];
    }
    buf[count] = '\0';
    return 0;
}

static inline int fml_vfs_util_parse_u32(const char *text, uint32_t *out)
{
    uint32_t value = 0U;
    unsigned digits = 0U;

    if (text == 0 || out == 0 || text[0] == '\0') {
        return -1;
    }
    while (*text != '\0') {
        uint32_t digit;

        if (*text < '0' || *text > '9') {
            return -1;
        }
        digit = (uint32_t)(*text - '0');
        if (value > (0xFFFFFFFFU - digit) / 10U) {
            return -1;
        }
        value = (value * 10U) + digit;
        digits++;
        text++;
    }
    if (digits == 0U) {
        return -1;
    }
    *out = value;
    return 0;
}

static inline int fml_vfs_util_eq(const char *a, const char *b)
{
    unsigned i = 0U;

    if (a == 0 || b == 0) {
        return 0;
    }
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return 0;
        }
        i++;
    }
    return (a[i] == '\0' && b[i] == '\0') ? 1 : 0;
}

#endif
