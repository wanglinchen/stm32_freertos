/* WiFi 模组 AP6181（BCM43362，SDIO）枚举层：bsl_wifi.c
 *
 * 只做"这颗模组在不在、SDIO 认不认得出"这一段，不碰固件、不碰数据通路。
 * 总线的读写全部借 bsl_sd 的 SDIO 主控实现（同一块 SDIO 外设、同一组引脚），
 * 本文件只负责 SDIO 协议语义：节点是否存在、status 是不是 disabled、结果怎么呈现。
 */

#include "bsl_wifi.h"

#include "bsl_core.h"
#include "bsl_err.h"
#include "bsl_fdt.h"
#include "bsl_sd.h"

#include <stdint.h>

static void put_str(char *dst, unsigned cap, unsigned *pos, const char *s)
{
    unsigned i = 0U;

    if (dst == 0 || pos == 0 || s == 0) {
        return;
    }
    while (s[i] != '\0') {
        if (*pos + 1U < cap) {
            dst[(*pos)++] = s[i];
        }
        i++;
    }
    dst[*pos] = '\0';
}

static void put_hex(char *dst, unsigned cap, unsigned *pos, uint32_t v,
                    unsigned nibbles)
{
    static const char hex[] = "0123456789abcdef";
    unsigned n = nibbles;

    while (n > 0U) {
        n--;
        if (*pos + 1U < cap) {
            dst[(*pos)++] = hex[(v >> (n * 4U)) & 0xFU];
        }
    }
    dst[*pos] = '\0';
}

int bsl_wifi_probe(bsl_wifi_info_t *out)
{
    bsl_fdt_node_t node;
    bsl_sd_io_info_t io;
    bsl_sd_handle_t sd;
    const char *status;
    unsigned i;
    int rc;

    if (out == 0) {
        return (int)BSL_ERR_INVAL;
    }
    out->node_ok = 0U;
    out->node_disabled = 0U;
    out->present = 0U;
    out->rca = 0U;
    out->ocr = 0U;
    out->cis_ptr = 0U;
    for (i = 0U; i < 8U; i++) {
        out->cc[i] = 0U;
    }

    if ((bsl_err_t)bsl_fdt_init() != BSL_OK) {
        return (int)BSL_ERR_WIFI_NODE;
    }
    node = bsl_fdt_find(BSL_WIFI_COMPATIBLE, 0U);
    if (node == NULL) {
        return (int)BSL_ERR_WIFI_NODE;
    }
    out->node_ok = 1U;
    status = bsl_fdt_prop_string(node, "status");
    if (status != NULL && status[0] == 'd' && status[1] == 'i') {
        out->node_disabled = 1U;
    }

    /* 节点 disabled 是"本工程不启用它"的决定，不等于总线上没东西；
     * 探测只发只读命令（CMD0/5/3/7/52）并最后 CMD0 归还总线，可以照跑。 */
    sd = bsl_sd_open(0U);
    if (sd == 0) {
        return (int)BSL_ERR_WIFI_BUS;
    }
    rc = bsl_sd_handle_io_probe(sd, &io);
    if (rc != 0) {
        return (int)BSL_ERR_WIFI_BUS;
    }
    out->present = io.present;
    out->rca = io.rca;
    out->ocr = io.ocr;
    out->cis_ptr = io.cis_ptr;
    for (i = 0U; i < 8U; i++) {
        out->cc[i] = io.cc[i];
    }
    return 0;
}

void bsl_wifi_text(const bsl_wifi_info_t *info, char *dst, unsigned cap)
{
    unsigned pos = 0U;

    if (dst == 0 || cap == 0U) {
        return;
    }
    dst[0] = '\0';
    if (info == 0) {
        return;
    }
    if (info->node_ok == 0U) {
        put_str(dst, cap, &pos, "wifi: no dtb node");
        return;
    }
    if (info->present == 0U) {
        put_str(dst, cap, &pos, "wifi: no sdio device");
        return;
    }
    put_str(dst, cap, &pos, "wifi: io rca=");
    put_hex(dst, cap, &pos, info->rca, 4U);
    put_str(dst, cap, &pos, " cc=");
    put_hex(dst, cap, &pos, info->cc[0], 2U);
    put_hex(dst, cap, &pos, info->cc[1], 2U);
    put_hex(dst, cap, &pos, info->cc[2], 2U);
    put_str(dst, cap, &pos, " cis=");
    put_hex(dst, cap, &pos, info->cis_ptr, 6U);
}
