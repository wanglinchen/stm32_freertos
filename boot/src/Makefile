# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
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
INCLUDE_DIRS += $(PROJECT_ROOT)/boot/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
-include $(BUILD_DIR)/boot/src/boot_cfg.d
-include $(BUILD_DIR)/boot/src/boot_crc32.d
-include $(BUILD_DIR)/boot/src/boot_flash.d
-include $(BUILD_DIR)/boot/src/boot_i2c.d
-include $(BUILD_DIR)/boot/src/boot_main.d
-include $(BUILD_DIR)/boot/src/boot_ota.d
-include $(BUILD_DIR)/boot/src/boot_uart.d

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_CFG),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_cfg.o
$(BUILD_DIR)/boot/src/boot_cfg.o: $(PROJECT_ROOT)/boot/src/boot_cfg.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_cfg.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_cfg.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_CRC32),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_crc32.o
$(BUILD_DIR)/boot/src/boot_crc32.o: $(PROJECT_ROOT)/boot/src/boot_crc32.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_crc32.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_crc32.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_FLASH),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_flash.o
$(BUILD_DIR)/boot/src/boot_flash.o: $(PROJECT_ROOT)/boot/src/boot_flash.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_flash.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_flash.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_I2C),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_i2c.o
$(BUILD_DIR)/boot/src/boot_i2c.o: $(PROJECT_ROOT)/boot/src/boot_i2c.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_i2c.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_i2c.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_MAIN),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_main.o
$(BUILD_DIR)/boot/src/boot_main.o: $(PROJECT_ROOT)/boot/src/boot_main.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_main.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_main.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_OTA),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_ota.o
$(BUILD_DIR)/boot/src/boot_ota.o: $(PROJECT_ROOT)/boot/src/boot_ota.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_ota.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_ota.d
endif
endif
endif

ifeq ($(CONFIG_BOOT),y)
ifeq ($(CONFIG_BOOT_SRC),y)
ifeq ($(CONFIG_BOOT_SRC_BOOT_UART),y)
LOCAL_OBJS += $(BUILD_DIR)/boot/src/boot_uart.o
$(BUILD_DIR)/boot/src/boot_uart.o: $(PROJECT_ROOT)/boot/src/boot_uart.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/boot/src/boot_uart.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/boot/src/boot_uart.d
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/boot/src"
