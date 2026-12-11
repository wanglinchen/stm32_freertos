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
-include $(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_beep.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_eeprom.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_key.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_led.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_nand.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_tpad.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_wifi.d
-include $(BUILD_DIR)/bsl/dev/src/bsl_wm8978.d

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_AP3216C),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.o
$(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_ap3216c.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_ap3216c.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_BEEP),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_beep.o
$(BUILD_DIR)/bsl/dev/src/bsl_beep.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_beep.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_beep.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_beep.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_EEPROM),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_eeprom.o
$(BUILD_DIR)/bsl/dev/src/bsl_eeprom.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_eeprom.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_eeprom.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_eeprom.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_HMC5883L),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.o
$(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_hmc5883l.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_hmc5883l.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_KEY),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_key.o
$(BUILD_DIR)/bsl/dev/src/bsl_key.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_key.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_key.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_key.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_LED),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_led.o
$(BUILD_DIR)/bsl/dev/src/bsl_led.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_led.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_led.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_led.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_MPU6050),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.o
$(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_mpu6050.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_mpu6050.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_NAND),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_nand.o
$(BUILD_DIR)/bsl/dev/src/bsl_nand.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_nand.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_nand.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_nand.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_SPI_FLASH),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.o
$(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_spi_flash.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_spi_flash.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_TPAD),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_tpad.o
$(BUILD_DIR)/bsl/dev/src/bsl_tpad.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_tpad.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_tpad.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_tpad.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_WIFI),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_wifi.o
$(BUILD_DIR)/bsl/dev/src/bsl_wifi.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_wifi.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_wifi.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_wifi.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_DEV),y)
ifeq ($(CONFIG_BSL_DEV_SRC),y)
ifeq ($(CONFIG_BSL_DEV_SRC_BSL_WM8978),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/dev/src/bsl_wm8978.o
$(BUILD_DIR)/bsl/dev/src/bsl_wm8978.o: $(PROJECT_ROOT)/bsl/dev/src/bsl_wm8978.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/dev/src/bsl_wm8978.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/dev/src/bsl_wm8978.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl/dev/src"
