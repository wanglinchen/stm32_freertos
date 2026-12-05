# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

INCLUDE_DIRS :=
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc/vendor/freertos
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc/vendor/freertos/portable/GCC/ARM_CM4F
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/arch/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/chip/register/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/periph/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_AT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_at.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_CLASS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_class.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_CORE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_core.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_log.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_PANIC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_panic.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_SHELL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_shell.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_VERSION),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_version.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_VFS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/core/fml_vfs.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_HMI),y)
ifeq ($(CONFIG_FML_SRC_HMI_FML_BEEP),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/hmi/fml_beep.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_HMI),y)
ifeq ($(CONFIG_FML_SRC_HMI_FML_KEY),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/hmi/fml_key.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_HMI),y)
ifeq ($(CONFIG_FML_SRC_HMI_FML_LED),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/hmi/fml_led.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_HMI),y)
ifeq ($(CONFIG_FML_SRC_HMI_FML_TPAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/hmi/fml_tpad.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_STORAGE),y)
ifeq ($(CONFIG_FML_SRC_STORAGE_FML_EEPROM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/src/storage/fml_eeprom.o
endif
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libfml.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/src all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml" "$(TARGET_DIR)/lib/libfml.a"
