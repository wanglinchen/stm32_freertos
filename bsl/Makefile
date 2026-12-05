# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

INCLUDE_DIRS :=
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/arch/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/chip/register/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/periph/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_BEEP),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_beep.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_CORE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_core.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_EEPROM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_eeprom.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_FDT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_fdt.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_GPIO),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_gpio.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_I2C),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_i2c.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_KEY),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_key.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_LED),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_led.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_log.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_SERIAL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_serial.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_SHELL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_shell.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_TPAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_tpad.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_UART),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_uart.o
endif
endif
endif
ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_UID),y)
ARCHIVE_OBJS += $(BUILD_DIR)/bsl/src/bsl_uid.o
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libbsl.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/bsl/src all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl" "$(TARGET_DIR)/lib/libbsl.a"
