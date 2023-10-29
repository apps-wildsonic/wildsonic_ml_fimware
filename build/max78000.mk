ifeq "$(PROJECT)" ""
PROJECT=max78000
endif

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

BUILD_DIR=$(CURDIR)/out/$(TARGET)
BUILD_ARM_DIR=$(BUILD_DIR)/$(TARGET).0
BUILD_RV_DIR=$(BUILD_DIR)/$(TARGET).1

ifneq "$(TARGET_UC)" "MAX78000"
$(error Only MAX78000 supported)
endif

.PHONY: all arm clean distclean riscv
all: $(BUILD_DIR)/$(PROJECT)-combined.elf

$(BUILD_DIR)/$(PROJECT)-combined.elf: $(BUILD_ARM_DIR)/$(PROJECT).0.elf $(BUILD_RV_DIR)/$(PROJECT).1.elf arm riscv $(EXTRA_BUILD_DEPENDENCIES)
	@arm-none-eabi-objcopy -I elf32-littlearm $(BUILD_ARM_DIR)/$(PROJECT).0.elf -O ihex $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex
	@arm-none-eabi-objcopy --only-keep-debug $(BUILD_ARM_DIR)/$(PROJECT).0.elf $(BUILD_ARM_DIR)/$(PROJECT).0.debug
#	@cat $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex | sed '/^:00000001FF/d' > $(BUILD_ARM_DIR)/$(PROJECT)-arm-cleaned.hex
	@riscv-none-embed-objcopy $(BUILD_RV_DIR)/$(PROJECT).1.elf -O ihex $(BUILD_RV_DIR)/$(PROJECT)-riscv.hex
	@riscv-none-embed-objcopy --only-keep-debug $(BUILD_RV_DIR)/$(PROJECT).1.elf $(BUILD_RV_DIR)/$(PROJECT).1.debug
#	@cat $(BUILD_ARM_DIR)/$(PROJECT)-arm-cleaned.hex $(BUILD_RV_DIR)/$(PROJECT)-riscv.hex > $(BUILD_DIR)/$(PROJECT)-combined.hex

	@mkdir -p $(BUILD_DIR)/.debug
	@cp $(BUILD_ARM_DIR)/$(PROJECT).0.debug $(BUILD_DIR)/.debug/$(PROJECT).0.debug
	@cp $(BUILD_RV_DIR)/$(PROJECT).1.debug $(BUILD_DIR)/.debug/$(PROJECT).1.debug

	@srec_cat $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex -intel $(BUILD_RV_DIR)/$(PROJECT)-riscv.hex -intel -o $(BUILD_DIR)/$(PROJECT)-combined.hex -intel -obs=16
	@arm-none-eabi-objcopy --add-gnu-debuglink=$(BUILD_DIR)/.debug/$(PROJECT).0.debug -I ihex $(BUILD_DIR)/$(PROJECT)-combined.hex -O elf32-littlearm $@

arm:
	@$(MAKE) -f max78000.core.mk PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_INCLUDES="$(PROJ_INCLUDES)" PROJ_CXX_FILES="$(PROJ_CXX_FILES)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"

$(BUILD_ARM_DIR)/$(PROJECT).0.elf: arm

$(BUILD_RV_DIR)/common_riscv.ld: $(BUILD_ARM_DIR)/$(PROJECT).0.elf arm
	@mkdir -p $(BUILD_RV_DIR)
	@grep "__FlashStart_" $(BUILD_ARM_DIR)/$(PROJECT).0.map | sed 's/__FlashStart_ = .*$$//' | sed 's/^ */__FlashStart = /' | sed 's/ *$$/;/' > $@
	@echo "__FlashLength = (0x10080000 - __FlashStart);" >> $@
	@mkdir -p buildrv
	@cp $@ buildrv/common_riscv.ld

riscv: $(BUILD_RV_DIR)/common_riscv.ld arm $(BUILD_ARM_DIR)/$(PROJECT).0.elf
	@$(MAKE) -f max78000.core.mk RISCV_CORE="RV32" PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_INCLUDES="$(PROJ_INCLUDES)" PROJ_CXX_FILES="$(PROJ_CXX_FILES)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"

$(BUILD_RV_DIR)/$(PROJECT).1.elf: riscv arm $(BUILD_ARM_DIR)/$(PROJECT).0.elf $(BUILD_RV_DIR)/common_riscv.ld

clean distclean:
	@$(MAKE) -f max78000.core.mk $@ PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"
	@rm -rf buildrv/

$(TARGET): all
	@arm-none-eabi-objcopy -I elf32-littlearm $(BUILD_DIR)/$(PROJECT)-combined.elf -O binary $(BUILD_DIR)/$(PROJECT)-combined.bin