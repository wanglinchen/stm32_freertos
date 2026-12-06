#ifndef UT_H
#define UT_H

/* 宿主机单元测试的极小框架：不依赖任何第三方库，只用 printf 打点。
 * 断言失败不中断，跑完全部用例再一次汇总 —— 一次编译能看到所有失败更有用。 */

#include <stdint.h>

void ut_tick(void);
void ut_begin(const char *name);
void ut_fail_at(const char *file, int line, const char *expr);
void ut_fail_int(const char *file, int line, const char *expr, long got, long want);
void ut_fail_str(const char *file, int line, const char *got, const char *want);
int ut_str_eq(const char *a, const char *b);
int ut_report(void);

#define UT_CHECK(cond) \
    do { \
        ut_tick(); \
        if (!(cond)) { \
            ut_fail_at(__FILE__, __LINE__, #cond); \
        } \
    } while (0)

#define UT_EQ(got, want) \
    do { \
        ut_tick(); \
        long ut_g = (long)(got); \
        long ut_w = (long)(want); \
        if (ut_g != ut_w) { \
            ut_fail_int(__FILE__, __LINE__, #got, ut_g, ut_w); \
        } \
    } while (0)

#define UT_STR(got, want) \
    do { \
        ut_tick(); \
        const char *ut_g = (got); \
        const char *ut_w = (want); \
        if (ut_str_eq(ut_g, ut_w) == 0) { \
            ut_fail_str(__FILE__, __LINE__, ut_g, ut_w); \
        } \
    } while (0)

/* 各测试文件导出的入口。 */
void test_fml_vfs(void);
void test_bsl_fdt(void);
void test_fml_at(void);
void test_fml_shell_io(void);
void test_fml_shell_repl(void);
void test_fml_shell_cmd(void);
void test_fml_log_ring(void);
void test_fml_key(void);
void test_fml_hmi(void);
void test_bsl_uart(void);

#endif