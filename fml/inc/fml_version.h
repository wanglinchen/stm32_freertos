#ifndef FML_VERSION_H
#define FML_VERSION_H

#include <stdint.h>

/*
 * 固件版本事实：由 `scripts/build/build.py` 在每次编译前生成
 * `out/version/fw_version.h`，再经 `fml/src/fml_version.c` 编进镜像。
 *
 * 版本号格式 `YYYY_MM_DD_ID`：日期取编译当天，ID 是本机跨日连续编译序号，
 * 首次为 0，每次成功 build 加 1。两档共享同一个版本号。
 */
typedef struct {
    const char *project;
    const char *date;
    uint32_t id;
    const char *text;
} fml_version_t;

extern const volatile fml_version_t g_fml_version;

const char *fml_version_text(void);

#endif
