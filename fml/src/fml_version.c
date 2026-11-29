/* 固件版本常量：内容来自构建期生成的 out/version/fw_version.h。
 * 直接 `make all` 而没有先跑 build.py 时，退化成 unknown，避免编译中断。 */
#include "fml_version.h"

#if defined(__has_include)
#if __has_include("fw_version.h")
#include "fw_version.h"
#define FML_VERSION_PRESENT 1
#endif
#endif

#ifndef FML_VERSION_PRESENT
#define FML_FW_PROJECT "unknown"
#define FML_FW_DATE "unknown"
#define FML_FW_ID 0U
#define FML_FW_VERSION "unknown"
#endif

const volatile fml_version_t g_fml_version = {
    FML_FW_PROJECT,
    FML_FW_DATE,
    (uint32_t)FML_FW_ID,
    FML_FW_VERSION,
};

const char *fml_version_text(void)
{
    return g_fml_version.text;
}
