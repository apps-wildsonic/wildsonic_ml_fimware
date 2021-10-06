
# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

ifneq "$(TARGET_UC)" "MAX78000"
$(error CMSIS_ROOT must be specified)
endif

# Select 'GCC' or 'IAR' compiler
COMPILER=GCC

ifeq "$(BOARD)" ""
BOARD=FTHR_RevA
endif

LIBS_DIR=$(CURDIR)/../externals/maxim/ai8x-synthesis/sdk/Libraries
CMSIS_ROOT=$(LIBS_DIR)/CMSIS

#Use this for other library make files so they are all based off the same as root as the project
export CMSIS_ROOT

WHAL_PATH=../lib/hal/src/max78000/

# Source files for this test (add path to VPATH below)
SRCS=$(PROJ_CXX_FILES)
SRCS+=$(wildcard $(WHAL_PATH)*.cpp)
# Where to find source files for this test
VPATH=$(PROJ_FOLDERS)
VPATH+=$(WHAL_PATH)
# Where to find header files for this test
IPATH=$(PROJ_INCLUDES:-I%=%)

# Enable debug
PROJ_CFLAGS+=-g

# Enable assertion checking for development
PROJ_CFLAGS+=-DMXC_ASSERT_ENABLE
PROJ_CFLAGS+=-DARM_MATH_CM4

# Define which Board is being used
PROJ_CFLAGS+=-D$(BOARD)

# Enable all warnings
PROJ_CFLAGS+=-Wall -Wcast-align


BUILD_DIR=${CURDIR}/out/${TARGET}
PROJECT=${TARGET}


$(TARGET): all

# Override the default optimization level using this variable
MXC_OPTIMIZE_CFLAGS=-O2

################################################################################
# Include external library makefiles here

# Include the BSP
BOARD_DIR=$(LIBS_DIR)/Boards/$(TARGET_UC)/$(BOARD)
include $(BOARD_DIR)/board.mk

# Include the peripheral driver
PERIPH_DRIVER_DIR=$(LIBS_DIR)/PeriphDrivers
include $(PERIPH_DRIVER_DIR)/periphdriver.mk
export PERIPH_DRIVER_DIR

SDHC_DIR=$(BUILD_DIR)
SDHC_DRIVER_DIR=$(LIBS_DIR)/SDHC
FAT32_DRIVER_DIR=$(SDHC_DRIVER_DIR)/ff13
include $(SDHC_DRIVER_DIR)/sdhc.mk
include $(FAT32_DRIVER_DIR)/fat32.mk

################################################################################
# Include the rules for building for this target. All other makefiles should be
# included before this one.
include $(CMSIS_ROOT)/Device/Maxim/$(TARGET_UC)/Source/$(COMPILER)/$(TARGET_LC).mk

libclean:
	$(MAKE)  -f ${PERIPH_DRIVER_DIR}/periphdriver.mk clean.periph

clean:
	rm -rf $(PROJ_OUT_DIR)

# Remove spurious generated build folder
$(TARGET): all
	rmdir ../build..