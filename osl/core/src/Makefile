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
-include $(BUILD_DIR)/osl/core/src/osl_boot.d
-include $(BUILD_DIR)/osl/core/src/osl_health.d
-include $(BUILD_DIR)/osl/core/src/osl_log.d
-include $(BUILD_DIR)/osl/core/src/osl_syscalls.d
-include $(BUILD_DIR)/osl/core/src/osl_thread.d

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_BOOT),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/core/src/osl_boot.o
$(BUILD_DIR)/osl/core/src/osl_boot.o: $(PROJECT_ROOT)/osl/core/src/osl_boot.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/core/src/osl_boot.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/core/src/osl_boot.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_HEALTH),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/core/src/osl_health.o
$(BUILD_DIR)/osl/core/src/osl_health.o: $(PROJECT_ROOT)/osl/core/src/osl_health.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/core/src/osl_health.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/core/src/osl_health.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_LOG),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/core/src/osl_log.o
$(BUILD_DIR)/osl/core/src/osl_log.o: $(PROJECT_ROOT)/osl/core/src/osl_log.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/core/src/osl_log.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/core/src/osl_log.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_SYSCALLS),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/core/src/osl_syscalls.o
$(BUILD_DIR)/osl/core/src/osl_syscalls.o: $(PROJECT_ROOT)/osl/core/src/osl_syscalls.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/core/src/osl_syscalls.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/core/src/osl_syscalls.d
endif
endif
endif
endif

ifeq ($(CONFIG_OSL),y)
ifeq ($(CONFIG_OSL_CORE),y)
ifeq ($(CONFIG_OSL_CORE_SRC),y)
ifeq ($(CONFIG_OSL_CORE_SRC_OSL_THREAD),y)
LOCAL_OBJS += $(BUILD_DIR)/osl/core/src/osl_thread.o
$(BUILD_DIR)/osl/core/src/osl_thread.o: $(PROJECT_ROOT)/osl/core/src/osl_thread.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/osl/core/src/osl_thread.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/osl/core/src/osl_thread.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/osl/core/src"
