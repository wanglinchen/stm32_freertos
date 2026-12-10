/* Bootloader 主流程：boot_main.c
 *
 * 只做一件事：决定从哪个槽启动，然后把控制权交出去。
 *   1) 读 EEPROM 参数分区的 OTA 元数据（slot / imglen / imghash / btry）；
 *   2) 校验生效槽：向量表合法（SP 落在 SRAM/CCM、复位向量落在槽内）+ 长度不越界
 *      + CRC32 与元数据一致；
 *   3) 不合法就换另一个槽再看一次；btry 达到 BOOT_TRY_MAX 同样换槽（回滚）；
 *   4) btry 先加一落盘，再跳——顺序不能反：先跳的话崩溃了就没次数可记；
 *   5) 设 MSP、VTOR，跳到镜像的 Reset_Handler。
 *
 * 不做的事：不配 PLL（app 的 HAL 会配）、不初始化 SDRAM/外设、不开中断。
 * boot 全程 16 MHz HSI、无中断，唯一的外设是 UART1 与 I2C1 的两根脚。
 */

#include "boot_cfg.h"
#include "boot_crc32.h"
#include "boot_i2c.h"
#include "boot_ota.h"
#include "boot_uart.h"

#include "stm32f4xx.h"

#define BOOT_VERSION "V1"

/* 启动文件把所有异常/中断的默认目标都指向这里（app 侧由 osl_panic_fault 提供，
 * 带寄存器转储）。boot 没有 panic 子系统，就把它做成"打一行、停机"：
 * 真在 boot 里吃到中断，说明向量表或跳转参数错了，先停下来比跑飞更好查。 */
void UnhandledIRQ_Handler(void);

void UnhandledIRQ_Handler(void)
{
    boot_uart_puts("[BOOT] unexpected exception, halt\r\n");
    for (;;) {
    }
}

/* 跳转前必须把这三个都处理掉：NVIC 里残留的使能位、未清的中断、SysTick。
 * 只关 PRIMASK 不够——app 打开 PRIMASK 后，没清的 pending 位会立刻补一发
 * 中断，而那时 VTOR 已经指向 app，向量还没初始化，等于跑进野地址。 */
static void boot_cpu_quiet(void)
{
    unsigned i;

    for (i = 0U; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }
    SysTick->CTRL = 0UL;
    SysTick->LOAD = 0UL;
    SysTick->VAL = 0UL;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
}

/* 向量表合法性：SP 必须落在 192 KB SRAM 或 64 KB CCM 的顶端区内，
 * 复位向量必须落在槽自己的地址范围内（防止"镜像只写了一半"跳进 0xFF 区）。 */
static int boot_vectors_ok(uint32_t base, uint32_t bytes)
{
    uint32_t sp = *(volatile uint32_t *)base;
    uint32_t entry = *(volatile uint32_t *)(base + 4U);
    int sp_ok = ((sp >= 0x20000000UL && sp <= 0x20030000UL) ||
                 (sp >= 0x10000000UL && sp <= 0x10010000UL)) ? 1 : 0;
    int entry_ok = (entry >= base && entry < base + bytes &&
                    (entry & 1UL) != 0UL) ? 1 : 0;

    return (sp_ok != 0 && entry_ok != 0) ? 1 : 0;
}

static int boot_image_ok(uint32_t base, uint32_t bytes, uint32_t len, uint32_t crc)
{
    if (len == 0U || len > bytes) {
        return 0;
    }
    if (boot_vectors_ok(base, bytes) == 0) {
        return 0;
    }
    return (boot_crc32_flash(base, len) == crc) ? 1 : 0;
}

static void boot_jump(uint32_t base)
{
    uint32_t sp = *(volatile uint32_t *)base;
    uint32_t entry = *(volatile uint32_t *)(base + 4U);

    boot_cpu_quiet();
    SCB->VTOR = base;
    __DSB();
    __ISB();
    __set_MSP(sp);
    /* 不能写成函数调用后 return：那条路会把 boot 的返回地址压进 app 的栈。 */
    ((void (*)(void))entry)();
    for (;;) {
    }
}

static void boot_log_slot(const char *tag, uint32_t base)
{
    boot_uart_puts(tag);
    boot_uart_puts(" base=");
    boot_uart_hex32(base);
    boot_uart_puts("\r\n");
}

/* 两个槽都没有可用镜像时的去处。
 * 这里不 halt：halt 意味着"只能拆机用 DAP 重刷"，而 OTA 接收端只依赖串口，
 * 所以让它常驻等 'Y'，接上串口就能把板子救回来（自愈入口）。
 * 注意不同槽的镜像基址不同（A=0x08010000 / B=0x08080000），代码里全是绝对地址，
 * 所以"把 A 的字节搬到 B"是跑不起来的——真正能免拆机的自愈只有这一条：重推镜像。 */
static void boot_recovery(void)
{
    boot_uart_puts("[BOOT] no valid image in either slot, recovery mode\r\n");
    boot_uart_puts("[BOOT] send YMODEM ('Y') to restore slot B\r\n");
    for (;;) {
        if (boot_ota_poll_recovery() == 1) {
            boot_log_slot("[BOOT] jump", BOOT_SLOT_B_BASE);
            boot_jump(BOOT_SLOT_B_BASE);
        }
        boot_uart_puts("[BOOT] recovery: transfer failed, waiting again\r\n");
    }
}

