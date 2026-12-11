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
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/bus/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/core/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/dev/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
-include $(BUILD_DIR)/bsl/core/src/bsl_clock.d
-include $(BUILD_DIR)/bsl/core/src/bsl_core.d
-include $(BUILD_DIR)/bsl/core/src/bsl_dts.d
-include $(BUILD_DIR)/bsl/core/src/bsl_fdt.d
-include $(BUILD_DIR)/bsl/core/src/bsl_log.d
-include $(BUILD_DIR)/bsl/core/src/bsl_uid.d

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_CLOCK),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_clock.o
$(BUILD_DIR)/bsl/core/src/bsl_clock.o: $(PROJECT_ROOT)/bsl/core/src/bsl_clock.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_clock.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_clock.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_CORE),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_core.o
$(BUILD_DIR)/bsl/core/src/bsl_core.o: $(PROJECT_ROOT)/bsl/core/src/bsl_core.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_core.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_core.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_DTS),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_dts.o
$(BUILD_DIR)/bsl/core/src/bsl_dts.o: $(PROJECT_ROOT)/bsl/core/src/bsl_dts.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_dts.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_dts.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_FDT),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_fdt.o
$(BUILD_DIR)/bsl/core/src/bsl_fdt.o: $(PROJECT_ROOT)/bsl/core/src/bsl_fdt.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_fdt.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_fdt.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_LOG),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_log.o
$(BUILD_DIR)/bsl/core/src/bsl_log.o: $(PROJECT_ROOT)/bsl/core/src/bsl_log.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_log.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_log.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_CORE),y)
ifeq ($(CONFIG_BSL_CORE_SRC),y)
ifeq ($(CONFIG_BSL_CORE_SRC_BSL_UID),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/core/src/bsl_uid.o
$(BUILD_DIR)/bsl/core/src/bsl_uid.o: $(PROJECT_ROOT)/bsl/core/src/bsl_uid.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/core/src/bsl_uid.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/core/src/bsl_uid.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl/core/src"
