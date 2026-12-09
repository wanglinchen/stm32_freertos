/* fml 日志门面：fml_log.c
 * 级别/模块前缀/十进制格式化/启动 banner/panic 环形缓冲。
 * 字节传输在 bsl_serial；banner 里的时钟事实走 bsl_clock（只读 DTB，不碰 HAL）。 */

#include "fml_log.h"
#include "fml_version.h"
#include "fml_vfs.h"
#include "fml_vfs_util.h"
#include "bsl_clock.h"
#include "bsl_serial.h"
#include "osl_log.h"
#include "osl_syscalls.h"
#include "osl_thread.h"

#define FML_LOG_RING_SIZE 256U

/* logcat 的日志缓冲：比 panic 环大得多，目的是"上电那几百字节还查得到"，
 * 并且让 shell 的 logcat 能先补一段再跟。2 KB 约 20~40 行带标签的日志，
 * 装得下 banner + 四任务的初始化过程。两个环各管一件事：256 B 那份只服务
 * panic 现场的一次性倒出，这份服务 logcat，谁也不覆盖对方的语义。 */
#define FML_LOG_BUFFER_SIZE 2048U

static char s_ring[FML_LOG_RING_SIZE];
static unsigned s_ring_head;
static unsigned s_ring_count;

static char s_logcat[FML_LOG_BUFFER_SIZE];
static unsigned s_logcat_head;
static unsigned s_logcat_count;
static unsigned s_logcat_lost; /* 已因环满被覆盖的字节数（clear 时清零） */
/* 累计写入字节数，logcat 的绝对游标坐标系：下标 = 位置 % SIZE，
 * 所以 s_logcat_head == s_logcat_total % SIZE；跟随靠它判新字节，
 * 环满滑移时不会把旧位置当新内容重放。 */
static uint32_t s_logcat_total;

/*
 * 环形缓冲的写入方是多个任务（key/AT/shell 各自打日志）与 panic 现场，
 * 读走的是 AT 任务里的 dump 与 shell 任务里的 logcat。`s_ring[head] = c;
 * head++; count++` 三条语句之间只要被切走一次，另一个写者就会拿到同一个
 * head —— 后写的字符盖掉前一个，head 只前进了 1，count 却前进了 2，
 * dump 出来就是错位的一行。
 * 临界区只包这几条，不包 bsl_serial_write（发字节在锁外做，见 osl_thread.h）。
 * 两个环在同一个临界区里推进：多写一个字节不值当再进出一次关中断。
 */
static void ring_put(char c)
{
    uint32_t key = osl_critical_enter();

    s_ring[s_ring_head] = c;
    s_ring_head = (s_ring_head + 1U) % FML_LOG_RING_SIZE;
    if (s_ring_count < FML_LOG_RING_SIZE) {
        s_ring_count++;
    }

    s_logcat[s_logcat_head] = c;
    s_logcat_head = (s_logcat_head + 1U) % FML_LOG_BUFFER_SIZE;
    if (s_logcat_count < FML_LOG_BUFFER_SIZE) {
        s_logcat_count++;
    } else {
        s_logcat_lost++;
    }
    s_logcat_total++;
    osl_critical_exit(key);
}

/* 丢掉最老的 n 字节。start 是由 head 与 count 反推的，所以 count 减小
 * 就等于从队头丢弃 —— 这正是 dump 已经发出去的那一段。 */
static void ring_drop(unsigned n)
{
    uint32_t key = osl_critical_enter();

    s_ring_count = (s_ring_count >= n) ? (s_ring_count - n) : 0U;
    osl_critical_exit(key);
}

static void put_serial_name(const char *label)
{
    char buf[16];
    unsigned i = 0U;

    if (label == NULL || label[0] == '\0') {
        fml_log_puts("USART1");
        return;
    }
    while (label[i] != '\0' && label[i] != '_' && i + 1U < sizeof(buf)) {
        buf[i] = label[i];
        i++;
    }
    buf[i] = '\0';
    fml_log_puts(buf);
}

