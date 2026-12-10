/* /dev/cfg 节点注册与读写分发：fml_cfg_node.c
 * 从 fml_cfg.c 拆出来的只有"节点表 + 分发"这一段：arg 的含义（0=state、
 * -1=list、其余为键 id）、mode 与顺序号在位；键表、CRC 与提交仍在 fml_cfg.c，
 * 因此这里不碰任何存储细节，只调 fml_cfg_* 的对外函数。
 */

#include "fml_cfg_node.h"

#include "fml_cfg.h"

#include "fml_vfs.h"
#include "fml_vfs_util.h"

static int fml_cfg_node_read(void *ctx, int arg, char *buf, unsigned cap)
{
    const char *name;

    (void)ctx;
    if (arg == 0) {
        return fml_cfg_state_text(buf, cap);
    }
    if (arg < 0) {
        return fml_cfg_list_text(buf, cap);
    }
    name = fml_cfg_key_name_by_id((unsigned)arg);
    if (name == 0) {
        return fml_vfs_util_text(buf, cap, "ENOENT");
    }
    return fml_cfg_get_text(name, buf, cap);
}

static int fml_cfg_node_write(void *ctx, int arg, const char *value)
{
    const char *name;

    (void)ctx;
    if (arg <= 0) {
        return -1;
    }
    name = fml_cfg_key_name_by_id((unsigned)arg);
    if (name == 0) {
        return -1;
    }
    return (fml_cfg_set_text(name, value) == 0) ? 0 : -1;
}

/* 写任意值即恢复默认：`write /dev/cfg/reset 1`。 */
static int fml_cfg_node_write_reset(void *ctx, int arg, const char *value)
{
    (void)ctx;
    (void)arg;
    (void)value;
    return (fml_cfg_reset() == 0) ? 0 : -1;
}

/* 顺序号 35..44：/dev 列表里紧跟在 eeprom 后面。state/list 用负数/0 作 arg，
 * 键节点用键 id —— 这就是当年 arg=1 与 loglevel 撞车的根因，这里写清楚。 */
static const fml_vfs_node_t s_fml_cfg_nodes[] = {
    {"/dev/cfg/state", "r", "ok seq=N copy=A|B boot=N | blank",
     fml_cfg_node_read, 0, 0, 0, 35},
    {"/dev/cfg/list", "r", "loglevel=N led=N bootcnt=N slot=N imglen=N imghash=N btry=N",
     fml_cfg_node_read, 0, 0, -1, 36},
    {"/dev/cfg/loglevel", "rw", "0..4, applied to log level",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_LOGLEVEL, 37},
    {"/dev/cfg/led", "rw", "0..3 default effect, consumed by APL",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_LED, 38},
    {"/dev/cfg/bootcnt", "rw", "boot counter, +1 each boot",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_BOOTCNT, 39},
    {"/dev/cfg/slot", "rw", "0=slot A 0x08010000, 1=slot B 0x08080000",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_SLOT, 41},
    {"/dev/cfg/imglen", "rw", "image length in bytes (set by flashing tool)",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_IMGLEN, 42},
    {"/dev/cfg/imghash", "rw", "image CRC32 (zlib poly, reflected)",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_IMGHASH, 43},
    {"/dev/cfg/btry", "rw", "boot attempts of current image, 0 = last boot ok",
     fml_cfg_node_read, fml_cfg_node_write, 0, (int)FML_CFG_ID_BTRY, 44},
    {"/dev/cfg/reset", "w", "write any value to restore defaults",
     0, fml_cfg_node_write_reset, 0, 2, 40},
};

void fml_cfg_nodes_register(void)
{
    unsigned i;

    for (i = 0U; i < (unsigned)(sizeof(s_fml_cfg_nodes) / sizeof(s_fml_cfg_nodes[0]));
         i++) {
        (void)fml_vfs_register(&s_fml_cfg_nodes[i]);
    }
}

static void __attribute__((constructor)) fml_cfg_nodes_register_ctor(void)
{
    fml_cfg_nodes_register();
}
