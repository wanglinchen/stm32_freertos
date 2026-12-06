/* 最小 FDT 解析：bsl_fdt.c
 * 按 compatible 找节点、取 u32/string/cells、遍历子节点；刻意不做 reg 翻译与 overlay 合并。
 */
#include "bsl_fdt.h"
#include "bsl_err.h"

/* 显式带 stddef：本文件用到 NULL，但目标端此前是从别的头间接拿到的。
 * 宿主机单元测试（scripts/test/unit）单独编这个文件时就暴露了 —— 一个源文件
 * 不该依赖别人的 include 顺序。 */
#include <stddef.h>

/* Devicetree Specification v0.4 的扁平树（FDT）二进制格式。 */
#define FDT_MAGIC        0x00d00dfeedUL
#define FDT_BEGIN_NODE   0x00000001UL
#define FDT_END_NODE     0x00000002UL
#define FDT_PROP         0x00000003UL
#define FDT_NOP          0x00000004UL
#define FDT_END          0x00000009UL

/* 头部字段偏移（全部大端）。 */
#define FDT_HDR_MAGIC          0UL
#define FDT_HDR_TOTALSIZE      4UL
#define FDT_HDR_OFF_STRUCT     8UL
#define FDT_HDR_OFF_STRINGS    12UL
#define FDT_HDR_VERSION        20UL
#define FDT_HDR_SIZE_STRINGS   32UL
#define FDT_HDR_SIZE_STRUCT    36UL
#define FDT_HDR_BYTES          40UL
#define FDT_MIN_VERSION        17UL

#define FDT_MAX_DEPTH 8U

/* fire_dtb.s 里的 .incbin 标记。 */
extern const uint8_t bsl_dtb_start[];
extern const uint8_t bsl_dtb_end[];

static const uint8_t *s_base;
static const uint8_t *s_struct;
static const uint8_t *s_strings;
static uint32_t s_size_struct;
static uint32_t s_size_strings;
static int s_ready;

static uint32_t fdt_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t fdt_align4(uint32_t n)
{
    return (n + 3U) & ~3U;
}

/*
 * 有界字符串比较：`a` 只允许读到 `a_end`（不含）。FDT 字符串块是构建产物，
 * 但解析器不能把“字符串块里一定有 NUL”当成前提 —— 截断的 DTB 会让无界比较
 * 一路读到 .rodata 之外。`a_end` 之外一律视为不匹配；`a` 在界内没有 NUL 时也
 * 视为不匹配。
 */
static int fdt_streq(const uint8_t *a, const uint8_t *a_end, const void *pb)
{
    const char *b = (const char *)pb;

    if (a == NULL || b == NULL) {
        return 0;
    }
    while ((const uint8_t *)a < a_end) {
        if ((char)*a != *b || *a == 0U) {
            return (*a == 0U && *b == '\0');
        }
        a++;
        b++;
    }
    return 0;
}

/*
 * 节点名/属性名之后的 token 位置。`s_struct + s_size_struct` 是硬上界：节点名
 * 被截断、缺 NUL 时返回结构块末尾而不是继续读 DTB 外的内容。调用方的循环看到
 * `p == limit` 就自然结束。
 */
static const uint8_t *fdt_after_name(const uint8_t *node)
{
    const uint8_t *limit = s_struct + s_size_struct;
    uintptr_t start = (uintptr_t)s_struct;
    uintptr_t end = (uintptr_t)limit;
    uintptr_t p = (uintptr_t)node;

    if (p < start || p >= end) {
        return limit;
    }
    while ((const uint8_t *)p < limit && *(const uint8_t *)p != 0) {
        p++;
    }
    if ((const uint8_t *)p >= limit) {
        return limit;
    }
    p++; /* 跳过 NUL */
    p = (p + 3U) & ~(uintptr_t)3U;
    if (p > end) {
        return limit;
    }
    return (const uint8_t *)p;
}

/* 节点指针必须先落在结构块内；公开 API 的 node 参数可能来自旧表/调用方错误。 */
static int fdt_node_in_bounds(const uint8_t *node)
{
    uintptr_t start = (uintptr_t)s_struct;
    uintptr_t end = (uintptr_t)(s_struct + s_size_struct);
    uintptr_t p = (uintptr_t)node;

    return (p >= start && p < end);
}

