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
-include $(BUILD_DIR)/fml/storage/src/fml_cfg.d
-include $(BUILD_DIR)/fml/storage/src/fml_cfg_node.d
-include $(BUILD_DIR)/fml/storage/src/fml_eeprom.d
-include $(BUILD_DIR)/fml/storage/src/fml_flash.d
-include $(BUILD_DIR)/fml/storage/src/fml_sdram.d
-include $(BUILD_DIR)/fml/storage/src/fml_vfs.d
-include $(BUILD_DIR)/fml/storage/src/fml_vfs_util.d

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_CFG),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_cfg.o
$(BUILD_DIR)/fml/storage/src/fml_cfg.o: $(PROJECT_ROOT)/fml/storage/src/fml_cfg.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_cfg.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_cfg.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_CFG_NODE),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_cfg_node.o
$(BUILD_DIR)/fml/storage/src/fml_cfg_node.o: $(PROJECT_ROOT)/fml/storage/src/fml_cfg_node.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_cfg_node.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_cfg_node.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_EEPROM),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_eeprom.o
$(BUILD_DIR)/fml/storage/src/fml_eeprom.o: $(PROJECT_ROOT)/fml/storage/src/fml_eeprom.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_eeprom.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_eeprom.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_FLASH),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_flash.o
$(BUILD_DIR)/fml/storage/src/fml_flash.o: $(PROJECT_ROOT)/fml/storage/src/fml_flash.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_flash.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_flash.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_SDRAM),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_sdram.o
$(BUILD_DIR)/fml/storage/src/fml_sdram.o: $(PROJECT_ROOT)/fml/storage/src/fml_sdram.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_sdram.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_sdram.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_VFS),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_vfs.o
$(BUILD_DIR)/fml/storage/src/fml_vfs.o: $(PROJECT_ROOT)/fml/storage/src/fml_vfs.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_vfs.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_vfs.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_STORAGE),y)
ifeq ($(CONFIG_FML_STORAGE_SRC),y)
ifeq ($(CONFIG_FML_STORAGE_SRC_FML_VFS_UTIL),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/storage/src/fml_vfs_util.o
$(BUILD_DIR)/fml/storage/src/fml_vfs_util.o: $(PROJECT_ROOT)/fml/storage/src/fml_vfs_util.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/storage/src/fml_vfs_util.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/storage/src/fml_vfs_util.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml/storage/src"
