#include "fml_class.h"

#include "fml_vfs.h"
#include "fml_vfs_util.h"

/* 类名缩写：短到 7 个类能在一行内列全（`cat` 的缓冲只有 80 B）。 */
static const char *const s_fml_class_names[FML_CLASS_COUNT] = {
    "core",
    "hmi",
    "comm",
    "stor",
    "sens",
    "disp",
    "audio",
};

/* 类名与计数只在 /dev/class 的 read 回调里用。刻意保持 static：
 * 对外暴露成公开 API 而没有外部调用者时，`-Os` 会把它内联进唯一调用点、
 * 定义段随后被 `--gc-sections` 丢掉，check 的 API 面判据当场报"假 API"。
 * 上层要按类遍历，走 `fml_vfs_at(i)->cls` 即可，不需要这两个便利函数。 */
static const char *fml_class_name(fml_class_t cls)
{
    if ((unsigned)cls >= (unsigned)FML_CLASS_COUNT) {
        return "?";
    }
    return s_fml_class_names[(unsigned)cls];
}

static unsigned fml_class_count(fml_class_t cls)
{
    unsigned i;
    unsigned n = 0U;

    if ((unsigned)cls >= (unsigned)FML_CLASS_COUNT) {
        return 0U;
    }
    for (i = 0U; i < fml_vfs_count(); i++) {
        const fml_vfs_node_t *node = fml_vfs_at(i);

        if (node != 0 && node->cls == cls) {
            n++;
        }
    }
    return n;
}

/* ---- /dev/class：按类汇总节点数 ----
 * 格式：`core4 hmi10 comm1 stor3`，只列非空类，空类不占位。
 * 单类最多 3 位数（节点数不会超过 FML_VFS_MAX_NODES），整串最长约 50 B。 */
static int fml_class_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    unsigned cls;
    int seen = 0;

    (void)ctx;
    (void)arg;
    if (buf == 0 || cap == 0U) {
        return -1;
    }
    buf[0] = '\0';
    for (cls = 0U; cls < (unsigned)FML_CLASS_COUNT; cls++) {
        char num[8];
        unsigned n = fml_class_count((fml_class_t)cls);

        if (n == 0U) {
            continue;
        }
        if (fml_vfs_util_u32(num, sizeof(num), n) != 0) {
            return -1;
        }
        if (seen != 0 && fml_vfs_util_append(buf, cap, " ") != 0) {
            return -1;
        }
        if (fml_vfs_util_append(buf, cap, fml_class_name((fml_class_t)cls)) != 0) {
            return -1;
        }
        if (fml_vfs_util_append(buf, cap, num) != 0) {
            return -1;
        }
        seen = 1;
    }
    if (seen == 0) {
        return fml_vfs_util_text(buf, cap, "none");
    }
    return 0;
}

static const fml_vfs_node_t s_fml_class_vfs_node = {
    "/dev/class", "r", "node count by class",
    fml_class_vfs_read, 0,
    0, 0, 17, FML_CLASS_CORE,
};

static void __attribute__((constructor)) fml_class_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_class_vfs_node);
}
