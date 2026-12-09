# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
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
ARCHIVE_OBJS :=
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_AUDIO),y)
ifeq ($(CONFIG_FML_AUDIO_SRC),y)
ifeq ($(CONFIG_FML_AUDIO_SRC_FML_AUDIO),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/audio/src/fml_audio.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_BUS),y)
ifeq ($(CONFIG_FML_BUS_SRC),y)
ifeq ($(CONFIG_FML_BUS_SRC_FML_I2C),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/bus/src/fml_i2c.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_AT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_at.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_CAN),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_can.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_ETH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_eth.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_RS232),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_rs232.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_RS485),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_rs485.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_sd.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_CMD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_cmd.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_COMPLETE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_complete.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_IO),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_io.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_LOGCAT),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_logcat.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_SHELL_PATH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_shell_path.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_COMM),y)
ifeq ($(CONFIG_FML_COMM_SRC),y)
ifeq ($(CONFIG_FML_COMM_SRC_FML_USB),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/comm/src/fml_usb.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_CORE),y)
ifeq ($(CONFIG_FML_CORE_SRC),y)
ifeq ($(CONFIG_FML_CORE_SRC_FML_CORE),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/core/src/fml_core.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_CORE),y)
ifeq ($(CONFIG_FML_CORE_SRC),y)
ifeq ($(CONFIG_FML_CORE_SRC_FML_LOG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/core/src/fml_log.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_CORE),y)
ifeq ($(CONFIG_FML_CORE_SRC),y)
ifeq ($(CONFIG_FML_CORE_SRC_FML_PANIC),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/core/src/fml_panic.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_CORE),y)
ifeq ($(CONFIG_FML_CORE_SRC),y)
ifeq ($(CONFIG_FML_CORE_SRC_FML_SN),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/core/src/fml_sn.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_CORE),y)
ifeq ($(CONFIG_FML_CORE_SRC),y)
ifeq ($(CONFIG_FML_CORE_SRC_FML_VERSION),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/core/src/fml_version.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_BEEP),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_beep.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_KEY),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_key.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_LED),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_led.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_HMI),y)
ifeq ($(CONFIG_FML_HMI_SRC),y)
ifeq ($(CONFIG_FML_HMI_SRC_FML_TPAD),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/hmi/src/fml_tpad.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_ALS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_als.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_IMU),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_imu.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SENSOR),y)
ifeq ($(CONFIG_FML_SENSOR_SRC),y)
ifeq ($(CONFIG_FML_SENSOR_SRC_FML_MAG),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/sensor/src/fml_mag.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_EEPROM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/storage/src/fml_eeprom.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_FLASH),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/storage/src/fml_flash.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_SDRAM),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/storage/src/fml_sdram.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_VFS),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/storage/src/fml_vfs.o
endif
endif
endif
endif
ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_VFS_UTIL),y)
ARCHIVE_OBJS += $(BUILD_DIR)/fml/storage/src/fml_vfs_util.o
endif
endif
endif
endif

.PHONY: all clean subdirs

LIB := $(TARGET_DIR)/lib/libfml.a

all: subdirs
	@$(MAKE) --no-print-directory $(LIB)

subdirs:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/audio all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/bus all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/comm all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/core all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/hmi all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/sensor all
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/fml/storage all

$(LIB): $(ARCHIVE_OBJS)
	@mkdir -p $(dir $@)
	@echo "AR $@"
	@if [ -f "$@" ]; then $(AR) d "$@" $$($(AR) t "$@") >/dev/null 2>&1 || true; fi
	$(AR) rcs $@ $(ARCHIVE_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml" "$(TARGET_DIR)/lib/libfml.a"
