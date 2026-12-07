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
-include $(BUILD_DIR)/apl/main/src/main.d

ifeq ($(CONFIG_APL),y)
ifeq ($(CONFIG_APL_MAIN),y)
ifeq ($(CONFIG_APL_MAIN_SRC),y)
ifeq ($(CONFIG_APL_MAIN_SRC_MAIN),y)
LOCAL_OBJS += $(BUILD_DIR)/apl/main/src/main.o
$(BUILD_DIR)/apl/main/src/main.o: $(PROJECT_ROOT)/apl/main/src/main.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/apl/main/src/main.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/apl/main/src/main.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/apl/main/src"
