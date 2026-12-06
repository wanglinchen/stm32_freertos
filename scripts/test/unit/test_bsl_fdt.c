/* bsl_fdt 宿主机单元测试。
 *
 * DTB 来源与目标端一致：一个 .S 里用 .incbin 把 dtb 塞进 .rodata，符号
 * bsl_dtb_start / bsl_dtb_end 就落在同一段里，span = end - start 成立。
 * 因此 bsl_fdt.c 一行都不用改 —— 它读的还是那两个 extern 符号。
 *
 * fixture.dts 由 run_unit.py 先交给 dtc 编译，所以这里测的是"真实的 dtc 产物"
 * 而不是手搓的字节流；畸形输入的用例走另一个被截断的 dtb（UT_FDT_BAD）。
 */
#include "ut.h"

#include "bsl_err.h"
#include "bsl_fdt.h"

void test_bsl_fdt(void)
{
#ifdef UT_FDT_BAD
    ut_begin("截断的 DTB 必须被拒绝（init 返回负值）");
    UT_CHECK(bsl_fdt_init() < 0);
    ut_begin("init 失败后旧表不可用：find 返回空");
    UT_CHECK(bsl_fdt_find("brd,led", 0U) == 0);
    UT_EQ(bsl_fdt_child_count(0), 0);
    UT_CHECK(bsl_fdt_prop_string(0, "label") == 0);
#else
    bsl_fdt_node_t led0;
    bsl_fdt_node_t led1;
    bsl_fdt_node_t keys;
    bsl_fdt_node_t gpio;
    uint32_t cells[4];
    unsigned i;

    ut_begin("正常 DTB 通过完整 token 流校验");
    UT_EQ(bsl_fdt_init(), 0);

    ut_begin("按 compatible 取第 index 个，超界返回空");
    led0 = bsl_fdt_find("brd,led", 0U);
    led1 = bsl_fdt_find("brd,led", 1U);
    UT_CHECK(led0 != 0);
    UT_CHECK(led1 != 0);
    UT_CHECK(led0 != led1);
    UT_STR(bsl_fdt_prop_string(led0, "label"), "red");
    UT_STR(bsl_fdt_prop_string(led1, "label"), "green");
    UT_CHECK(bsl_fdt_find("brd,led", 2U) == 0);
    UT_CHECK(bsl_fdt_find("no,such", 0U) == 0);
    UT_CHECK(bsl_fdt_find(0, 0U) == 0);

    ut_begin("子节点数、第 index 个子节点、节点名");
    keys = bsl_fdt_find("brd,keys", 0U);
    UT_CHECK(keys != 0);
    UT_EQ(bsl_fdt_child_count(keys), 2);
    UT_STR(bsl_fdt_node_name(bsl_fdt_child(keys, 0U)), "key-a");
    UT_STR(bsl_fdt_node_name(bsl_fdt_child(keys, 1U)), "key-b");
    UT_CHECK(bsl_fdt_child(keys, 2U) == 0);
    UT_STR(bsl_fdt_node_name(led0), "led-r");

    ut_begin("flag 属性按值判：布尔=1，= <0> 为 0，缺失为 0");
    UT_EQ(bsl_fdt_prop_flag(led0, "active-low"), 1);
    UT_EQ(bsl_fdt_prop_flag(led1, "active-low"), 0);
    UT_EQ(bsl_fdt_prop_flag(led1, "no-such-flag"), 0);
    UT_EQ(bsl_fdt_prop_flag(bsl_fdt_child(keys, 0U), "pressed-high"), 1);
    UT_EQ(bsl_fdt_prop_flag(bsl_fdt_child(keys, 1U), "pressed-high"), 0);

    ut_begin("u32 与多 cell 属性：数量、值、越界读取");
    gpio = bsl_fdt_find("st,stm32-gpio", 0U);
    UT_CHECK(gpio != 0);
    UT_EQ(bsl_fdt_prop_cells(gpio, "reg", cells, 2U), 2);
    UT_EQ(cells[0], 0x40020400U);
    UT_EQ(cells[1], 0x400U);
    UT_EQ(bsl_fdt_prop_u32(gpio, "#address-cells", &cells[0]), 0);
    UT_EQ(bsl_fdt_prop_cells(gpio, "reg", cells, 1U), 1);
    UT_EQ(cells[0], 0x40020400U);

    ut_begin("gpios 三 cell：phandle + 引脚的 cell 语义");
    UT_EQ(bsl_fdt_prop_cells(led0, "gpios", cells, 3U), 3);
    UT_EQ(cells[1], 1U);
    UT_EQ(cells[2], 1U);
    UT_CHECK(bsl_fdt_by_phandle(cells[0]) == gpio);
    UT_CHECK(bsl_fdt_by_phandle(0U) == 0);
    UT_CHECK(bsl_fdt_by_phandle(0xDEADU) == 0);

    ut_begin("string 属性缺失返回空");
    UT_CHECK(bsl_fdt_prop_string(gpio, "label") == 0);
    UT_STR(bsl_fdt_prop_string(gpio, "compatible"), "st,stm32-gpio");

    ut_begin("空句柄不崩：各接口都返回 0");
    UT_EQ(bsl_fdt_child_count(0), 0);
    UT_CHECK(bsl_fdt_child(0, 0U) == 0);
    UT_CHECK(bsl_fdt_node_name(0) == 0);
    UT_EQ(bsl_fdt_prop_u32(0, "reg", &cells[0]), 0);
    UT_EQ(bsl_fdt_prop_cells(0, "reg", cells, 4U), 0);
    UT_EQ(bsl_fdt_prop_flag(0, "active-low"), 0);
    UT_CHECK(bsl_fdt_prop_string(0, "label") == 0);

    ut_begin("重复 init 幂等（表重置后仍可用）");
    UT_EQ(bsl_fdt_init(), 0);
    UT_CHECK(bsl_fdt_find("brd,led", 1U) != 0);
    for (i = 0U; i < 2U; i++) {
        UT_CHECK(bsl_fdt_find("brd,key", i) != 0);
    }
    UT_CHECK(bsl_fdt_find("brd,key", 2U) == 0);
#endif
}