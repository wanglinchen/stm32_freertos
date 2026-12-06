# 自动生成，勿手改。刷新：python3 scripts/build/build.py update
PROJECT_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
BUILD_VARIANT ?= userdebug
BUILD_DIR := $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/objects
TARGET_DIR := $(BUILD_DIR)/target
.DEFAULT_GOAL := all
include $(PROJECT_ROOT)/toolchain.make
-include $(PROJECT_ROOT)/out/$(BUILD_VARIANT)/.config

PROJECT_NAME := $(CONFIG_PROJECT_NAME)
FW_VERSION ?=
FW_DATE := $(firstword $(subst _, ,$(FW_VERSION)))
FW_ID := $(patsubst V%,%,$(lastword $(subst _, ,$(FW_VERSION))))
VERSION_DEFS := $(if $(FW_VERSION),-DFML_FW_PROJECT=$(PROJECT_NAME) -DFML_FW_DATE=$(FW_DATE) -DFML_FW_ID=$(FW_ID) -DFML_FW_VERSION=$(FW_VERSION))
export VERSION_DEFS
PRODUCT_NAME := $(PROJECT_NAME)$(if $(FW_VERSION),_$(FW_VERSION),)
ELF := $(TARGET_DIR)/$(PRODUCT_NAME).elf
HEX := $(TARGET_DIR)/$(PRODUCT_NAME).hex
BIN := $(TARGET_DIR)/$(PRODUCT_NAME).bin

.PHONY: all clean modules user userdebug release osl apl fml bsl hal

all:
	@mkdir -p $(BUILD_DIR) $(TARGET_DIR)
	@echo "OPT=$(OPT) DEBUG=$(DEBUG)" > $(BUILD_DIR)/.buildflags
	@$(MAKE) --no-print-directory modules
	@$(MAKE) --no-print-directory $(ELF) $(HEX) $(BIN)
	@echo "SIZE $(ELF)"
	$(SIZE) $(ELF)

modules: osl apl fml bsl hal

$(BUILD_DIR)/project/dts/fire_dtb.o: $(PROJECT_ROOT)/project/dts/fire_dtb.s $(PROJECT_ROOT)/out/dts/fire.dtb $(PROJECT_ROOT)/toolchain.make
	@mkdir -p $(dir $@)
	@echo "AS $<"
	$(AS) $(ASFLAGS) -c $< -o $@

$(ELF): $(BUILD_DIR)/hal/chip/startup/src/startup_stm32f429xx.o $(BUILD_DIR)/project/dts/fire_dtb.o $(TARGET_DIR)/lib/libapl.a $(TARGET_DIR)/lib/libfml.a $(TARGET_DIR)/lib/libbsl.a $(TARGET_DIR)/lib/libosl.a $(TARGET_DIR)/lib/libhal.a $(LDSCRIPT) $(PROJECT_ROOT)/toolchain.make
	@mkdir -p $(dir $@)
	@echo "LD $@"
	$(CC) $(LDFLAGS) -o $@ -Wl,--whole-archive $(BUILD_DIR)/hal/chip/startup/src/startup_stm32f429xx.o -Wl,--no-whole-archive $(BUILD_DIR)/project/dts/fire_dtb.o -Wl,--start-group $(TARGET_DIR)/lib/libapl.a $(TARGET_DIR)/lib/libfml.a $(TARGET_DIR)/lib/libbsl.a $(TARGET_DIR)/lib/libosl.a $(TARGET_DIR)/lib/libhal.a -Wl,--end-group $(LDLIBS)

$(HEX): $(ELF)
	@echo "HEX $@"
	$(OBJCOPY) -O ihex $(ELF) $@

$(BIN): $(ELF)
	@echo "BIN $@"
	$(OBJCOPY) -O binary $(ELF) $@

osl apl fml bsl hal:
	@$(MAKE) --no-print-directory -C $(PROJECT_ROOT)/$@ all

osl: hal
apl: fml osl
fml: bsl osl
bsl: hal osl

userdebug:
	@$(MAKE) --no-print-directory -B BUILD_VARIANT=userdebug OPT=-Og DEBUG=-g3 all
user:
	@$(MAKE) --no-print-directory -B BUILD_VARIANT=user OPT=-Os DEBUG=-g0 all
release: user

clean:
	@$(PYTHON_RM) "$(PROJECT_ROOT)/out/user" "$(PROJECT_ROOT)/out/userdebug"