int main(void)
{
    uint32_t slot;
    uint32_t base;
    uint32_t bytes;
    uint32_t other;
    uint32_t other_bytes;
    uint32_t len;
    uint32_t hash;
    uint32_t btry;
    int ok;

    boot_uart_init();
    boot_uart_puts("\r\n[BOOT] f429 bootloader " BOOT_VERSION " (HSI 16 MHz)\r\n");

    boot_i2c_init();
    if (boot_eeprom_probe() != 0) {
        boot_uart_puts("[BOOT] eeprom absent, no ota metadata, try slot A blindly\r\n");
        if (boot_vectors_ok(BOOT_SLOT_A_BASE, BOOT_SLOT_A_BYTES) == 0) {
            boot_uart_puts("[BOOT] slot A vectors invalid, halt\r\n");
            for (;;) {
            }
        }
        boot_log_slot("[BOOT] jump", BOOT_SLOT_A_BASE);
        boot_jump(BOOT_SLOT_A_BASE);
    }

    if (boot_cfg_load() != 0) {
        boot_uart_puts("[BOOT] cfg read failed, try slot A blindly\r\n");
        boot_jump(BOOT_SLOT_A_BASE);
    }

    /* 上电 200 ms 内收到 'Y' 就整段接收 YMODEM，烧 Slot B 并改写 metadata。
     * 放在读元数据之后：接收成功要往同一份 cfg 里写 slot=1/len/hash。 */
    {
        int ota = boot_ota_poll();

        if (ota == 1) {
            boot_log_slot("[BOOT] jump", BOOT_SLOT_B_BASE);
            boot_jump(BOOT_SLOT_B_BASE);
        }
        if (ota < 0) {
            boot_uart_puts("[BOOT] ota aborted, continue normal boot\r\n");
        }
    }

    slot = boot_cfg_get(BOOT_CFG_ID_SLOT, 0U);
    len = boot_cfg_get(BOOT_CFG_ID_IMGLEN, 0U);
    hash = boot_cfg_get(BOOT_CFG_ID_IMGHASH, 0U);
    btry = boot_cfg_get(BOOT_CFG_ID_BTRY, 0U);

    base = (slot == 0U) ? BOOT_SLOT_A_BASE : BOOT_SLOT_B_BASE;
    bytes = (slot == 0U) ? BOOT_SLOT_A_BYTES : BOOT_SLOT_B_BYTES;
    other = (slot == 0U) ? BOOT_SLOT_B_BASE : BOOT_SLOT_A_BASE;
    other_bytes = (slot == 0U) ? BOOT_SLOT_B_BYTES : BOOT_SLOT_A_BYTES;

    /* active_copy 是 0/1 的副本号（A/B），不是"有效"标志——打 A/B 更不容易误读。 */
    boot_uart_puts("[BOOT] cfg copy=");
    boot_uart_puts(boot_cfg_active_copy() == 0U ? "A" : "B");
    boot_uart_puts(" seq=");
    boot_uart_u32(boot_cfg_seq());
    boot_uart_puts(" slot=");
    boot_uart_u32(slot);
    boot_uart_puts(" len=");
    boot_uart_u32(len);
    boot_uart_puts(" hash=");
    boot_uart_hex32(hash);
    boot_uart_puts(" btry=");
    boot_uart_u32(btry);
    boot_uart_puts("\r\n");

    /* 没有元数据（len=0）的板子：只做向量表检查，不做 CRC——这对应"第一次
     * 刷 app、还没写过 OTA 参数"的现场，不能把它当坏镜像。 */
    ok = (len == 0U) ? boot_vectors_ok(base, bytes)
                     : boot_image_ok(base, bytes, len, hash);
    if (ok == 0) {
        boot_uart_puts("[BOOT] active image invalid, try other slot\r\n");
        if ((len != 0U && boot_image_ok(other, other_bytes, len, hash) != 0) ||
            (len == 0U && boot_vectors_ok(other, other_bytes) != 0)) {
            slot = (slot == 0U) ? 1U : 0U;
            base = other;
            bytes = other_bytes;
            btry = 0U;
            boot_cfg_set(BOOT_CFG_ID_SLOT, slot);
            boot_cfg_set(BOOT_CFG_ID_BTRY, 0U);
            (void)boot_cfg_flush();
            ok = 1;
        }
    }
    if (ok == 0) {
        boot_recovery();
    }

    if (btry >= BOOT_TRY_MAX) {
        boot_uart_puts("[BOOT] rollback: image failed ");
        boot_uart_u32(btry);
        boot_uart_puts(" boots, switch slot\r\n");
        if ((len != 0U && boot_image_ok(other, other_bytes, len, hash) != 0) ||
            (len == 0U && boot_vectors_ok(other, other_bytes) != 0)) {
            slot = (slot == 0U) ? 1U : 0U;
            base = other;
            bytes = other_bytes;
        } else {
            /* 备份槽里没有可用镜像：只能留在原槽再试一次，把这句打出来，
             * 否则日志看起来像"回滚成功"但槽号没变，现象无法解释。 */
            boot_uart_puts("[BOOT] rollback target empty/invalid, stay on slot ");
            boot_uart_puts((slot == 0U) ? "A" : "B");
            boot_uart_puts("\r\n");
        }
        btry = 0U;
        boot_cfg_set(BOOT_CFG_ID_SLOT, slot);
        boot_cfg_set(BOOT_CFG_ID_BTRY, 0U);
        (void)boot_cfg_flush();
    }

    /* 先记次数再跳：boot 自己跳过去之后就没机会写了。 */
    btry++;
    boot_cfg_set(BOOT_CFG_ID_BTRY, btry);
    if (boot_cfg_flush() != 0) {
        boot_uart_puts("[BOOT] warn: btry write failed (eeprom)\r\n");
    }
    boot_uart_puts("[BOOT] btry -> ");
    boot_uart_u32(btry);
    boot_uart_puts(", jump slot ");
    boot_uart_puts((slot == 0U) ? "A" : "B");
    boot_uart_puts("\r\n");
    boot_jump(base);
    return 0;
}
