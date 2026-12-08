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
-include $(BUILD_DIR)/bsl/bus/src/bsl_can.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_eth.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_gpio.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_i2c.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_ltdc.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_rs232.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_rs485.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_sd.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_sdram.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_serial.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_shell.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_spi.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_uart.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_uart_port.d
-include $(BUILD_DIR)/bsl/bus/src/bsl_usb.d

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_CAN),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_can.o
$(BUILD_DIR)/bsl/bus/src/bsl_can.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_can.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_can.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_can.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_ETH),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_eth.o
$(BUILD_DIR)/bsl/bus/src/bsl_eth.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_eth.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_eth.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_eth.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_GPIO),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_gpio.o
$(BUILD_DIR)/bsl/bus/src/bsl_gpio.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_gpio.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_gpio.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_gpio.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_I2C),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_i2c.o
$(BUILD_DIR)/bsl/bus/src/bsl_i2c.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_i2c.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_i2c.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_i2c.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_LTDC),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_ltdc.o
$(BUILD_DIR)/bsl/bus/src/bsl_ltdc.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_ltdc.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_ltdc.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_ltdc.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_RS232),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_rs232.o
$(BUILD_DIR)/bsl/bus/src/bsl_rs232.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_rs232.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_rs232.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_rs232.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_RS485),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_rs485.o
$(BUILD_DIR)/bsl/bus/src/bsl_rs485.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_rs485.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_rs485.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_rs485.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SD),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_sd.o
$(BUILD_DIR)/bsl/bus/src/bsl_sd.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_sd.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_sd.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_sd.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SDRAM),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_sdram.o
$(BUILD_DIR)/bsl/bus/src/bsl_sdram.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_sdram.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_sdram.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_sdram.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SERIAL),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_serial.o
$(BUILD_DIR)/bsl/bus/src/bsl_serial.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_serial.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_serial.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_serial.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SHELL),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_shell.o
$(BUILD_DIR)/bsl/bus/src/bsl_shell.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_shell.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_shell.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_shell.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_SPI),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_spi.o
$(BUILD_DIR)/bsl/bus/src/bsl_spi.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_spi.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_spi.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_spi.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_UART),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_uart.o
$(BUILD_DIR)/bsl/bus/src/bsl_uart.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_uart.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_uart.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_uart.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_UART_PORT),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_uart_port.o
$(BUILD_DIR)/bsl/bus/src/bsl_uart_port.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_uart_port.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_uart_port.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_uart_port.d
endif
endif
endif
endif

ifeq ($(CONFIG_BSL),y)
ifeq ($(CONFIG_BSL_BUS),y)
ifeq ($(CONFIG_BSL_BUS_SRC),y)
ifeq ($(CONFIG_BSL_BUS_SRC_BSL_USB),y)
LOCAL_OBJS += $(BUILD_DIR)/bsl/bus/src/bsl_usb.o
$(BUILD_DIR)/bsl/bus/src/bsl_usb.o: $(PROJECT_ROOT)/bsl/bus/src/bsl_usb.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/bsl/bus/src/bsl_usb.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/bsl/bus/src/bsl_usb.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/bsl/bus/src"