/* 一行日志的组装上限：前缀（`[FML][模块] `）加正文。超长截断，
 * 好过越界。 */
#define FML_LOG_LINE_MAX 160U

/* 一段字节一次出口：先进日志环（给 panic / logcat 留现场），再整段交给
 * 驱动。驱动那边一次调用就是一次原子入环，所以"整行一次调这里"是行
 * 原子性的前提——拆成几次调，别的任务就会插在中间，线上出现
 * `[FML][comm] ` 接着别人正文（上板已复现）。 */
static void log_write(const char *s, unsigned len)
{
    unsigned i;

    for (i = 0U; i < len; i++) {
        ring_put(s[i]);
    }
    (void)bsl_serial_write_bytes(s, (int)len);
}

void fml_log_puts(const char *s)
{
    unsigned len = 0U;

    if (s == NULL) {
        return;
    }
    while (s[len] != '\0') {
        len++;
    }
    log_write(s, len);
}

void fml_log_put_dec(int value)
{
    char buf[12];
    char *p = buf + sizeof(buf);
    unsigned magnitude;

    *--p = '\0';
    if (value < 0) {
        magnitude = (unsigned)(-(value + 1)) + 1U;
    } else {
        magnitude = (unsigned)value;
    }
    do {
        *--p = (char)('0' + (magnitude % 10U));
        magnitude /= 10U;
    } while (magnitude != 0U);
    if (value < 0) {
        *--p = '-';
    }
    fml_log_puts(p);
}

void fml_log_set_level(uint8_t level)
{
    bsl_serial_set_log_level(level);
}

uint8_t fml_log_get_level(void)
{
    return bsl_serial_log_level();
}

const char *fml_log_level_name(uint8_t level)
{
    switch (level) {
    case FML_LOG_LEVEL_CRITICAL:
        return "CRITICAL";
    case FML_LOG_LEVEL_ERROR:
        return "ERROR";
    case FML_LOG_LEVEL_WARN:
        return "WARN";
    case FML_LOG_LEVEL_INFO:
        return "INFO";
    case FML_LOG_LEVEL_DEBUG:
        return "DEBUG";
    default:
        return "UNKNOWN";
    }
}

void fml_log_mod_puts(uint8_t level, const char *mod, const char *s)
{
    char line[FML_LOG_LINE_MAX];
    unsigned n;

    if (level > fml_log_get_level()) {
        return;
    }
    /* 在本地缓冲里把整行拼好再一次出口：前缀、模块名、正文分三次写的话，
     * 任务在中间被切走，线上就是本行的前缀挂着别人的正文。正文自带的
     * `\r\n` 也算在这一次里，换行不会游离到别的行后面。
     * 拼装与截断在 osl_log_line_build（四层共用），这里只定 tag 与出口。 */
    n = osl_log_line_build(line, sizeof(line), "FML", mod, s);
    log_write(line, n);
}

void fml_log_dump_ring(void)
{
    unsigned start;
    unsigned first;
    unsigned total;
    unsigned sent = 0U;
    uint32_t key;

    key = osl_critical_enter();
    total = s_ring_count;
    start = (s_ring_head + FML_LOG_RING_SIZE - total) % FML_LOG_RING_SIZE;
    osl_critical_exit(key);
    if (total == 0U) {
        return;
    }
    first = FML_LOG_RING_SIZE - start;
    if (first > total) {
        first = total;
    }
    /* 已经发出去的字节要从环里扣掉。只 return 不扣的话，第二次 dump 会把
     * 前半段重打一遍（UART 没起时首段就失败，等于整段重来；首段成功、次段
     * 失败时则是半段重复）。raw 写的契约是"要么全写、要么 0"，
     * 所以按块记账就够，不需要处理部分写。 */
    if (bsl_serial_write_bytes_raw(&s_ring[start], (int)first) != (int)first) {
        return; /* 一个字节都没出去：环原样保留，等下一个可用出口。 */
    }
    sent = first;
    if (total > first) {
        if (bsl_serial_write_bytes_raw(
                &s_ring[0], (int)(total - first)) != (int)(total - first)) {
            ring_drop(sent);
            return;
        }
        sent = total;
    }
    ring_drop(sent);
}

