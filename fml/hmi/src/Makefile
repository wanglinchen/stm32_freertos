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
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
-include $(BUILD_DIR)/fml/hmi/src/fml_beep.d
-include $(BUILD_DIR)/fml/hmi/src/fml_key.d
-include $(BUILD_DIR)/fml/hmi/src/fml_lcd.d
-include $(BUILD_DIR)/fml/hmi/src/fml_led.d
-include $(BUILD_DIR)/fml/hmi/src/fml_tpad.d

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_BEEP),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_beep.o
$(BUILD_DIR)/fml/hmi/src/fml_beep.o: $(PROJECT_ROOT)/fml/hmi/src/fml_beep.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/hmi/src/fml_beep.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/hmi/src/fml_beep.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_KEY),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_key.o
$(BUILD_DIR)/fml/hmi/src/fml_key.o: $(PROJECT_ROOT)/fml/hmi/src/fml_key.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/hmi/src/fml_key.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/hmi/src/fml_key.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_LCD),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_lcd.o
$(BUILD_DIR)/fml/hmi/src/fml_lcd.o: $(PROJECT_ROOT)/fml/hmi/src/fml_lcd.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/hmi/src/fml_lcd.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/hmi/src/fml_lcd.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_LED),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_led.o
$(BUILD_DIR)/fml/hmi/src/fml_led.o: $(PROJECT_ROOT)/fml/hmi/src/fml_led.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/hmi/src/fml_led.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/hmi/src/fml_led.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_TPAD),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_tpad.o
$(BUILD_DIR)/fml/hmi/src/fml_tpad.o: $(PROJECT_ROOT)/fml/hmi/src/fml_tpad.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/hmi/src/fml_tpad.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/hmi/src/fml_tpad.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml/hmi/src"