/*
 * 初始化时把整棵 token 流走一遍。目的不是重复各查询函数里的边界判断，而是把
 * “树太深 / 结构不完整”变成 bsl_fdt_init() 的明确失败码：
 *   - 旧实现只在 bsl_fdt_find() 里判 depth >= FDT_MAX_DEPTH 并返回 NULL，
 *     调用方分不清“没有这个 compatible”还是“树太深”，会静默少设备；
 *   - 结构块最后 4 字节是 FDT_END 也不代表 token 流合法，嵌套 END_NODE 缺失
 *     同样会让后续查询读到错误层级。
 * 当前 DTB 的节点深度远小于 FDT_MAX_DEPTH；这里只拒绝畸形输入，不改上限。
 */
static bsl_err_t fdt_validate_tree(void)
{
    const uint8_t *p = s_struct;
    const uint8_t *end = s_struct + s_size_struct;
    unsigned depth = 0U;

    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_BEGIN_NODE) {
            const uint8_t *next;
            if (depth >= FDT_MAX_DEPTH) {
                return BSL_ERR_FDT_LAYOUT; /* 不静默截断层级 */
            }
            depth++;
            next = fdt_after_name(p);
            if (next == end) {
                return BSL_ERR_FDT_LAYOUT; /* 名字没有 NUL 或越界 */
            }
            p = next;
        } else if (tok == FDT_PROP) {
            uint32_t len;
            const uint8_t *val;

            if (depth == 0U || (uintptr_t)p + 8U > (uintptr_t)end) {
                return BSL_ERR_FDT_LAYOUT;
            }
            len = fdt_be32(p);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                return BSL_ERR_FDT_LAYOUT;
            }
            p = val + fdt_align4(len);
        } else if (tok == FDT_END_NODE) {
            if (depth == 0U) {
                return BSL_ERR_FDT_LAYOUT;
            }
            depth--;
        } else if (tok == FDT_END) {
            /* END 必须是最后一个 token，且此时已退回根层级。 */
            return (depth == 0U && p == end) ? BSL_OK : BSL_ERR_FDT_LAYOUT;
        } else if (tok != FDT_NOP) {
            return BSL_ERR_FDT_LAYOUT;
        }
    }
    return BSL_ERR_FDT_LAYOUT; /* 没有走到 FDT_END */
}

/* 属性值可能是 stringlist（多个 NUL 分隔的串），逐串比较。 */
static int fdt_value_has(const uint8_t *val, uint32_t len, const char *want)
{
    uint32_t i = 0U;

    while (i < len) {
        const uint8_t *s = val + i;
        uint32_t n = 0U;

        while (i + n < len && val[i + n] != 0U) {
            n++;
        }
        if (i + n >= len) {
            return 0; /* 最后一个字符串没有以 NUL 结束 */
        }
        if (fdt_streq(s, val + i + n + 1U, want)) {
            return 1;
        }
        i += n + 1U;
    }
    return 0;
}