/* ---- logcat：日志缓冲的读取接口（shell 的 `logcat` 命令用） ---- */

unsigned fml_log_buffer_count(void)
{
    uint32_t key = osl_critical_enter();
    unsigned count = s_logcat_count;

    osl_critical_exit(key);
    return count;
}

unsigned fml_log_buffer_lost(void)
{
    uint32_t key = osl_critical_enter();
    unsigned lost = s_logcat_lost;

    osl_critical_exit(key);
    return lost;
}

unsigned fml_log_buffer_seq(void)
{
    uint32_t key = osl_critical_enter();
    unsigned seq = (unsigned)s_logcat_total;

    osl_critical_exit(key);
    return seq;
}

unsigned fml_log_buffer_pump(unsigned *cursor, char *buf, unsigned cap,
                             unsigned *skipped)
{
    unsigned oldest;
    unsigned end;
    unsigned n = 0U;
    unsigned i;
    unsigned skip = 0U;
    uint32_t key;

    if (skipped != 0) {
        *skipped = 0U;
    }
    if (cursor == 0 || buf == 0 || cap == 0U) {
        return 0U;
    }
    key = osl_critical_enter();
    oldest = (unsigned)(s_logcat_total - s_logcat_count);
    /* 无符号差值判先后：跟随者被抢占很久、游标已被环绕过的情形，差值会
     * 回绕成大数，据此把游标推到最老字节并吐出被丢掉的字节数。 */
    if ((unsigned)(*cursor - oldest) > 0x7FFFFFFFU) {
        skip = oldest - *cursor;
        *cursor = oldest;
    }
    end = (unsigned)s_logcat_total;
    /* 判"游标还在末尾之前"要用 end - cursor：cursor < end 时 cursor - end
     * 是接近 2^32 的差值，条件恒假，pump 永远返回 0 —— 上板现象是 logcat
     * 只打统计行、一个字节正文都不回放。 */
    if ((unsigned)(end - *cursor) < 0x7FFFFFFFU) {
        unsigned avail = end - *cursor;

        n = (avail < cap) ? avail : cap;
        for (i = 0U; i < n; i++) {
            buf[i] = s_logcat[(*cursor + i) % FML_LOG_BUFFER_SIZE];
        }
        *cursor += n;
    }
    osl_critical_exit(key);
    if (skipped != 0) {
        *skipped = skip;
    }
    return n;
}

void fml_log_buffer_clear(void)
{
    uint32_t key = osl_critical_enter();

    /* 只把 count 清零，不动 s_logcat_total：head 必须始终等于 total % SIZE，
     * 否则跟随者的绝对游标会和下标映射错开。 */
    s_logcat_head = (unsigned)(s_logcat_total % FML_LOG_BUFFER_SIZE);
    s_logcat_count = 0U;
    s_logcat_lost = 0U;
    osl_critical_exit(key);
}

unsigned fml_log_uptime_ms(void)
{
    return (unsigned)osl_tick_now();
}

