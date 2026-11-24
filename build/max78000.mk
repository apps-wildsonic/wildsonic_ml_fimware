ifeq "$(PROJECT)" ""
PROJECT=max78000
endif

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

BUILD_DIR=$(CURDIR)/out/$(TARGET)
BUILD_BOOT_DIR=$(BUILD_DIR)/$(TARGET).boot
BUILD_ARM_DIR=$(BUILD_DIR)/$(TARGET).0
BUILD_RV_DIR=$(BUILD_DIR)/$(TARGET).1

ifneq "$(TARGET_UC)" "MAX78000"
$(error Only MAX78000 supported)
endif

.PHONY: all clean distclean

$(TARGET): all

all: $(BUILD_DIR)/$(PROJECT).boot.elf $(BUILD_DIR)/$(PROJECT)-combined.bin $(BUILD_DIR)/$(PROJECT)-manufacture.bin $(BUILD_DIR)/wildsonic_v$(FW_VERSION).bin
	@mkdir -p $(CURDIR)/out
	@ln -sfn $(TARGET) $(CURDIR)/out/$(TARGET_LC) 2>/dev/null || true
	@ln -sfn $(TARGET).1 $(BUILD_DIR)/$(TARGET_LC).1 2>/dev/null || true

$(BUILD_DIR)/wildsonic_v$(FW_VERSION).bin: $(BUILD_DIR)/$(PROJECT)-combined.bin
	@python3 prepend_release_header.py --input_file=$< --output_file=$@ --version=$(FW_VERSION) --config_version=$(DEVICE_CONFIG_VERSION)

%.bin: %.elf
	@arm-none-eabi-objcopy -I elf32-littlearm $< -O binary $@

$(BUILD_DIR)/$(PROJECT)-manufacture.elf: $(BUILD_DIR)/.debug/$(PROJECT).boot.debug $(BUILD_DIR)/$(PROJECT)-manufacture.hex
	@arm-none-eabi-objcopy --add-gnu-debuglink=$(word 1,$^) -I ihex $(word 2,$^) -O elf32-littlearm $@

$(BUILD_DIR)/$(PROJECT)-manufacture.hex: $(BUILD_DIR)/$(PROJECT).boot.hex $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex $(BUILD_RV_DIR)/$(PROJECT)-riscv.hex
	@srec_cat $(word 1,$^) -intel $(word 2,$^) -intel $(word 3,$^) -intel -o $@ -intel -obs=16

$(BUILD_DIR)/$(PROJECT)-combined.elf: $(BUILD_DIR)/$(PROJECT)-combined.hex $(BUILD_DIR)/.debug/$(PROJECT).0.debug $(BUILD_DIR)/.debug/$(PROJECT).1.debug
	@arm-none-eabi-objcopy --add-gnu-debuglink=$(word 2,$^) -I ihex $(word 1,$^) -O elf32-littlearm $@

$(BUILD_DIR)/$(PROJECT)-combined.hex: $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex $(BUILD_RV_DIR)/$(PROJECT)-riscv.hex
	@srec_cat $(word 1,$^) -intel $(word 2,$^) -intel -o $@ -intel -obs=16

$(BUILD_DIR)/.debug/$(PROJECT).1.debug: $(BUILD_RV_DIR)/$(PROJECT).1.debug
	@mkdir -p $(BUILD_DIR)/.debug
	@cp $< $@

$(BUILD_RV_DIR)/$(PROJECT)-riscv.hex: $(BUILD_RV_DIR)/$(PROJECT).1.elf
	@riscv-none-embed-objcopy $< -O ihex $@

$(BUILD_RV_DIR)/$(PROJECT).1.debug: $(BUILD_RV_DIR)/$(PROJECT).1.elf
	@riscv-none-embed-objcopy --only-keep-debug $< $@

$(BUILD_RV_DIR)/$(PROJECT).1.elf: $(BUILD_ARM_DIR)/$(PROJECT).0.elf $(BUILD_RV_DIR)/common_riscv.ld $(PROJ_CXX_FILES)
	@$(MAKE) -f max78000.core.mk RISCV_CORE="RV32" PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_INCLUDES="$(PROJ_INCLUDES)" PROJ_CXX_FILES="$(PROJ_CXX_FILES)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"

