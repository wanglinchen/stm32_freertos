/*
******************************************************************************
**
** @file        : STM32F429IGTx_FLASH.ld
**
** @author      : Adapted from the STM32CubeIDE STM32F429ZITx linker script
**
** @brief       : Linker script for STM32F429IGTx Device from STM32F4 series
**                      1024Kbytes ROM
**                      64Kbytes CCMRAM
**                      192Kbytes RAM
**
**                Set heap size, stack size and stack location according
**                to application requirements.
**
**                Set memory bank area and size if external memory is used
**
**  Target      : STMicroelectronics STM32
**
**  Distribution: The file is distributed as is, without any warranty
**                of any kind.
**
******************************************************************************
** @attention
**
** Copyright (c) 2022 STMicroelectronics.
** All rights reserved.
**
** This software is licensed under terms that can be found in the LICENSE file
** in the root directory of this software component.
** If no LICENSE file comes with this software, it is provided AS-IS.
**
******************************************************************************
*/

/* Entry Point */
ENTRY(Reset_Handler)

/* Highest address of the user mode stack */
_estack = ORIGIN(RAM) + LENGTH(RAM); /* end of "RAM" Ram type memory */

_Min_Heap_Size = 0x200; /* required amount of heap */
_Min_Stack_Size = 0x400; /* required amount of stack */

/* Memories definition */
MEMORY
{
  CCMRAM    (xrw)    : ORIGIN = 0x10000000,   LENGTH = 64K
  RAM    (xrw)    : ORIGIN = 0x20000000,   LENGTH = 192K
  /* App 运行在 Slot A：S4(64 KB) + S5–S7(3×128 KB) = 448 KB。
   * S0–S3（0x08000000–0x0800FFFF，64 KB）留给 bootloader，S8–S11
   * （0x08080000–0x080FFFFF，512 KB）留给 Slot B。改这里必须同步
   * boot/inc/boot_cfg.h 的槽常量与 boot 的链接脚本，否则 boot 会跳进空洞。
   *
   * Slot B（0x08080000 / 512 KB）用 `--slot b` 构建：build.py 会传
   * `-Wl,--defsym=__slot_origin=0x08080000,--defsym=__slot_len=0x80000`，
   * 下面是 DEFINED() 兜底成 Slot A —— 一份 ld 支持两个槽，不复制第二份。 */
  ROM    (rx)    : ORIGIN = DEFINED(__slot_origin) ? __slot_origin : 0x08010000,
                   LENGTH = DEFINED(__slot_len) ? __slot_len : 448K
}

