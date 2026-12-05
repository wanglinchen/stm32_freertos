# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

INCLUDE_DIRS :=
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/arch/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/chip/register/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/periph/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
-include $(BUILD_DIR)/bsl/src/bsl_beep.d
-include $(BUILD_DIR)/bsl/src/bsl_core.d
-include $(BUILD_DIR)/bsl/src/bsl_eeprom.d
-include $(BUILD_DIR)/bsl/src/bsl_fdt.d
-include $(BUILD_DIR)/bsl/src/bsl_gpio.d
-include $(BUILD_DIR)/bsl/src/bsl_i2c.d
-include $(BUILD_DIR)/bsl/src/bsl_key.d
-include $(BUILD_DIR)/bsl/src/bsl_led.d
-include $(BUILD_DIR)/bsl/src/bsl_log.d
-include $(BUILD_DIR)/bsl/src/bsl_serial.d
-include $(BUILD_DIR)/bsl/src/bsl_shell.d
-include $(BUILD_DIR)/bsl/src/bsl_tpad.d
-include $(BUILD_DIR)/bsl/src/bsl_uart.d
-include $(BUILD_DIR)/bsl/src/bsl_uid.d

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_BEEP),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_beep.o
$(BUILD_DIR)/bsl/src/bsl_beep.o: $(PROJECT_ROOT)/bsl/src/bsl_beep.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_beep.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_beep.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_CORE),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_core.o
$(BUILD_DIR)/bsl/src/bsl_core.o: $(PROJECT_ROOT)/bsl/src/bsl_core.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_core.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_core.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_EEPROM),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_eeprom.o
$(BUILD_DIR)/bsl/src/bsl_eeprom.o: $(PROJECT_ROOT)/bsl/src/bsl_eeprom.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_eeprom.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_eeprom.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_FDT),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_fdt.o
$(BUILD_DIR)/bsl/src/bsl_fdt.o: $(PROJECT_ROOT)/bsl/src/bsl_fdt.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_fdt.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_fdt.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_GPIO),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_gpio.o
$(BUILD_DIR)/bsl/src/bsl_gpio.o: $(PROJECT_ROOT)/bsl/src/bsl_gpio.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_gpio.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_gpio.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_I2C),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_i2c.o
$(BUILD_DIR)/bsl/src/bsl_i2c.o: $(PROJECT_ROOT)/bsl/src/bsl_i2c.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_i2c.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_i2c.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_KEY),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_key.o
$(BUILD_DIR)/bsl/src/bsl_key.o: $(PROJECT_ROOT)/bsl/src/bsl_key.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_key.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_key.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_LED),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_led.o
$(BUILD_DIR)/bsl/src/bsl_led.o: $(PROJECT_ROOT)/bsl/src/bsl_led.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_led.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_led.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_LOG),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_log.o
$(BUILD_DIR)/bsl/src/bsl_log.o: $(PROJECT_ROOT)/bsl/src/bsl_log.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_log.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_log.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_SERIAL),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_serial.o
$(BUILD_DIR)/bsl/src/bsl_serial.o: $(PROJECT_ROOT)/bsl/src/bsl_serial.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_serial.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_serial.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_SHELL),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_shell.o
$(BUILD_DIR)/bsl/src/bsl_shell.o: $(PROJECT_ROOT)/bsl/src/bsl_shell.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_shell.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_shell.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_TPAD),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_tpad.o
$(BUILD_DIR)/bsl/src/bsl_tpad.o: $(PROJECT_ROOT)/bsl/src/bsl_tpad.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_tpad.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_tpad.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_UART),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_uart.o
$(BUILD_DIR)/bsl/src/bsl_uart.o: $(PROJECT_ROOT)/bsl/src/bsl_uart.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_uart.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_uart.d
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_SRC),y)
ifeq ($(CONFIG_BSL_SRC_BSL_UID),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/src/bsl_uid.o
$(BUILD_DIR)/bsl/src/bsl_uid.o: $(PROJECT_ROOT)/bsl/src/bsl_uid.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/src/bsl_uid.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/src/bsl_uid.d
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl/src"
