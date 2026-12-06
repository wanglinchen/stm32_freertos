/* 固件版本常量：fml_version.c
 * 由构建脚本在编译命令行用 -D 注入（不生成任何头文件），
 * 直接 `make all` 而没有版本定义时退化为 unknown，避免编译中断。 */
#include "fml_version.h"
#include "fml_vfs.h"

#include "fml_vfs_util.h"

#define FML_STR_(x) #x
#define FML_STR(x) FML_STR_(x)

#ifdef FML_FW_VERSION
#define FML_FW_PROJECT_TEXT FML_STR(FML_FW_PROJECT)
#define FML_FW_DATE_TEXT FML_STR(FML_FW_DATE)
#define FML_FW_VERSION_TEXT FML_STR(FML_FW_VERSION)
#define FML_FW_ID_VALUE ((uint32_t)FML_FW_ID)
#else
#define FML_FW_PROJECT_TEXT "unknown"
#define FML_FW_DATE_TEXT "unknown"
#define FML_FW_VERSION_TEXT "unknown"
#define FML_FW_ID_VALUE 0U
#endif

const volatile fml_version_t g_fml_version = {
    FML_FW_PROJECT_TEXT,
    FML_FW_DATE_TEXT,
    FML_FW_ID_VALUE,
    FML_FW_VERSION_TEXT,
};

/* 回读记录：镜像里唯一带固定前缀的版本事实，放在独立段 `.fw_version`（链接脚本 KEEP）。
 * 布局固定为 `FMLVER:<项目名>|<YYYYMMDD_VNN>|<日期>` + NUL；
 * host 侧按这个格式解析的有两处（`scripts/build/build.py` 与 `scripts/flash/flash.py`
 * 各自的 `find_version()`），改字段顺序要同步改这两处。 */
const char g_fml_version_record[] __attribute__((section(".fw_version"), used)) =
    "FMLVER:" FML_FW_PROJECT_TEXT "|" FML_FW_VERSION_TEXT "|" FML_FW_DATE_TEXT;

const char *fml_version_text(void)
{
    return g_fml_version.text;
}

/* ---- /dev/version VFS 节点：由版本模块自己创建并注册 ---- */

static int fml_version_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    return fml_vfs_util_text(buf, cap, fml_version_text());
}

static const fml_vfs_node_t s_fml_version_vfs_node = {
    "/dev/version/state", "r", "firmware version",
    fml_version_vfs_read, 0,
    0, 0, 8,
};

static void __attribute__((constructor)) fml_version_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_version_vfs_node);
}