# wildsonic hand-patch: CORE_1's __FlashStart used to be scraped from
# wherever CORE_0's app actually finished (via __FlashStart_ in its own
# map) - see max78000_arm.ld's __ProgramLength comment for the full
# story on why that silently let one core's growth starve the other's
# budget. Now fixed: CORE_1's region starts right after CORE_0's fixed
# cap, i.e. 0x10022000 + 0x42000 = 0x10064000 (one flash page was later
# moved from CORE_0's start/cap to the bootloader - see
# max78000_arm.ld/max78000_arm_boot.ld - net-zero for this boundary,
# still 0x10064000). Keeping the dependency on CORE_0's build artifacts
# below (unused for their content now, just for build ordering) rather
# than removing it, to avoid changing anything else about build
# sequencing.
$(BUILD_RV_DIR)/common_riscv.ld: $(BUILD_DIR)/.debug/$(PROJECT).0.debug $(BUILD_ARM_DIR)/$(PROJECT)-arm.hex
	@mkdir -p $(BUILD_RV_DIR)
	@echo "__FlashStart = 0x10064000;" > $@
	@echo "__FlashLength = (0x10080000 - __FlashStart);" >> $@
	@echo "__ProgramLength = __FlashLength;" >> $@
	@mkdir -p buildrv
	@cp $@ buildrv/common_riscv.ld

$(BUILD_DIR)/.debug/$(PROJECT).0.debug: $(BUILD_ARM_DIR)/$(PROJECT).0.debug
	@mkdir -p $(BUILD_DIR)/.debug
	@cp $< $@

$(BUILD_ARM_DIR)/$(PROJECT)-arm.hex: $(BUILD_ARM_DIR)/$(PROJECT).0.elf
	@arm-none-eabi-objcopy -I elf32-littlearm $< -O ihex $@

$(BUILD_ARM_DIR)/$(PROJECT).0.debug: $(BUILD_ARM_DIR)/$(PROJECT).0.elf
	@arm-none-eabi-objcopy --only-keep-debug $< $@

$(BUILD_ARM_DIR)/$(PROJECT).0.elf: $(BUILD_DIR)/$(PROJECT).boot.elf $(PROJ_CXX_FILES)
	@$(MAKE) -f max78000.core.mk PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_INCLUDES="$(PROJ_INCLUDES)" PROJ_CXX_FILES="$(PROJ_CXX_FILES)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"

$(BUILD_DIR)/$(PROJECT).boot.elf: $(BUILD_DIR)/.debug/$(PROJECT).boot.debug $(BUILD_DIR)/$(PROJECT).boot.hex
	@arm-none-eabi-objcopy --add-gnu-debuglink=$(word 1,$^) -I ihex $(word 2,$^) -O elf32-littlearm $@

$(BUILD_DIR)/$(PROJECT).boot.hex: $(BUILD_BOOT_DIR)/$(PROJECT).boot.hex
	@srec_cat $< -intel -o $@ -intel -obs=16

$(BUILD_DIR)/.debug/$(PROJECT).boot.debug: $(BUILD_BOOT_DIR)/$(PROJECT).boot.debug
	@mkdir -p $(BUILD_DIR)/.debug
	@cp $< $@

$(BUILD_BOOT_DIR)/$(PROJECT).boot.hex: $(BUILD_BOOT_DIR)/$(PROJECT).boot.elf
	@arm-none-eabi-objcopy -I elf32-littlearm $< -O ihex $@

$(BUILD_BOOT_DIR)/$(PROJECT).boot.debug: $(BUILD_BOOT_DIR)/$(PROJECT).boot.elf
	@arm-none-eabi-objcopy --only-keep-debug $< $@

$(BUILD_BOOT_DIR)/$(PROJECT).boot.elf: $(EXTRA_BUILD_DEPENDENCIES) $(BOOT_PROJ_CXX_FILES)
	@$(MAKE) -f max78000.core.mk BOOT=1 PROJ_FOLDERS="$(BOOT_PROJ_FOLDERS)" PROJ_INCLUDES="$(BOOT_PROJ_INCLUDES)" PROJ_CXX_FILES="$(BOOT_PROJ_CXX_FILES)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"

clean distclean:
	@$(MAKE) -f max78000.core.mk $@ PROJ_FOLDERS="$(PROJ_FOLDERS)" PROJ_OUT_DIR="$(PROJ_OUT_DIR)" PROJ_OBJ_DIR="$(PROJ_OBJ_DIR)"
	@rm -rf buildrv/
	@rm -f $(EXTRA_BUILD_DEPENDENCIES)
