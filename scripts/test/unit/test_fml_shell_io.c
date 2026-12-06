/* fml_shell_io 宿主机单元测试：切词、路径归一、十进制输出。
 *
 * 这三件事以前住在 fml_shell.c 里，要连 vfs + beep + sn + bsl_shell 才编得动，
 * 所以路径归一的 ".." / 连续 "//" / cap 边界一直只能上板敲命令试。
 * 现在实现独立成 fml_shell_io.c，只需两个字节出口的桩。
 */
#include "ut.h"
#include "ut_host_io.h"

#include "fml_shell_io.h"

#include <string.h>

static void resolve_ok(const char *arg, const char *want)
{
    char buf[FML_SHELL_PATH_MAX];

    UT_EQ(fml_shell_path_resolve(arg, buf, sizeof(buf)), 0);
    UT_STR(buf, want);
}

void test_fml_shell_io(void)
{
    char line[64];
    char buf[FML_SHELL_PATH_MAX];
    char *cursor;

    ut_begin("streq：相等/前缀/长度不同/空指针");
    UT_EQ(fml_shell_streq("ls", "ls"), 1);
    UT_EQ(fml_shell_streq("ls", "l"), 0);
    UT_EQ(fml_shell_streq("l", "ls"), 0);
    UT_EQ(fml_shell_streq("", ""), 1);
    UT_EQ(fml_shell_streq("ls", 0), 0);
    UT_EQ(fml_shell_streq(0, "ls"), 0);

    ut_begin("next_token：按单个空格切，连续空格跳过，尾部不返回空串");
    strcpy(line, "ls   -a  /dev ");
    cursor = line;
    UT_STR(fml_shell_next_token(&cursor), "ls");
    UT_STR(fml_shell_next_token(&cursor), "-a");
    UT_STR(fml_shell_next_token(&cursor), "/dev");
    UT_CHECK(fml_shell_next_token(&cursor) == 0);
    UT_CHECK(fml_shell_next_token(0) == 0);

    ut_begin("next_token：空行与纯空格都返回空");
    strcpy(line, "   ");
    cursor = line;
    UT_CHECK(fml_shell_next_token(&cursor) == 0);
    strcpy(line, "");
    cursor = line;
    UT_CHECK(fml_shell_next_token(&cursor) == 0);

    ut_begin("next_token：切完的串可以当独立 C 串用（原位写 NUL）");
    strcpy(line, "cd /dev/led");
    cursor = line;
    UT_STR(fml_shell_next_token(&cursor), "cd");
    UT_STR(cursor, "/dev/led");

    ut_begin("路径归一：根下的相对与绝对");
    UT_EQ(fml_shell_path_resolve(0, buf, sizeof(buf)), -1);
    fml_shell_cwd_set("/");
    resolve_ok("dev", "/dev");
    resolve_ok("/dev", "/dev");
    resolve_ok("/dev/led", "/dev/led");
    resolve_ok("/", "/");
    resolve_ok("", "/");

    ut_begin("路径归一：连续 / 折叠、末尾 / 去掉");
    resolve_ok("//dev//led/", "/dev/led");
    resolve_ok("/dev/", "/dev");
    resolve_ok(".", "/");
    resolve_ok("./dev", "/dev");

    ut_begin("路径归一：.. 逐级退，退到根就停在根");
    resolve_ok("..", "/");
    resolve_ok("/..", "/");
    resolve_ok("/dev/..", "/");
    resolve_ok("/dev/led/..", "/dev");
    resolve_ok("/dev/../../..", "/");
    resolve_ok("../dev", "/dev");

    ut_begin("路径归一：相对路径接当前目录");
    fml_shell_cwd_set("/dev");
    resolve_ok("led", "/dev/led");
    resolve_ok("..", "/");
    resolve_ok("../sensor", "/sensor");
    resolve_ok("/dev/./eeprom", "/dev/eeprom");
    fml_shell_cwd_set("/dev/eeprom");
    UT_STR(fml_shell_cwd(), "/dev/eeprom");
    resolve_ok("..", "/dev");

    ut_begin("cwd_set：截断到缓冲上限、空指针不改");
    fml_shell_cwd_set("/abcdefghijklmnopqrstuvwxyz0123456789");
    UT_EQ(strlen(fml_shell_cwd()), FML_SHELL_PATH_MAX - 1U);
    fml_shell_cwd_set(0);
    UT_EQ(strlen(fml_shell_cwd()), FML_SHELL_PATH_MAX - 1U);

    ut_begin("路径归一：cap 太小报 -1，不写越界");
    fml_shell_cwd_set("/");
    UT_EQ(fml_shell_path_resolve("/dev", buf, 3U), -1);
    UT_EQ(fml_shell_path_resolve("/dev/led", buf, 6U), -1);

    ut_begin("十进制输出：0 / 单位数 / 10 位满格");
    ut_out_reset();
    fml_shell_put_u32(0U);
    UT_STR(ut_out_text(), "0");
    ut_out_reset();
    fml_shell_put_u32(7U);
    UT_STR(ut_out_text(), "7");
    ut_out_reset();
    fml_shell_put_u32(115200U);
    UT_STR(ut_out_text(), "115200");
    ut_out_reset();
    fml_shell_put_u32(4294967295U);
    UT_STR(ut_out_text(), "4294967295");

    ut_begin("crlf 走同一个出口");
    ut_out_reset();
    fml_shell_crlf();
    UT_STR(ut_out_text(), "\r\n");
}