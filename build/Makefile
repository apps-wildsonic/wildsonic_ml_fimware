# Specify the target
ifeq "$(TARGET)" ""
TARGET=SIM
endif

GIT:=$(firstword $(shell which git 2>/dev/null || where git 2>NUL 2>/dev/null || echo git))

# This is the device configuration version.
DEVICE_CONFIG_VERSION=4
FW_VERSION=1.1.1
GIT_BRANCH:=$(shell $(GIT) rev-parse --abbrev-ref HEAD)
GIT_SHA:=$(shell  $(GIT) rev-parse --short HEAD)

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

COMMON_LIB_FOLDERS=../lib/config/ ../lib/crc/ ../lib/hal/ ../lib/wavfile/
BOOT_FOLDERS=../loader/ $(COMMON_LIB_FOLDERS)
APP_FOLDERS=../app/ $(COMMON_LIB_FOLDERS) ../lib/binpack/ ../lib/bson_encode/ ../lib/filter/ ../lib/queue/ ../lib/task/ ../lib/trace/

TINY_REGEX_FOLDER=../externals/tiny-regex-c/
TINY_REGEX_INCLUDE=$(addprefix -I, $(TINY_REGEX_FOLDER))
TINY_REGEX_FILES=$(wildcard $(addsuffix *.c, $(TINY_REGEX_FOLDER)))

PRINTF_FOLDER=../externals/printf/src/printf/
PRINTF_INCLUDE=$(addprefix -I, $(../externals/printf/src/))
PRINTF_FILES=$(wildcard $(addsuffix *.c, $(PRINTF_FOLDER)))

BOOT_PROJ_INCLUDES=$(addsuffix include/, $(addprefix -I, $(BOOT_FOLDERS))) $(TINY_REGEX_INCLUDE) $(PRINTF_INCLUDE)
BOOT_PROJ_CXX_FILES=$(wildcard $(addsuffix *.cpp, $(BOOT_FOLDERS))) $(TINY_REGEX_FILES) $(PRINTF_FILES)
BOOT_PROJ_FOLDERS=$(BOOT_FOLDERS) $(TINY_REGEX_FOLDER) $(PRINTF_FOLDER)

# NOTE: lib/detect/ (AI detection pipeline) is intentionally NOT added here.
# Its vendored files (cnn.c, mel_frontend.c, pcm_store.c, w_hal_cnn.cpp)
# depend on real MAX78000 CNN/MXC hardware headers with no host-simulable
# equivalent, and this PROJ_CXX_FILES list is shared by both the SIM
# (host g++) and MAX78000 targets via their own target .mk files. It is
# added only in max78000.core.mk, which sim.mk does not include - see
# doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md section 8.
PROJ_INCLUDES=$(addsuffix include/, $(addprefix -I, $(APP_FOLDERS))) $(TINY_REGEX_INCLUDE) $(PRINTF_INCLUDE)
PROJ_CXX_FILES=$(wildcard $(addsuffix *.cpp, $(APP_FOLDERS))) $(TINY_REGEX_FILES) $(PRINTF_FILES)
PROJ_FOLDERS=$(APP_FOLDERS) $(TINY_REGEX_FOLDER) $(PRINTF_FOLDER)

PROJ_OUT_DIR=out
PROJ_OBJ_DIR=obj

.PHONY: force

GIT_PATCH_FILE:=$(PROJ_OUT_DIR)/$(TARGET)/diff.patch

VERSION_CPP=../app/version.cpp
PROJ_CXX_FILES+=$(VERSION_CPP)

LOADER_VERSION_CPP=../loader/version.cpp
BOOT_PROJ_CXX_FILES+=$(LOADER_VERSION_CPP)

DEVICE_CONFIG_VERSION_HPP=../lib/config/include/device_config_version.hpp

EXTRA_BUILD_DEPENDENCIES=$(GIT_PATCH_FILE) $(DEVICE_CONFIG_VERSION_HPP) $(VERSION_CPP) $(LOADER_VERSION_CPP)

include $(TARGET_LC).mk

$(GIT_PATCH_FILE): force
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	@$(GIT) diff HEAD > $(GIT_PATCH_FILE)

$(DEVICE_CONFIG_VERSION_HPP): force
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	@echo "#ifndef DEVICE_CONFIG_VERSION_HPP" > $@
	@echo "#define DEVICE_CONFIG_VERSION_HPP" >> $@
	@echo >> $@
	@echo "constexpr uint32_t DEVICE_CONFIG_VERSION_NUMBER = $(DEVICE_CONFIG_VERSION);" >> $@
	@echo >> $@
	@echo "#endif // DEVICE_CONFIG_VERSION_HPP" >> $@

$(LOADER_VERSION_CPP): $(VERSION_CPP)
	@# Copy version.cpp to loader directory
	@cp $< $@

$(VERSION_CPP): $(GIT_PATCH_FILE)
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	@echo "#include \"version.hpp\"" > $@
	@echo >> $@

	@echo "const char* const fw_version = \"$(FW_VERSION)\";" >> $@
	@echo "const char* const git_branch = \"$(GIT_BRANCH)\";" >> $@
	@echo "const char* const git_sha = \"$(GIT_SHA)\";" >> $@
	@echo "const char* const build_datetime = \"$(shell date)\";" >> $@

	@# Copy version.cpp to out directory
	$(shell [ -d $(PROJ_OUT_DIR)/$(TARGET) ] || mkdir -p $(PROJ_OUT_DIR)/$(TARGET))
	@cp $@ $(PROJ_OUT_DIR)/$(TARGET)/version.cpp

force:
	@true
