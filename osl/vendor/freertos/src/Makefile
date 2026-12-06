# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../../..)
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
-include $(BUILD_DIR)/osl/vendor/freertos/src/event_groups.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/heap_4.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/list.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/port_m4.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/queue.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.d
-include $(BUILD_DIR)/osl/vendor/freertos/src/tasks.d

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_VENDOR),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC),y)
ifeq ($(CONFIG_OSL_VENDOR_FREERTOS_SRC_EVENT_GROUPS),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/event_groups.o
$(BUILD_DIR)/osl/vendor/freertos/src/event_groups.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/event_groups.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/event_groups.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/event_groups.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/heap_4.o
$(BUILD_DIR)/osl/vendor/freertos/src/heap_4.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/heap_4.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/heap_4.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/heap_4.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/list.o
$(BUILD_DIR)/osl/vendor/freertos/src/list.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/list.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/list.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/list.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/port_m4.o
$(BUILD_DIR)/osl/vendor/freertos/src/port_m4.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/port_m4.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/port_m4.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/port_m4.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/queue.o
$(BUILD_DIR)/osl/vendor/freertos/src/queue.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/queue.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/queue.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/queue.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.o
$(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/stream_buffer.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/stream_buffer.d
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
LOCAL_OBJS += $(BUILD_DIR)/osl/vendor/freertos/src/tasks.o
$(BUILD_DIR)/osl/vendor/freertos/src/tasks.o: $(PROJECT_ROOT)/osl/vendor/freertos/src/tasks.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/vendor/freertos/src/tasks.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/vendor/freertos/src/tasks.d
endif
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/osl/vendor/freertos/src"