int bsl_fdt_init(void)
{
    uintptr_t span;
    uint32_t total;
    uint32_t off_struct;
    uint32_t off_strings;
    uint32_t version;
    uint32_t size_struct;
    uint32_t size_strings;

    /*
     * 已校验过就直接返回。core 在调度器启动前初始化一次，之后 led / key /
     * beep 各自首次初始化还会再调。没有这个早退，每次调用都会把 s_ready
     * 清零并重扫整棵树；窗口内别的任务 find 会拿到 NULL，把「表已就绪」
     * 误判成「节点缺失」，led/key 直接进 1 s 失败循环。DTB 是常量符号，
     * 校验通过后没有再次变坏的可能，重扫没有收益。
     */
    if (s_ready != 0) {
        return BSL_OK;
    }

    /* 失败码与 bsl_err.h 对齐：
     * BSL_ERR_FDT_SHORT / MAGIC / TOTAL / VERSION / STRUCT / STRINGS / LAYOUT。
     * 校验失败时 s_ready 保持 0：调用方若忽略返回值，也不能继续用半份表。 */
    s_ready = 0;

    span = (uintptr_t)bsl_dtb_end - (uintptr_t)bsl_dtb_start;
    if (span < (uintptr_t)FDT_HDR_BYTES) {
        return BSL_ERR_FDT_SHORT;
    }
    s_base = bsl_dtb_start;
    if (fdt_be32(s_base + FDT_HDR_MAGIC) != FDT_MAGIC) {
        return BSL_ERR_FDT_MAGIC;
    }
    total = fdt_be32(s_base + FDT_HDR_TOTALSIZE);
    if ((total < FDT_HDR_BYTES) || ((uintptr_t)total > span)) {
        return BSL_ERR_FDT_TOTAL;
    }
    version = fdt_be32(s_base + FDT_HDR_VERSION);
    if (version < FDT_MIN_VERSION) {
        return BSL_ERR_FDT_VERSION;
    }
    off_struct = fdt_be32(s_base + FDT_HDR_OFF_STRUCT);
    off_strings = fdt_be32(s_base + FDT_HDR_OFF_STRINGS);
    size_struct = fdt_be32(s_base + FDT_HDR_SIZE_STRUCT);
    size_strings = fdt_be32(s_base + FDT_HDR_SIZE_STRINGS);

    /* 先判 off <= total，再做 total - off。否则 off=0xFFFFFFFC 时
     * total - off 在 u32 上回绕成很小/很大的值，size 校验会被凭空绕过。
     * 结构块还要求 4 字节对齐、至少能放下一个 FDT_END。 */
    if ((off_struct < FDT_HDR_BYTES) || (off_struct > total) ||
        ((off_struct & 3U) != 0U) || (size_struct < 4U) ||
        (size_struct > total - off_struct)) {
        return BSL_ERR_FDT_STRUCT;
    }
    if ((off_strings < FDT_HDR_BYTES) || (off_strings > total) ||
        ((off_strings & 3U) != 0U) ||
        (size_strings > total - off_strings)) {
        return BSL_ERR_FDT_STRINGS;
    }
    /* 结构块与字符串块必须首尾相接、不重叠；否则字符串块可能覆盖到 token。 */
    if (off_struct + size_struct > off_strings) {
        return BSL_ERR_FDT_LAYOUT;
    }
    /* 结构块最后 4 字节必须是 FDT_END，字符串块最后 1 字节必须是 NUL。 */
    if (fdt_be32(s_base + off_struct + size_struct - 4U) != FDT_END) {
        return BSL_ERR_FDT_STRUCT;
    }
    if ((size_strings > 0U) &&
        (s_base[off_strings + size_strings - 1U] != 0U)) {
        return BSL_ERR_FDT_STRINGS;
    }

    s_struct = s_base + off_struct;
    s_strings = s_base + off_strings;
    s_size_struct = size_struct;
    s_size_strings = size_strings;
    if (fdt_validate_tree() != BSL_OK) {
        return BSL_ERR_FDT_LAYOUT;
    }
    s_ready = 1;
    return BSL_OK;
}

bsl_fdt_node_t bsl_fdt_find(const char *compatible, unsigned index)
{
    const uint8_t *p;
    const uint8_t *end;
    const uint8_t *stack[FDT_MAX_DEPTH];
    const uint8_t *last = NULL;
    unsigned depth = 0U;
    unsigned found = 0U;

    if (s_ready == 0 || compatible == NULL) {
        return NULL;
    }
    p = s_struct;
    end = s_struct + s_size_struct;
    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_BEGIN_NODE) {
            if (depth >= FDT_MAX_DEPTH) {
                return NULL;
            }
            stack[depth] = p;
            depth++;
            /* 节点名字符串紧跟 BEGIN_NODE，必须跳过；否则名字字节会被当成
             * 下一个 token（空名字读出来是 0），循环立刻 break。
             * 2026-11-22 上板现场就是"所有 compatible 都查不到、六个设备
             * 全部 FAILED、串口零字节"的根因。 */
            p = fdt_after_name(p);
        } else if (tok == FDT_PROP) {
            uint32_t len;
            uint32_t nameoff;
            const uint8_t *val;

            if ((uintptr_t)p + 8U > (uintptr_t)end) {
                break;
            }
            len = fdt_be32(p);
            nameoff = fdt_be32(p + 4U);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                break;
            }

            p = val + fdt_align4(len);
            if (depth == 0U || nameoff >= s_size_strings) {
                continue;
            }
            if (!fdt_streq(s_strings + nameoff, s_strings + s_size_strings,
                           "compatible")) {
                continue;
            }
            if (!fdt_value_has(val, len, compatible)) {
                continue;
            }
            if (stack[depth - 1U] != last) {
                last = stack[depth - 1U];
                if (found == index) {
                    return stack[depth - 1U];
                }
                found++;
            }
        } else if (tok == FDT_END_NODE) {
            if (depth == 0U) {
                break;
            }
            depth--;
        } else if (tok != FDT_NOP) {
            /* FDT_END 或非法 token：树结束。 */
            break;
        }
    }
    return NULL;
}

