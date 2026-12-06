/* 宿主机单元测试框架实现：ut_common.c
 * 断言计数 + 用例标题 + 末尾汇总；退出码给 run_unit.py 用。
 */
#include "ut.h"

#include <stdio.h>

static unsigned s_fail;
static unsigned s_checks;
static const char *s_case = "";

void ut_tick(void)
{
    s_checks++;
}

void ut_begin(const char *name)
{
    s_case = name;
    printf("  - %s\n", name);
}

void ut_fail_at(const char *file, int line, const char *expr)
{
    s_fail++;
    printf("    FAIL [%s] %s:%d: %s\n", s_case, file, line, expr);
}

void ut_fail_int(const char *file, int line, const char *expr, long got, long want)
{
    s_fail++;
    printf("    FAIL [%s] %s:%d: %s == %ld, want %ld\n", s_case, file, line, expr, got, want);
}

void ut_fail_str(const char *file, int line, const char *got, const char *want)
{
    s_fail++;
    printf("    FAIL [%s] %s:%d: \"%s\" != \"%s\"\n", s_case, file, line,
           got == 0 ? "(null)" : got, want == 0 ? "(null)" : want);
}

int ut_str_eq(const char *a, const char *b)
{
    unsigned i = 0U;

    if (a == 0 || b == 0) {
        return (a == b) ? 1 : 0;
    }
    while (a[i] != '\0' && a[i] == b[i]) {
        i++;
    }
    return (a[i] == b[i]) ? 1 : 0;
}

int ut_report(void)
{
    printf("\n%u 项断言，失败 %u\n", s_checks, s_fail);
    return (s_fail == 0U) ? 0 : 1;
}