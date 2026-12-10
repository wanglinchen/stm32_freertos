/*
 * Bootloader 链接脚本：boot/linker/stm32f429boot.ld
 *
 * 分区（STM32F429IGT6，1 MB 片内 flash，扇区 S0–S3 = 4×16 KB，S4 = 64 KB，
 * S5–S11 = 7×128 KB）：
 *   S0–S3  0x08000000–0x0800FFFF  64 KB   bootloader（本脚本）
 *   S4–S7  0x08010000–0x0807FFFF  448 KB  Slot A（app 链接脚本）
 *   S8–S11 0x08080000–0x080FFFFF  512 KB  Slot B（备用槽，镜像由上层搬运/落盘）
 *
 * 这里只声明 boot 自己的 64 KB：app 的槽位不是本镜像的地址空间，写进来会让
 * 链接器把越界当"段放不下"。boot 跳转用的槽地址是 boot_cfg.h 里的常量。
 */

ENTRY(Reset_Handler)

/* Boot 用满 192 KB SRAM 的最高端做栈：app 起来后会自己重设 MSP，
 * 所以 boot 的栈区在跳转后立即作废，不占 app 的地盘。 */
_estack = ORIGIN(RAM) + LENGTH(RAM);

_Min_Heap_Size = 0;
_Min_Stack_Size = 0x800;

MEMORY
{
  RAM    (xrw) : ORIGIN = 0x20000000, LENGTH = 192K
  ROM    (rx)  : ORIGIN = 0x08000000, LENGTH = 64K
}

SECTIONS
{
  /* 与 app 侧同名符号：SystemInit 用它在同一个源文件里给 SCB->VTOR 赋值，
   * boot 指向 0x08000000、app 指向自己槽位，两边都不用编译宏。 */
  __rom_start = ORIGIN(ROM);

  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >ROM

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)

    KEEP (*(.init))
    KEEP (*(.fini))

    . = ALIGN(4);
    _etext = .;
  } >ROM

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >ROM

  .ARM.extab (READONLY) :
  {
    . = ALIGN(4);
    *(.ARM.extab* .gnu.linkonce.armextab.*)
    . = ALIGN(4);
  } >ROM

  .ARM (READONLY) :
  {
    . = ALIGN(4);
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
    . = ALIGN(4);
  } >ROM

  .preinit_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
    . = ALIGN(4);
  } >ROM

  .init_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
    . = ALIGN(4);
  } >ROM

  .fini_array (READONLY) :
  {
    . = ALIGN(4);
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
    . = ALIGN(4);
  } >ROM

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> ROM

  . = ALIGN(4);
  .bss :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM

  ._user_heap_stack :
  {
    . = ALIGN(8);
    PROVIDE ( end = . );
    PROVIDE ( _end = . );
    __heap_start__ = .;
    . = . + _Min_Heap_Size;
    __heap_end__ = .;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM

  /* 整板 DTB：boot 也要按设备树取引脚与 I2C 参数，理由同 app 侧
   * （单一事实来源）。来源是 project/dts/fire_dtb.s 的 .incbin。 */
  .dtb (READONLY) :
  {
    . = ALIGN(4);
    _sdtb = .;
    KEEP(*(.dtb))
    . = ALIGN(4);
    _edtb = .;
  } >ROM

  /DISCARD/ :
  {
    *(.ccmram)
    *(.ccmram*)
  }

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