int fml_log_startup_banner(void)
{
    /* 串口实例/波特率来自 DTB；UART 没起来就什么都不打，也不记账。
     * 但要返回失败，让 main 把 g_boot_stage 落到 8 —— 否则“AT/日志口没起来”
     * 这件事只剩一个空白的启动日志，没有任何读数指向它。 */
    if (bsl_serial_init() != BSL_OK) {
        return -1;
    }
    /* newlib `_write` 的出口在 osl，真正的板级写口由 fml 接到 bsl。 */
    osl_debug_uart_set_writer(bsl_serial_write_bytes);
    fml_log_puts("\r\n");
    /* 启动握手行也要带层/子模块标签，和其它日志行同一套口径：谁打的一眼
     * 看得出来。前缀 12 B，黄金串因此从 40 B 变成 52 B（逐字节稳定的性质
     * 不变，test.py 的 BANNER 与各文档里的长度断言同步改过）。 */
    fml_log_puts("[FML][" FML_LOG_SUB_CORE "] ");
    fml_log_puts(g_fml_version.project);
    fml_log_puts(": ");
    put_serial_name(bsl_serial_label());
    fml_log_puts(" ");
    fml_log_put_dec((int)bsl_serial_baud());
    fml_log_puts(" debug ready\r\n");
    fml_log_puts("[FML][" FML_LOG_SUB_CORE "] version ");
    fml_log_puts(fml_version_text());
    fml_log_puts("\r\n");
    /* 板级时钟事实只打一份：它已经过了 fml_core 的闸门（与 HAL 的 HSE_VALUE /
     * LSE_VALUE 一致），打出来是给"换板后又跑起来了"一个可复核的读数——
     * 现场/日志里能直接看到 25 MHz 还是 8 MHz，不用再连调试器读 RAM。
     * 读不到就整行不打：启动闸门已经在上一步拦过，这里不再制造第二条错误路径。 */
    {
        uint32_t hse = 0U;
        uint32_t lse = 0U;

        if (bsl_clock_board_facts(&hse, &lse) == BSL_OK) {
            fml_log_puts("[FML][" FML_LOG_SUB_CORE "] hse ");
            fml_log_put_dec((int)hse);
            fml_log_puts(" lse ");
            fml_log_put_dec((int)lse);
            fml_log_puts("\r\n");
        }
    }
    return 0;
}

/* ---- /dev/log 节点：shell 口控制 USART1 日志总开关 ----
 *
 * 为什么要有它：`user` 档默认 `BSL_SERIAL_LOG_DEFAULT=0`，上电静默，唯一开关是
 * USART1 上的 `AT+LOG=1`。现场只接了 shell 那根线（USART3 / FT232）、或者对面是
 * 不发言的抓取器时，就没有任何入口能打开日志。这个节点把同一个开关复制到 shell
 * 控制面：`echo 1 > /dev/log/state` 等价 `AT+LOG=1`，`cat /dev/log/state` 等价 `AT+LOG?`。
 *
 * 它只管"打不打"，不管"打到哪"：日志仍走 USART1，所以 USART1 没接线时开了也看不见。
 * 要让日志从 shell 口出来，得换 writer，那是另一件事（两份 UART 驱动的结构项）。
 */

static int fml_log_vfs_read(void *ctx, int arg, char *buf, unsigned cap)
{
    (void)ctx;
    (void)arg;
    if (buf == 0 || cap == 0U) {
        return -1;
    }
    return fml_vfs_util_u32(buf, cap,
                            (uint32_t)((bsl_serial_log_enabled() != 0) ? 1U : 0U));
}

static int fml_log_vfs_write(void *ctx, int arg, const char *value)
{
    uint32_t parsed;
    int was_enabled;

    (void)ctx;
    (void)arg;
    if (fml_vfs_util_parse_u32(value, &parsed) != 0 || parsed > 1U) {
        return -1;
    }
    was_enabled = bsl_serial_log_enabled();
    bsl_serial_set_log_enabled((int)parsed);
    if (parsed != 0U && was_enabled == 0) {
        /* 与 AT+LOG=1 同口径：补发 ring 里此刻剩下的最近 256 B。 */
        fml_log_dump_ring();
    }
    return 0;
}

static const fml_vfs_node_t s_fml_log_vfs_node = {
    "/dev/log/state", "rw", "USART1 log 0|1",
    fml_log_vfs_read, fml_log_vfs_write, 0, 0, 12,
};

static void __attribute__((constructor)) fml_log_vfs_register_ctor(void)
{
    (void)fml_vfs_register(&s_fml_log_vfs_node);
}


