# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
# 工具链：优先 STM32_TOOLCHAIN_ROOT，否则 tool/build/<平台>；include 由各层 Makefile 管。
ifdef STM32_TOOLCHAIN_ROOT
TOOLCHAIN_ROOT := $(STM32_TOOLCHAIN_ROOT)
else ifeq ($(OS),Windows_NT)
TOOLCHAIN_ROOT := $(firstword $(wildcard $(PROJECT_ROOT)/tool/build/win_x86_64) $(wildcard $(PROJECT_ROOT)/tool/arm-gnu-toolchain-*))
else
TOOLCHAIN_ROOT := $(firstword $(wildcard $(PROJECT_ROOT)/tool/build/linux_x86_64) $(wildcard $(PROJECT_ROOT)/tool/arm-gnu-toolchain-*))
endif
ifeq ($(OS),Windows_NT)
ifeq ($(wildcard $(TOOLCHAIN_ROOT)/bin/arm-none-eabi-gcc.exe),)
PREFIX := arm-none-eabi-
else
PREFIX := $(TOOLCHAIN_ROOT)/bin/arm-none-eabi-
endif
else
ifeq ($(wildcard $(TOOLCHAIN_ROOT)/bin/arm-none-eabi-gcc),)
PREFIX := arm-none-eabi-
else
PREFIX := $(TOOLCHAIN_ROOT)/bin/arm-none-eabi-
endif
endif
CC := $(PREFIX)gcc
CXX := $(PREFIX)g++
AS := $(PREFIX)gcc -x assembler-with-cpp
AR := $(PREFIX)ar
OBJCOPY := $(PREFIX)objcopy
GDB := $(PREFIX)gdb
SIZE := $(PREFIX)size
ifeq ($(OS),Windows_NT)
PYTHON := python
else
PYTHON := python3
endif
# 本机 Windows 工具链自带的 rm.exe 实测会返回 0 但不删文件；清理走带重试的脚本。
PYTHON_RM := "$(PYTHON)" "$(PROJECT_ROOT)/scripts/build/rm_paths.py"
# 默认对齐 userdebug（-Og/-g3）；user 用 make user 或 build.py build（-Os/-g0）。?= 可被命令行覆盖。
OPT ?= -Og
DEBUG ?= -g3
REPRO := -ffile-prefix-map=$(PROJECT_ROOT)=.
ALLOC_GUARD := -include $(PROJECT_ROOT)/osl/core/inc/osl_alloc_guard.h
VERSION_DEFS ?=
# 两档的串口日志上电默认值：user 静默，userdebug 打开。运行期仍可用 AT+LOG=1/0 切换。
ifeq ($(BUILD_VARIANT),user)
SERIAL_LOG_DEFAULT := 0
else
SERIAL_LOG_DEFAULT := 1
endif
SERIAL_LOG_DEFS := -DBSL_SERIAL_LOG_DEFAULT=$(SERIAL_LOG_DEFAULT)
CPU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CHIP_DEFS = $(foreach config,$(filter CONFIG_STM32%,$(.VARIABLES)),$(if $(filter y,$($(config))),-D$(subst XX,xx,$(patsubst CONFIG_%,%,$(config)))))
CFLAGS = $(CPU_FLAGS) $(CHIP_DEFS) $(OPT) $(DEBUG) $(REPRO) $(ALLOC_GUARD) -std=c11 -ffunction-sections -fdata-sections -fno-common -Wall -Wextra -Werror -fstack-usage -Wmissing-prototypes -Wstrict-prototypes $(INCLUDES) $(VERSION_DEFS) $(SERIAL_LOG_DEFS)
CXXFLAGS = $(CPU_FLAGS) $(CHIP_DEFS) $(OPT) $(DEBUG) $(REPRO) $(ALLOC_GUARD) -std=c++17 -ffunction-sections -fdata-sections -fno-exceptions -fno-rtti -Wall -Wextra -Werror -fstack-usage $(INCLUDES) $(VERSION_DEFS)
ASFLAGS = $(CPU_FLAGS) $(CHIP_DEFS) $(OPT) $(DEBUG) $(REPRO) $(INCLUDES)
LDSCRIPT := $(PROJECT_ROOT)/hal/chip/linker/stm32f429igx_flash.ld
# 链接强制引用 _sbrk / __malloc_lock / _write，避免 --gc-sections 与 libc 空桩抢先。
# API_KEEP 是公开 API 的链接根；没有调用方的骨架入口也要在镜像里留下符号。
# 功能模块的自注册入口另算：模块靠 ctor 登记节点，ctor 在静态库成员里，
# 没有 -u 根就整个 .o 不进链接（build 全绿，节点表里却没有它）。这几行必须
# 跟着 CONFIG_<模块> 走 —— 模块关掉时留一个 -u 会挂出没人定义的空引用。
# .config 在本文件之后 include，所以这里只能写惰性展开（= 而非 :=）。
MODULE_LINK_ROOTS = $(if $(filter y,$(CONFIG_TPAD)),fml_tpad_register_node) $(if $(filter y,$(CONFIG_TPAD)),apl_tpad_poll) $(if $(filter y,$(CONFIG_EEPROM)),fml_eeprom_register_node) $(if $(filter y,$(CONFIG_EEPROM)),fml_cfg_nodes_register) $(if $(filter y,$(CONFIG_BEEP)),fml_beep_register_node) $(if $(filter y,$(CONFIG_IMU)),fml_imu_register_node) $(if $(filter y,$(CONFIG_I2C)),fml_i2c_register_node) $(if $(filter y,$(CONFIG_MAG)),fml_mag_register_node) $(if $(filter y,$(CONFIG_ALS)),fml_als_register_node) $(if $(filter y,$(CONFIG_FLASH)),fml_flash_register_node) $(if $(filter y,$(CONFIG_AUDIO)),fml_audio_register_node) $(if $(filter y,$(CONFIG_CAN)),fml_can_register_node) $(if $(filter y,$(CONFIG_SDRAM)),fml_sdram_register_node) $(if $(filter y,$(CONFIG_RS232)),fml_rs232_register_node) $(if $(filter y,$(CONFIG_RS485)),fml_rs485_register_node) $(if $(filter y,$(CONFIG_ETH)),fml_eth_register_node) $(if $(filter y,$(CONFIG_USB)),fml_usb_register_node) $(if $(filter y,$(CONFIG_SD)),fml_sd_register_node) $(if $(filter y,$(CONFIG_SD)),fml_sd_fat_register_node)
API_KEEP_MODULES = $(foreach sym,$(MODULE_LINK_ROOTS),-Wl,-u,$(sym))
API_KEEP = -Wl,-u,apl_led_register_task -Wl,-u,apl_key_register_task -Wl,-u,apl_at_register_task -Wl,-u,apl_shell_register_task -Wl,-u,apl_log_mod_puts -Wl,-u,bsl_fdt_by_phandle -Wl,-u,bsl_fdt_child -Wl,-u,bsl_fdt_child_count -Wl,-u,bsl_fdt_find -Wl,-u,bsl_fdt_prop_cells -Wl,-u,bsl_fdt_prop_flag -Wl,-u,bsl_fdt_prop_string -Wl,-u,bsl_fdt_prop_u32 -Wl,-u,bsl_core_init -Wl,-u,bsl_core_peripheral_init -Wl,-u,bsl_log_mod_puts -Wl,-u,bsl_serial_write -Wl,-u,bsl_serial_write_bytes -Wl,-u,bsl_serial_write_raw -Wl,-u,bsl_serial_write_bytes_raw -Wl,-u,bsl_serial_set_log_enabled -Wl,-u,bsl_serial_log_enabled -Wl,-u,bsl_serial_set_log_level -Wl,-u,bsl_serial_log_level -Wl,-u,bsl_serial_read_byte -Wl,-u,bsl_serial_rx_dropped -Wl,-u,bsl_serial_rx_errors -Wl,-u,bsl_shell_init -Wl,-u,bsl_shell_label -Wl,-u,bsl_shell_baud -Wl,-u,bsl_shell_write -Wl,-u,bsl_shell_write_bytes -Wl,-u,bsl_shell_read_byte -Wl,-u,bsl_shell_rx_dropped -Wl,-u,bsl_shell_rx_errors -Wl,-u,fml_at_init -Wl,-u,fml_at_poll -Wl,-u,fml_log_mod_puts -Wl,-u,fml_log_set_level -Wl,-u,fml_log_get_level -Wl,-u,fml_log_level_name -Wl,-u,fml_log_put_dec -Wl,-u,fml_log_puts -Wl,-u,fml_log_startup_banner -Wl,-u,g_fml_version_record -Wl,-u,fml_version_text -Wl,-u,fml_vfs_register -Wl,-u,fml_vfs_lookup -Wl,-u,fml_vfs_count -Wl,-u,fml_vfs_at -Wl,-u,fml_vfs_read -Wl,-u,fml_vfs_write -Wl,-u,fml_led_handle_set_manual_level -Wl,-u,fml_led_handle_get_level -Wl,-u,fml_led_handle_manual_active -Wl,-u,fml_led_handle_release_manual -Wl,-u,fml_beep_init -Wl,-u,fml_beep_handle_get -Wl,-u,fml_shell_init -Wl,-u,fml_shell_poll -Wl,-u,hal_log_mod_puts -Wl,-u,hal_log_set_writer -Wl,-u,hal_log_set_level -Wl,-u,hal_log_level -Wl,-u,hal_log_level_allows -Wl,-u,osl_debug_uart_write -Wl,-u,osl_debug_uart_set_writer -Wl,-u,osl_health_stack_mark -Wl,-u,osl_log_mod_puts -Wl,-u,osl_thread_create -Wl,-u,osl_thread_delay_ms -Wl,-u,osl_thread_delay_until -Wl,-u,osl_thread_stack_high_watermark -Wl,-u,osl_tick_now $(API_KEEP_MODULES)
# --slot b：把 app 链到 Slot B（0x08080000 / 512K）。链接脚本用 DEFINED() 读这两个
# 符号，缺省就是 Slot A；只保留同一个 ld 文件，不复制第二份，避免两处漂移。
# 这段必须写在本生成器里：toolchain.make 是自动生成的，只改生成物会在下次
# build.py update 时被冲掉（Slot B 镜像就会悄悄退回 Slot A 链接地址）。
SLOT ?= a
# 逗号在 make 函数参数里是分隔符，直接写 -Wl,--defsym 会被 $(if) 从逗号处截断，
# 所以先存成变量 comma。
comma := ,
SLOT_DEFS = $(if $(filter b,$(SLOT)),-Wl$(comma)--defsym=__slot_origin=0x08080000 -Wl$(comma)--defsym=__slot_len=0x00080000,)
LDFLAGS = $(CPU_FLAGS) -T$(LDSCRIPT) $(SLOT_DEFS) -nostartfiles -Wl,--gc-sections -Wl,-Map=$(TARGET_DIR)/$(PRODUCT_NAME).map -Wl,-u,_sbrk -Wl,-u,__malloc_lock -Wl,-u,_write $(API_KEEP) --specs=nano.specs --specs=nosys.specs
LDLIBS := -lc -lm -lgcc