bsl_fdt_node_t bsl_fdt_child(bsl_fdt_node_t node, unsigned index)
{
    const uint8_t *p;
    const uint8_t *end;
    unsigned depth = 0U;
    unsigned seen = 0U;

    if (s_ready == 0 || node == NULL || !fdt_node_in_bounds((const uint8_t *)node)) {
        return NULL;
    }
    p = fdt_after_name((const uint8_t *)node);
    end = s_struct + s_size_struct;
    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_BEGIN_NODE) {
            if (depth == 0U) {
                if (seen == index) {
                    return p;
                }
                seen++;
            }
            depth++;
            /* 同 find：不跳过名字，第一个子节点之后的所有兄弟都会被漏掉
             * （leds/keys 只有 1 个子节点、其余解析条目全丢）。 */
            p = fdt_after_name(p);
        } else if (tok == FDT_PROP) {
            uint32_t len;
            const uint8_t *val;

            /* 属性头 8 B 与属性值都必须落在结构块内。DTB 是构建产物、当前可信，
             * 但读取器一旦遇到损坏的块就会把 .rodata 里任意内容当成 token 流，
             * 结果是"能跑、但设备事实随机"——比直接判失败更难查。 */
            if ((uintptr_t)p + 8U > (uintptr_t)end) {
                break;
            }
            len = fdt_be32(p);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                break;
            }
            p = val + fdt_align4(len);
        } else if (tok == FDT_END_NODE) {
            if (depth == 0U) {
                break;
            }
            depth--;
        } else if (tok != FDT_NOP) {
            break;
        }
    }
    return NULL;
}

unsigned bsl_fdt_child_count(bsl_fdt_node_t node)
{
    const uint8_t *p;
    const uint8_t *end;
    unsigned depth = 0U;
    unsigned count = 0U;

    if (s_ready == 0 || node == NULL || !fdt_node_in_bounds((const uint8_t *)node)) {
        return 0U;
    }
    p = fdt_after_name((const uint8_t *)node);
    end = s_struct + s_size_struct;
    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_BEGIN_NODE) {
            if (depth == 0U) {
                count++;
            }
            depth++;
            p = fdt_after_name(p);   /* 同 find：跳过名字才能继续数下一个兄弟 */
        } else if (tok == FDT_PROP) {
            uint32_t len;
            const uint8_t *val;

            /* 属性头 8 B 与属性值都必须落在结构块内。DTB 是构建产物、当前可信，
             * 但读取器一旦遇到损坏的块就会把 .rodata 里任意内容当成 token 流，
             * 结果是"能跑、但设备事实随机"——比直接判失败更难查。 */
            if ((uintptr_t)p + 8U > (uintptr_t)end) {
                break;
            }
            len = fdt_be32(p);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                break;
            }
            p = val + fdt_align4(len);
        } else if (tok == FDT_END_NODE) {
            if (depth == 0U) {
                break;
            }
            depth--;
        } else if (tok != FDT_NOP) {
            break;
        }
    }
    return count;
}

/* 在节点自身（不含子树）里找属性，返回值的起点并回填长度。 */
static const uint8_t *fdt_find_prop(bsl_fdt_node_t node, const char *name, uint32_t *len_out)
{
    const uint8_t *p;
    const uint8_t *end;

    if (s_ready == 0 || node == NULL || name == NULL ||
        !fdt_node_in_bounds((const uint8_t *)node)) {
        return NULL;
    }
    p = fdt_after_name((const uint8_t *)node);
    end = s_struct + s_size_struct;
    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_PROP) {
            uint32_t len;
            uint32_t nameoff;
            const uint8_t *val;

            if ((uintptr_t)p + 8U > (uintptr_t)end) {
                break;
            }
            len = fdt_be32(p);
            nameoff = fdt_be32(p + 4U);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                break;
            }
            p = val + fdt_align4(len);
            if (nameoff < s_size_strings &&
                fdt_streq(s_strings + nameoff, s_strings + s_size_strings, name)) {
                *len_out = len;
                return val;
            }
        } else if (tok == FDT_BEGIN_NODE || tok == FDT_END_NODE) {
            break;
        } else if (tok != FDT_NOP) {
            break;
        }
    }
    return NULL;
}

int bsl_fdt_prop_u32(bsl_fdt_node_t node, const char *name, uint32_t *out)
{
    uint32_t len = 0U;
    const uint8_t *val = fdt_find_prop(node, name, &len);

    if (val == NULL || len < 4U || out == NULL) {
        return 0;
    }
    *out = fdt_be32(val);
    return 1;
}

const char *bsl_fdt_prop_string(bsl_fdt_node_t node, const char *name)
{
    uint32_t len = 0U;
    uint32_t i;
    const uint8_t *val = fdt_find_prop(node, name, &len);

    if (val == NULL || len == 0U) {
        return NULL;
    }
    /* stringlist 的第一个串也必须在本属性长度内以 NUL 结束；否则返回的指针
     * 会让调用方读到下一个属性/结构块。 */
    for (i = 0U; i < len; i++) {
        if (val[i] == 0U) {
            return (const char *)val;
        }
    }
    return NULL;
}

