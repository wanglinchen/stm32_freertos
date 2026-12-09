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
-include $(BUILD_DIR)/fml/comm/src/fml_at.d
-include $(BUILD_DIR)/fml/comm/src/fml_can.d
-include $(BUILD_DIR)/fml/comm/src/fml_eth.d
-include $(BUILD_DIR)/fml/comm/src/fml_rs232.d
-include $(BUILD_DIR)/fml/comm/src/fml_rs485.d
-include $(BUILD_DIR)/fml/comm/src/fml_sd.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell_cmd.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell_complete.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell_io.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell_logcat.d
-include $(BUILD_DIR)/fml/comm/src/fml_shell_path.d
-include $(BUILD_DIR)/fml/comm/src/fml_usb.d

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_AT),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_at.o
$(BUILD_DIR)/fml/comm/src/fml_at.o: $(PROJECT_ROOT)/fml/comm/src/fml_at.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_at.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_at.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_CAN),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_can.o
$(BUILD_DIR)/fml/comm/src/fml_can.o: $(PROJECT_ROOT)/fml/comm/src/fml_can.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_can.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_can.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_ETH),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_eth.o
$(BUILD_DIR)/fml/comm/src/fml_eth.o: $(PROJECT_ROOT)/fml/comm/src/fml_eth.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_eth.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_eth.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_RS232),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_rs232.o
$(BUILD_DIR)/fml/comm/src/fml_rs232.o: $(PROJECT_ROOT)/fml/comm/src/fml_rs232.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_rs232.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_rs232.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_RS485),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_rs485.o
$(BUILD_DIR)/fml/comm/src/fml_rs485.o: $(PROJECT_ROOT)/fml/comm/src/fml_rs485.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_rs485.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_rs485.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SD),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_sd.o
$(BUILD_DIR)/fml/comm/src/fml_sd.o: $(PROJECT_ROOT)/fml/comm/src/fml_sd.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_sd.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_sd.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell.o
$(BUILD_DIR)/fml/comm/src/fml_shell.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_CMD),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_cmd.o
$(BUILD_DIR)/fml/comm/src/fml_shell_cmd.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell_cmd.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell_cmd.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell_cmd.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_COMPLETE),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_complete.o
$(BUILD_DIR)/fml/comm/src/fml_shell_complete.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell_complete.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell_complete.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell_complete.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_IO),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_io.o
$(BUILD_DIR)/fml/comm/src/fml_shell_io.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell_io.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell_io.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell_io.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_LOGCAT),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_logcat.o
$(BUILD_DIR)/fml/comm/src/fml_shell_logcat.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell_logcat.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell_logcat.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell_logcat.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_PATH),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_path.o
$(BUILD_DIR)/fml/comm/src/fml_shell_path.o: $(PROJECT_ROOT)/fml/comm/src/fml_shell_path.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_shell_path.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_shell_path.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_USB),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/comm/src/fml_usb.o
$(BUILD_DIR)/fml/comm/src/fml_usb.o: $(PROJECT_ROOT)/fml/comm/src/fml_usb.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/comm/src/fml_usb.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/comm/src/fml_usb.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml/comm/src"