/* Sections */
SECTIONS
{
  /* 本镜像的 ROM 基址，供 SystemInit 写 SCB->VTOR（system_stm32f4xx.c 引用）。
   * 由链接器给出而不是编译宏：换槽位只改 MEMORY 的 ORIGIN，向量表基址自动跟随。 */
  __rom_start = ORIGIN(ROM);

  /* The startup code into "ROM" Rom type memory */
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector)) /* Startup code */
    . = ALIGN(4);
  } >ROM

  /* 固件版本回读记录（fml/src/fml_version.c 的 .fw_version）。
   * 紧跟向量表放在 ROM 开头附近：回读只需读一小段就能命中，不必读满整片。
   * 内容是 ASCII：`FMLVER:<项目名>|<YYYYMMDD_VNN>|<日期>`，host 侧按 | 切分。
   * KEEP 防 --gc-sections 丢弃；成员由 -Wl,-u,g_fml_version_record 从 libfml.a 拉出。
   */
  .fw_version (READONLY) :
  {
    . = ALIGN(4);
    KEEP(*(.fw_version))
    . = ALIGN(4);
  } >ROM

  /* The program code and other data into "ROM" Rom type memory */
  .text :
  {
    . = ALIGN(4);
    *(.text)           /* .text sections (code) */
    *(.text*)          /* .text* sections (code) */
    *(.glue_7)         /* glue arm to thumb code */
    *(.glue_7t)        /* glue thumb to arm code */
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;        /* define a global symbols at end of code */
  } >ROM

  /* Constant data into "ROM" Rom type memory */
  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)         /* .rodata sections (constants, strings, etc.) */
    *(.rodata*)        /* .rodata* sections (constants, strings, etc.) */
    . = ALIGN(4);
  } >ROM

  .ARM.extab (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >ROM

  .ARM (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >ROM

  .preinit_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >ROM

  .init_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >ROM

  .fini_array (READONLY) : /* The READONLY keyword is only supported in GCC11 and later, remove it if using GCC10 or earlier. */
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >ROM

  /* Used by the startup to initialize data */
  _sidata = LOADADDR(.data);

  /* Initialized data sections into "RAM" Ram type memory */
  .data :
  {
    . = ALIGN(4);
    _sdata = .;        /* create a global symbol at data start */
    *(.data)           /* .data sections */
    *(.data*)          /* .data* sections */
    *(.RamFunc)        /* .RamFunc sections */
    *(.RamFunc*)       /* .RamFunc* sections */

    . = ALIGN(4);
    _edata = .;        /* define a global symbol at data end */

  } >RAM AT> ROM

  /* CCM-RAM section
  *
  * 本工程当前不启用 CCMRAM：ST 模板给 .ccmram 分配了 CCMRAM 地址，但
  * startup_stm32f429xx.s 只搬 .data、只清 .bss，没有 ccmram 的拷贝/清零循环，
  * 任何 __attribute__((section(".ccmram"))) 的已初始化变量都会拿到垃圾值且链接不报错。
  *
  * 现在改为显式 DISCARD：真有人往里放变量时会在链接期直接失败，而不是悄悄出错。
  * 要启用 CCMRAM 必须同时补三件事：
  *   1) startup 里加 _siccmram -> _sccmram 的拷贝循环；
  *   2) startup 里加 _sccmram -> _eccmram 的 bss 清零（.ccmram 里的未初始化符号）；
  *   3) 恢复本节并去掉下面 /DISCARD/ 里的两条 *(.ccmram*)。
  */

  /* Uninitialized data section into "RAM" Ram type memory */
  . = ALIGN(4);
  .bss :
  {
    /* This is used by the startup in order to initialize the .bss section */
    _sbss = .;         /* define a global symbol at bss start */
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)

    . = ALIGN(4);
    _ebss = .;         /* define a global symbol at bss end */
    __bss_end__ = _ebss;
  } >RAM

  /* 复位不清的 RAM：panic 现场跨复位保留。
   *
   * startup_stm32f429xx.s 只清 _sbss.._ebss，本段落在 .bss 之外且是 NOLOAD，
   * 因此 Reset_Handler 不会碰它，掉电以外的复位（IWDG / NRST / 软件复位）都能
   * 把上一次的 g_panic_record 原样留在 RAM 里。上电时内容是随机的，判据是记录
   * 自身 magic（0x50414E43），不是本段地址。
   *
   * 谁改这里都要同步：scripts/build/build.py verify 会断言 g_panic_record 落在
   * [ _snoinit, _enoinit ) 之内，挪回 .bss 会直接红。 */
  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    _snoinit = .;
    . = . + 8;      /* 隔离带：.bss 清零循环目前是“先比后写”（bcc），这里再留 8 B，
                       将来循环改成先写后判时也不会碰到 record 的第一个字 */
    *(.noinit)
    *(.noinit*)
    . = ALIGN(4);
    _enoinit = .;
  } >RAM

  /* User_heap_stack section, used to check that there is enough "RAM" Ram  type memory left */
  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );

    /* newlib 的 malloc 只能从这里取内存：osl/src/osl_boot.c 的 _sbrk
     * 以这两个符号为界，越界直接 panic(5)。512 字节只够 printf 一类小临时，
     * 长期分配请用 FreeRTOS 的 pvPortMalloc（32 KB heap_4）。 */
    __heap_start__ = .;
    . = . + _Min_Heap_Size;
    __heap_end__ = .;

    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM

  /*
   * 只丢段，不丢库。
   *
   * 这里曾写 libc.a ( * ) / libm.a ( * ) / libgcc.a ( * )，本意是整包丢弃三个编译器
   * 运行库。但 GNU ld 13.3.1 只认段名通配，"按归档名 + 成员通配"的表达式静默无效：
   * 把 libc.a 换成真库名 libc_nano.a 之后链接照样成功、text 一字未减（实测 10520 →
   * 10520，data / bss 同样不变）。那三行什么也没挡住，只留下"已挡住"的假印象。
   *
   * 这类意图只能放到产物侧人工核对：从 map 取每家库实际被提取的成员逐一过一遍
   * （原判据 collect_lib_member_errors() 已随 2026-11-22 门禁删除）—— 出现 printf
   * 家族、浮点除法的软件实现、动态分配这类成员，就是体积在悄悄涨。
   *
   * 下面两条对段名有效（ld 支持段名通配）：CCMRAM 的拷贝/清零循环从未实现，所以任何
   * 落进 .ccmram 的变量都必须在这里被丢掉，否则链接报
   * "defined in discarded section '.ccmram'"。
   */
  /DISCARD/ :
  {
    *(.ccmram)
    *(.ccmram*)
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }

  /* 整板 DTB（dtc 产物，由 project/dts/fire_dtb.s 的 .incbin 引入）。
   *
   * 运行期由 bsl_fdt 遍历解析：设备的唯一描述是 DTS，不再由构建期 Python 把
   * 事实摊成 C 常量。必须留在 ROM 且不可被 gc —— 靠 KEEP + used 双重保证，
   * 否则没人引用 bsl_dtb_start 时链接器会把整个段丢掉，运行期读到空指针。
   *
   * 谁改这里都要同步：`project/dts/fire_dtb.s` 的 .incbin 与 `bsl_fdt_init` 的校验
   * 前提都建立在这两个符号上。原按段跨度对拍 .dtb 的判据已随 2026-11-22 门禁
   * 删除，改完段布局要自己用 arm-none-eabi-nm 核对两符号仍落在 .dtb 段内。
   *
   * SUBALIGN(4) 强制输入段按 4 字节对齐：`.dtb` 的输入段自带 16 字节对齐，
   * 若让输出段继承它，`.data` 结尾到 `.dtb` 开头会留 8 字节空洞；objcopy 出的
   * bin 把空洞填 0，而 openocd 只写有内容的字节，flash 里是 0xFF —— OTA 的
   * CRC32 按 bin 计算、boot 按 flash 计算，两份就对不上（实测 CRC 0x136054a6
   * vs 0x82fb3ab1）。镜像必须洞-free，CRC 才能覆盖到"真正被写进 flash 的字节"。
   */
  .dtb (READONLY) : SUBALIGN(4)
  {
    . = ALIGN(4);
    _sdtb = .;
    KEEP(*(.dtb))
    . = ALIGN(4);
    _edtb = .;
  } >ROM
}