unsigned bsl_fdt_prop_cells(bsl_fdt_node_t node, const char *name, uint32_t *out, unsigned want)
{
    uint32_t len = 0U;
    const uint8_t *val = fdt_find_prop(node, name, &len);
    unsigned cells;
    unsigned i;

    if (val == NULL || out == NULL) {
        return 0U;
    }
    /* 属性长度不是 4 的整数倍时不能静默截断：畸形 DTB 里少读一个 cell 会让
     * 上层把错位的数据当成端口/引脚。 */
    if ((len & 3U) != 0U) {
        return 0U;
    }
    cells = (unsigned)(len / 4U);
    if (cells > want) {
        cells = want;
    }
    for (i = 0U; i < cells; i++) {
        out[i] = fdt_be32(val + (i * 4U));
    }
    return cells;
}

const char *bsl_fdt_node_name(bsl_fdt_node_t node)
{
    const uint8_t *limit = s_struct + s_size_struct;
    uintptr_t start = (uintptr_t)s_struct;
    uintptr_t end = (uintptr_t)limit;
    uintptr_t p = (uintptr_t)node;

    if (s_ready == 0 || node == NULL || p < start || p >= end) {
        return NULL;
    }
    /* 名字必须以 NUL 结尾且落在结构块内；只靠 fdt_after_name 的返回值无法
     * 区分“正常空名”和“扫到 limit 仍没有 NUL”。 */
    while (p < end && *(const uint8_t *)p != 0U) {
        p++;
    }
    if (p >= end) {
        return NULL;
    }
    return (const char *)node;
}

int bsl_fdt_prop_flag(bsl_fdt_node_t node, const char *name)
{
    uint32_t len = 0U;
    const uint8_t *val = fdt_find_prop(node, name, &len);

    if (val == NULL) {
        return 0;                       /* 属性不存在 → 假 */
    }
    if (len == 0U) {
        return 1;                       /* 布尔写法 `active-low;` → 真 */
    }
    if (len != 4U) {
        return 0;                       /* 形态不认识就不猜（多 cell 不是 flag） */
    }
    /* `active-low = <0>` 是显式的假。只判"属性在不在"会把 <0> 读成真，
     * 极性整体反相 —— LED 全亮变全灭，且没有任何读数指向这里。 */
    return fdt_be32(val) != 0U;
}

bsl_fdt_node_t bsl_fdt_by_phandle(uint32_t phandle)
{
    const uint8_t *p;
    const uint8_t *end;
    const uint8_t *stack[FDT_MAX_DEPTH];
    unsigned depth = 0U;

    if (s_ready == 0) {
        return NULL;
    }
    p = s_struct;
    end = s_struct + s_size_struct;
    while ((uintptr_t)p + 4U <= (uintptr_t)end) {
        uint32_t tok = fdt_be32(p);
        p += 4U;

        if (tok == FDT_BEGIN_NODE) {
            if (depth >= FDT_MAX_DEPTH) {
                return NULL;
            }
            stack[depth] = p;
            depth++;
            /* 节点名字符串紧跟 BEGIN_NODE，必须跳过；否则名字字节会被当成
             * 下一个 token（空名字读出来是 0），循环立刻 break。
             * 2026-11-22 上板现场就是"所有 compatible 都查不到、六个设备
             * 全部 FAILED、串口零字节"的根因。 */
            p = fdt_after_name(p);
        } else if (tok == FDT_PROP) {
            uint32_t len;
            uint32_t nameoff;
            const uint8_t *val;

            if ((uintptr_t)p + 8U > (uintptr_t)end) {
                break;
            }
            len = fdt_be32(p);
            nameoff = fdt_be32(p + 4U);
            val = p + 8U;
            if (fdt_align4(len) > (uint32_t)((uintptr_t)end - (uintptr_t)val)) {
                break;
            }

            p = val + fdt_align4(len);
            if (depth == 0U || nameoff >= s_size_strings || len < 4U) {
                continue;
            }
            if (fdt_streq(s_strings + nameoff, s_strings + s_size_strings,
                          "phandle") && fdt_be32(val) == phandle) {
                return stack[depth - 1U];
            }
        } else if (tok == FDT_END_NODE) {
            if (depth == 0U) {
                break;
            }
            depth--;
        } else if (tok != FDT_NOP) {
            break;
        }
    }
    return NULL;
}
