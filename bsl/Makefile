# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

INCLUDE_DIRS :=
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/panic/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/vendor/freertos/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/vendor/freertos/inc/portable/GCC/ARM_CM4F
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/arch/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/chip/register/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/periph/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/bus/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/dev/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_CAN),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_can.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_ETH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_eth.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_GPIO),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_gpio.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_I2C),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_i2c.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_RS232),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_rs232.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_RS485),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_rs485.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_sd.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SDRAM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_sdram.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SERIAL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_serial.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SHELL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_shell.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SPI),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_spi.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_UART),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_uart.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_UART_PORT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_uart_port.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_USB),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_usb.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_CLOCK),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_clock.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_CORE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_core.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_DTS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_dts.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_FDT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_fdt.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_log.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_UID),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_uid.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_AP3216C),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_BEEP),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_beep.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_EEPROM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_eeprom.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_HMC5883L),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_KEY),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_key.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_LED),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_led.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_MPU6050),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_NAND),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_nand.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_SPI_FLASH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_TPAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_tpad.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_WIFI),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_wifi.o
endif
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_WM8978),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_wm8978.o
endif
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libbsl.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/bsl/bus all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/bsl/core all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/bsl/dev all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl" "$(TARGET_DIR)/lib/libbsl.a"
