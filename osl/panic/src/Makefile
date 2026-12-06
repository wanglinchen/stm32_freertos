# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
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
-include $(BUILD_DIR)/osl/panic/src/osl_panic.d
-include $(BUILD_DIR)/osl/panic/src/osl_panic_fault.d
-include $(BUILD_DIR)/osl/panic/src/osl_panic_record.d

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic.o
$(BUILD_DIR)/osl/panic/src/osl_panic.o: $(PROJECT_ROOT)/osl/panic/src/osl_panic.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/panic/src/osl_panic.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/panic/src/osl_panic.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC_FAULT),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic_fault.o
$(BUILD_DIR)/osl/panic/src/osl_panic_fault.o: $(PROJECT_ROOT)/osl/panic/src/osl_panic_fault.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/panic/src/osl_panic_fault.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/panic/src/osl_panic_fault.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_PANIC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC),y)
ifeq ($(CONFIG_OSL_PANIC_SRC_OSL_PANIC_RECORD),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/panic/src/osl_panic_record.o
$(BUILD_DIR)/osl/panic/src/osl_panic_record.o: $(PROJECT_ROOT)/osl/panic/src/osl_panic_record.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/panic/src/osl_panic_record.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/panic/src/osl_panic_record.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/osl/panic/src"
