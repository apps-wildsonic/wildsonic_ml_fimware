# Specify the target
ifeq "$(TARGET)" ""
TARGET=SIM
endif

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

PROJ_FOLDERS=../app/ ../lib/queue/ ../lib/task/ ../lib/hal/ ../lib/wavfile/ ../lib/filter/

PROJ_INCLUDES=$(addsuffix include/, $(addprefix -I, $(PROJ_FOLDERS)))
PROJ_CXX_FILES=$(wildcard $(addsuffix *.cpp, $(PROJ_FOLDERS)))

PROJ_OUT_DIR=out
PROJ_OBJ_DIR=obj

include $(TARGET_LC).mk
