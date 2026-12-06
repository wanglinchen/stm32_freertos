#ifndef FML_VERSION_H
#define FML_VERSION_H

#include <stdint.h>

/*
 * 固件版本事实：`scripts/build/build.py` 在每次编译前分配版本号，并以
 * `-DFML_FW_PROJECT=... -DFML_FW_DATE=... -DFML_FW_ID=... -DFML_FW_VERSION=...`
 * 注入编译命令行，由 `fml/core/src/fml_version.c` 编进镜像——不落任何头文件。
 * 同一份事实还写进 `.fw_version` 段（`FMLVER:<项目名>|<版本号>|<日期>`），
 * 供回读工具从镜像里读出版本号并据此命名回读文件。
 *
 * 版本号格式 `YYYYMMDD_VNN`：日期取编译当天，NN 是本机跨日连续编译序号，
 * 首次为 `V00`，每次成功 build 加 1。两档共享同一个版本号。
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
