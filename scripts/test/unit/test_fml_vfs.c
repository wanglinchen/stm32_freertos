/* fml_vfs 宿主机单元测试：fml_vfs 纯静态表，无任何硬件依赖，直接编译原文件。
 * 覆盖：按 order 插入排序、路径重复拒绝、表满、空指针、读写分发、错误计数。
 */
#include "ut.h"

#include "bsl_err.h"
#include "fml_vfs.h"

static int rd_dummy(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    (void)buf;
    (void)cap;
    return 3;
}

static int wr_dummy(void *ctx, int arg, const char *value)
{
    (void)ctx;
    return (int)arg + (int)value[0];
}

static const fml_vfs_node_t s_nodes[] = {
    { "/dev/a", "r", "a", rd_dummy, wr_dummy, 0, 1, 3U },
    { "/dev/b", "rw", "b", rd_dummy, wr_dummy, 0, 2, 1U },
    { "/dev/c", "w", "c", 0, wr_dummy, 0, 3, 2U },
};

static const fml_vfs_node_t s_bad_mode = { "/dev/d", 0, "d", rd_dummy, wr_dummy, 0, 4, 4U };
static const fml_vfs_node_t s_empty_path = { "", "r", "e", rd_dummy, wr_dummy, 0, 5, 5U };

void test_fml_vfs(void)
{
    const fml_vfs_node_t *n;
    char buf[8];

    ut_begin("注册按 order 升序排列，与注册先后无关");
    UT_EQ(fml_vfs_register(&s_nodes[0]), BSL_OK);
    UT_EQ(fml_vfs_register(&s_nodes[2]), BSL_OK);
    UT_EQ(fml_vfs_register(&s_nodes[1]), BSL_OK);
    UT_EQ(fml_vfs_count(), 3);
    UT_STR(fml_vfs_at(0)->path, "/dev/b");
    UT_STR(fml_vfs_at(1)->path, "/dev/c");
    UT_STR(fml_vfs_at(2)->path, "/dev/a");

    ut_begin("路径重复拒绝并计入错误数");
    UT_EQ(fml_vfs_register(&s_nodes[1]), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_register_errors(), 1);
    UT_EQ(fml_vfs_count(), 3);

    ut_begin("非法节点：空指针、mode 缺失、空路径");
    UT_EQ(fml_vfs_register(0), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_register(&s_bad_mode), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_register(&s_empty_path), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_register_errors(), 4);

    ut_begin("查找命中/未命中/空指针");
    UT_CHECK(fml_vfs_lookup("/dev/a") == &s_nodes[0]);
    UT_CHECK(fml_vfs_lookup("/dev/zzz") == 0);
    UT_CHECK(fml_vfs_lookup(0) == 0);
    UT_CHECK(fml_vfs_lookup("/dev/") == 0);
    UT_CHECK(fml_vfs_lookup("/dev/ab") == 0);

    ut_begin("fml_vfs_at 越界返回空");
    UT_CHECK(fml_vfs_at(3) == 0);
    UT_CHECK(fml_vfs_at(100) == 0);

    ut_begin("读分发：先清 buf 再交给节点回调");
    buf[0] = 'x';
    UT_EQ(fml_vfs_read(&s_nodes[0], buf, sizeof(buf)), 3);
    UT_EQ(buf[0], 0);
    UT_EQ(fml_vfs_read(&s_nodes[2], buf, sizeof(buf)), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_read(0, buf, sizeof(buf)), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_read(&s_nodes[0], 0, sizeof(buf)), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_read(&s_nodes[0], buf, 0), BSL_ERR_INVAL);

    ut_begin("写分发：透传 value 与节点 arg");
    UT_EQ(fml_vfs_write(&s_nodes[1], "A"), 2 + 'A');
    UT_EQ(fml_vfs_write(&s_nodes[0], 0), BSL_ERR_INVAL);
    UT_EQ(fml_vfs_write(0, "A"), BSL_ERR_INVAL);

    ut_begin("表满返回 BSL_ERR_IO，且已登记项不受影响");
    {
        static char paths[24][16];
        static fml_vfs_node_t more[24];
        unsigned i;

        for (i = 0U; i < 24U; i++) {
            paths[i][0] = '/';
            paths[i][1] = 'x';
            paths[i][2] = (char)('0' + (int)(i / 10U));
            paths[i][3] = (char)('0' + (int)(i % 10U));
            paths[i][4] = '\0';
            more[i].path = paths[i];
            more[i].mode = "r";
            more[i].desc = "filler";
            more[i].read = rd_dummy;
            more[i].write = wr_dummy;
            more[i].ctx = 0;
            more[i].arg = 0;
            more[i].order = 9U;
        }
        /* 已登记 3 个，余 21 格。 */
        for (i = 0U; i < 21U; i++) {
            UT_EQ(fml_vfs_register(&more[i]), BSL_OK);
        }
        UT_EQ(fml_vfs_count(), 24);
        UT_EQ(fml_vfs_register(&more[21]), BSL_ERR_IO);
        UT_EQ(fml_vfs_count(), 24);
        /* order 9 的填充项排在 order 1..3 之后：索引 23 是最后一个填充项，
         * 原三项仍在头部（b=1, c=2, a=3）。 */
        n = fml_vfs_at(23);
        UT_CHECK(n != 0);
        UT_STR(n->path, "/x20");
        UT_STR(fml_vfs_at(2)->path, "/dev/a");
        UT_CHECK(fml_vfs_lookup("/x21") == 0);
    }
}