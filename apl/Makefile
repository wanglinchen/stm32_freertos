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
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/audio/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/bus/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/comm/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/hmi/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/sensor/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/storage/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/bus/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/dev/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/apl/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/apl/debug/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/apl/hmi/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/apl/main/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_CORE),y)
ifeq ($(CONFIG_APL_CORE_SRC),y)
ifeq ($(CONFIG_APL_CORE_SRC_APL_CORE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/core/src/apl_core.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_DEBUG),y)
ifeq ($(CONFIG_APL_DEBUG_SRC),y)
ifeq ($(CONFIG_APL_DEBUG_SRC_APL_AT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/debug/src/apl_at.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_DEBUG),y)
ifeq ($(CONFIG_APL_DEBUG_SRC),y)
ifeq ($(CONFIG_APL_DEBUG_SRC_APL_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/debug/src/apl_log.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_DEBUG),y)
ifeq ($(CONFIG_APL_DEBUG_SRC),y)
ifeq ($(CONFIG_APL_DEBUG_SRC_APL_SHELL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/debug/src/apl_shell.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_HMI),y)
ifeq ($(CONFIG_APL_HMI_SRC),y)
ifeq ($(CONFIG_APL_HMI_SRC_APL_KEY),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/hmi/src/apl_key.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_HMI),y)
ifeq ($(CONFIG_APL_HMI_SRC),y)
ifeq ($(CONFIG_APL_HMI_SRC_APL_LED),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/hmi/src/apl_led.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_HMI),y)
ifeq ($(CONFIG_APL_HMI_SRC),y)
ifeq ($(CONFIG_APL_HMI_SRC_APL_TPAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/hmi/src/apl_tpad.o
endif
endif
endif
endif
ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_MAIN),y)
ifeq ($(CONFIG_APL_MAIN_SRC),y)
ifeq ($(CONFIG_APL_MAIN_SRC_MAIN),y)
ARCHIVE_OBJS += $(BUILD_DIR)/apl/main/src/main.o
endif
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libapl.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/apl/core all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/apl/debug all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/apl/hmi all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/apl/main all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/apl" "$(TARGET_DIR)/lib/libapl.a"
