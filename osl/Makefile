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
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/osl_boot.o
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/osl_health.o
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/osl_log.o
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/osl_panic.o
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/osl_thread.o
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_EVENT_GROUPS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/event_groups.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_HEAP_4),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/heap_4.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_LIST),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/list.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_PORT_M4),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/port_m4.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_QUEUE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/queue.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_STREAM_BUFFER),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/stream_buffer.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_SRC),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_SRC_VENDOR_FREERTOS_TASKS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/src/vendor/freertos/tasks.o
endif
endif
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libosl.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/osl/inc all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/osl/src all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/osl" "$(TARGET_DIR)/lib/libosl.a"
