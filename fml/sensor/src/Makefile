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
-include $(BUILD_DIR)/fml/sensor/src/fml_als.d
-include $(BUILD_DIR)/fml/sensor/src/fml_imu.d
-include $(BUILD_DIR)/fml/sensor/src/fml_mag.d

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_ALS),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_als.o
$(BUILD_DIR)/fml/sensor/src/fml_als.o: $(PROJECT_ROOT)/fml/sensor/src/fml_als.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/sensor/src/fml_als.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/sensor/src/fml_als.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_IMU),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_imu.o
$(BUILD_DIR)/fml/sensor/src/fml_imu.o: $(PROJECT_ROOT)/fml/sensor/src/fml_imu.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/sensor/src/fml_imu.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/sensor/src/fml_imu.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_MAG),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_mag.o
$(BUILD_DIR)/fml/sensor/src/fml_mag.o: $(PROJECT_ROOT)/fml/sensor/src/fml_mag.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/sensor/src/fml_mag.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/sensor/src/fml_mag.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml/sensor/src"
