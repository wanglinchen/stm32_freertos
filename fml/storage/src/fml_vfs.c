/* 设备节点表：fml_vfs.c
 * 静态表 + 名字查找 + 按序号取用；节点自身在各自模块的构造函数里登记。
 */
#include "fml_vfs.h"

#include "bsl_err.h"

/* 注册表槽位。曾经是 16，而节点已到 17 —— EEPROM 三兄弟进表后，最后一个
 * （按注册顺序）必然撞满返回 BSL_ERR_IO，`ls /dev` 少一行、fml_core_init()
 * 还会把 g_boot_stage 抬到 6。24 在 IMU 四节点（who-am-i/accel/gyro/selftest）
 * 进表时又撞满一次，同样表现为 g_boot_stage=6。48 在 audio 三节点进表后只剩 3 格，
 * CAN 四节点（state/bitrate/loopback/selftest）会撞满，直接抬到 56；SDRAM 三节点
 * 与 RS-232 七节点（state/baud/label/selftest/rx/stats/tx）进表时 56 又撞满，
 * 抬到 72。72 在 SD 六节点与 RS-485 八节点（state/baud/label/de/selftest/rx/stats/tx）
 * 进表时第三次撞满：实测 s_fml_vfs_count 停在 72、register_err=4，g_boot_stage=6。
 * 抬到 96：当前实登记 76，摄像头（4）/原生 USB / 以太网等后续模块各留余量，
 * 再加一整组也不至于静默少节点。 */
#define FML_VFS_MAX_NODES 110U /* SD 加 lba/block 与四个 FAT 节点后实测 109，留 1 空位；bss 只剩 8 B，再添节点必须先腾地方 */

static const fml_vfs_node_t *s_fml_vfs_nodes[FML_VFS_MAX_NODES];
static unsigned s_fml_vfs_count;
static unsigned s_fml_vfs_register_err;

static int fml_vfs_path_eq(const char *a, const char *b)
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

int fml_vfs_register(const fml_vfs_node_t *node)
{
    unsigned i;
    unsigned pos;

    if (node == 0 || node->path == 0 || node->path[0] == '\0' ||
        node->mode == 0 || node->desc == 0) {
        s_fml_vfs_register_err++;
        return (int)BSL_ERR_INVAL;
    }
    for (i = 0U; i < s_fml_vfs_count; i++) {
        if (fml_vfs_path_eq(s_fml_vfs_nodes[i]->path, node->path) != 0) {
            s_fml_vfs_register_err++;
            return (int)BSL_ERR_INVAL;
        }
    }
    if (s_fml_vfs_count >= FML_VFS_MAX_NODES) {
        s_fml_vfs_register_err++;
        return (int)BSL_ERR_IO;
    }

    /* 按 order 升序插入，保证 ls /dev 的排列不随链接顺序变化。
     * order 相同的节点保持注册先后。 */
    pos = s_fml_vfs_count;
    while (pos > 0U && s_fml_vfs_nodes[pos - 1U]->order > node->order) {
        s_fml_vfs_nodes[pos] = s_fml_vfs_nodes[pos - 1U];
        pos--;
    }
    s_fml_vfs_nodes[pos] = node;
    s_fml_vfs_count++;
    return (int)BSL_OK;
}

const fml_vfs_node_t *fml_vfs_lookup(const char *path)
{
    unsigned i;

    if (path == 0) {
        return 0;
    }
    for (i = 0U; i < s_fml_vfs_count; i++) {
        if (fml_vfs_path_eq(s_fml_vfs_nodes[i]->path, path) != 0) {
            return s_fml_vfs_nodes[i];
        }
    }
    return 0;
}

unsigned fml_vfs_count(void)
{
    return s_fml_vfs_count;
}

unsigned fml_vfs_register_errors(void)
{
    return s_fml_vfs_register_err;
}

const fml_vfs_node_t *fml_vfs_at(unsigned index)
{
    if (index >= s_fml_vfs_count) {
        return 0;
    }
    return s_fml_vfs_nodes[index];
}

int fml_vfs_read(const fml_vfs_node_t *node, char *buf, unsigned cap)
{
    if (node == 0 || node->read == 0 || buf == 0 || cap == 0U) {
        return (int)BSL_ERR_INVAL;
    }
    buf[0] = '\0';
    return node->read(node->ctx, node->arg, buf, cap);
}

int fml_vfs_write(const fml_vfs_node_t *node, const char *value)
{
    if (node == 0 || node->write == 0 || value == 0) {
        return (int)BSL_ERR_INVAL;
    }
    return node->write(node->ctx, node->arg, value);
}

