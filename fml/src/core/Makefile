# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../../..)
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

INCLUDE_DIRS :=
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc/vendor/freertos
INCLUDE_DIRS += $(PROJECT_ROOT)/osl/inc/vendor/freertos/portable/GCC/ARM_CM4F
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/arch/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/chip/register/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/hal/periph/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/fml/inc
INCLUDE_DIRS += $(PROJECT_ROOT)/bsl/inc
INCLUDES := $(addprefix -I,$(INCLUDE_DIRS))

FLAG_DEPS := $(wildcard $(PROJECT_ROOT)/toolchain.make) $(wildcard $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config)

LOCAL_OBJS :=
-include $(BUILD_DIR)/fml/src/core/fml_at.d
-include $(BUILD_DIR)/fml/src/core/fml_class.d
-include $(BUILD_DIR)/fml/src/core/fml_core.d
-include $(BUILD_DIR)/fml/src/core/fml_log.d
-include $(BUILD_DIR)/fml/src/core/fml_panic.d
-include $(BUILD_DIR)/fml/src/core/fml_shell.d
-include $(BUILD_DIR)/fml/src/core/fml_version.d
-include $(BUILD_DIR)/fml/src/core/fml_vfs.d

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_AT),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_at.o
$(BUILD_DIR)/fml/src/core/fml_at.o: $(PROJECT_ROOT)/fml/src/core/fml_at.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_at.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_at.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_CLASS),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_class.o
$(BUILD_DIR)/fml/src/core/fml_class.o: $(PROJECT_ROOT)/fml/src/core/fml_class.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_class.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_class.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_CORE),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_core.o
$(BUILD_DIR)/fml/src/core/fml_core.o: $(PROJECT_ROOT)/fml/src/core/fml_core.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_core.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_core.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_LOG),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_log.o
$(BUILD_DIR)/fml/src/core/fml_log.o: $(PROJECT_ROOT)/fml/src/core/fml_log.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_log.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_log.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_PANIC),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_panic.o
$(BUILD_DIR)/fml/src/core/fml_panic.o: $(PROJECT_ROOT)/fml/src/core/fml_panic.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_panic.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_panic.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_SHELL),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_shell.o
$(BUILD_DIR)/fml/src/core/fml_shell.o: $(PROJECT_ROOT)/fml/src/core/fml_shell.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_shell.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_shell.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_VERSION),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_version.o
$(BUILD_DIR)/fml/src/core/fml_version.o: $(PROJECT_ROOT)/fml/src/core/fml_version.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_version.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_version.d
endif
endif
endif
endif

ifeq ($(CONFIG_FML),y)
ifeq ($(CONFIG_FML_SRC),y)
ifeq ($(CONFIG_FML_SRC_CORE),y)
ifeq ($(CONFIG_FML_SRC_CORE_FML_VFS),y)
LOCAL_OBJS += $(BUILD_DIR)/fml/src/core/fml_vfs.o
$(BUILD_DIR)/fml/src/core/fml_vfs.o: $(PROJECT_ROOT)/fml/src/core/fml_vfs.c $(FLAG_DEPS)
	@mkdir -p $(dir $@)
	@echo "CC $<"
	$(CC) $(CFLAGS) -MMD -MP -MF $(BUILD_DIR)/fml/src/core/fml_vfs.d -c $< -o $@
	@"$(PYTHON)" -c 'import os,sys,time; t=time.time(); [os.utime(p,(t,t)) for p in sys.argv[1:]]' $@ $(BUILD_DIR)/fml/src/core/fml_vfs.d
endif
endif
endif
endif

.PHONY: all clean

all: $(LOCAL_OBJS)

clean:
	@$(PYTHON_RM) "$(BUILD_DIR)/fml/src/core"
