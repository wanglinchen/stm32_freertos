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
INCLUDE_DIRS += $(PROJECT_ROOT)/out/generated
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
ARCHIVE_OBJS :=
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_BOOT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/core/src/osl_boot.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_HEALTH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/core/src/osl_health.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/core/src/osl_log.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_SYSCALLS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/core/src/osl_syscalls.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_THREAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/core/src/osl_thread.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC_FAULT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic_fault.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC_RECORD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic_record.o
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_EVENT_GROUPS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/event_groups.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_HEAP_4),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/heap_4.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_LIST),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/list.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_PORT_M4),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/port_m4.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_QUEUE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/queue.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_STREAM_BUFFER),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.o
endif
endif
endif
endif
endif
ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_TASKS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/tasks.o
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
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/osl/core all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/osl/panic all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/osl/vendor all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/osl" "$(TARGET_DIR)/lib/libosl.a"
