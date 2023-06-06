# Specify the target
ifeq "$(TARGET)" ""
TARGET=SIM
endif

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

APP_FOLDERS=../app/ ../lib/binpack/ ../lib/bson_encode/ ../lib/config/ ../lib/filter/ ../lib/hal/ ../lib/queue/ ../lib/task/ ../lib/trace/ ../lib/wavfile/

TINY_REGEX_FOLDER=../externals/tiny-regex-c/
TINY_REGEX_INCLUDE=$(addprefix -I, $(TINY_REGEX_FOLDER))
TINY_REGEX_FILES=$(wildcard $(addsuffix *.c, $(TINY_REGEX_FOLDER)))

PRINTF_FOLDER=../externals/printf/src/printf/
PRINTF_INCLUDE=$(addprefix -I, $(../externals/printf/src/))
PRINTF_FILES=$(wildcard $(addsuffix *.c, $(PRINTF_FOLDER)))

PROJ_INCLUDES=$(addsuffix include/, $(addprefix -I, $(APP_FOLDERS))) $(TINY_REGEX_INCLUDE) $(PRINTF_INCLUDE)
PROJ_CXX_FILES=$(wildcard $(addsuffix *.cpp, $(APP_FOLDERS))) $(TINY_REGEX_FILES) $(PRINTF_FILES)
PROJ_FOLDERS=$(APP_FOLDERS) $(TINY_REGEX_FOLDER) $(PRINTF_FOLDER)

PROJ_OUT_DIR=out
PROJ_OBJ_DIR=obj

include $(TARGET_LC).mk
