ifeq "$(PROJECT)" ""
PROJECT=max78000
endif

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

INVALID_CORE_NUM=-1
CORE_0=0
CORE_1=1
NUM_CORES=2

ifeq "$(RISCV_CORE)" ""
CORE=$(CORE_0)
else
CORE=$(CORE_1)
endif

ifneq "$(BOOT)" ""
AUDIO_CORE=$(INVALID_CORE_NUM)
COMM_CORE=$(INVALID_CORE_NUM)
CONSOLE_CORE=$(INVALID_CORE_NUM)
DETECT_CORE=$(INVALID_CORE_NUM)
OFF_CHIP_MEMORY_CORE=$(INVALID_CORE_NUM)
PM_CORE=$(INVALID_CORE_NUM)
RTC_CORE=$(INVALID_CORE_NUM)
BLE_CORE=$(INVALID_CORE_NUM)
STORAGE_CORE=$(CORE_0)
else
AUDIO_CORE=$(CORE_0)
ifeq "$(COMM_CORE)" ""
COMM_CORE=$(CORE_0)
endif
ifeq "$(BLE_CORE)" ""
BLE_CORE=$(CORE_0)
endif
CONSOLE_CORE=$(CORE_0)
DETECT_CORE=$(INVALID_CORE_NUM)
OFF_CHIP_MEMORY_CORE=$(CORE_0)
PM_CORE=$(CORE_0)
RTC_CORE=$(CORE_1)
STORAGE_CORE=$(CORE_0)
endif

PROJ_CFLAGS+=-D__CORE__=$(CORE) -DINVALID_CORE_NUM=$(INVALID_CORE_NUM) -DCORE_0=$(CORE_0) -DCORE_1=$(CORE_1) -DNUM_CORES=$(NUM_CORES)
PROJ_CFLAGS+=-DAUDIO_CORE=$(AUDIO_CORE) -DCOMM_CORE=$(COMM_CORE) -DCONSOLE_CORE=$(CONSOLE_CORE)
PROJ_CFLAGS+=-DDETECT_CORE=$(DETECT_CORE) -DOFF_CHIP_MEMORY_CORE=$(OFF_CHIP_MEMORY_CORE)
PROJ_CFLAGS+=-DPM_CORE=$(PM_CORE) -DRTC_CORE=$(RTC_CORE)
PROJ_CFLAGS+=-DSTORAGE_CORE=$(STORAGE_CORE)
PROJ_CFLAGS+=-DBLE_CORE=$(BLE_CORE)

ifeq "$(BLE_FW)" "BLE_CORE_CUSTOM"
PROJ_CFLAGS+=-DBLE_CORE_CUSTOM
endif

ifeq "$(RTC_WAKE)" ""
RTC_WAKE=$(INVALID_CORE_NUM)
endif

PROJ_CFLAGS+=-DRTC_WAKE=$(RTC_WAKE)

# Create Target name variables
TARGET_UC:=$(shell echo $(TARGET) | tr a-z A-Z)
TARGET_LC:=$(shell echo $(TARGET) | tr A-Z a-z)

ifneq "$(TARGET_UC)" "MAX78000"
$(error Only MAX78000 supported)
endif

# Select 'GCC' or 'IAR' compiler
COMPILER=GCC

ifeq "$(BOARD)" ""
# options: WS_Rev1, FTHR_RevA
BOARD=WS_Rev1
endif

ifeq "$(BOARD)" "WS_Rev1"
ifeq "$(BOARD_REVISION)" ""
BOARD_REVISION=5
endif
else
ifeq "$(BOARD)" "FTHR_RevA"
ifeq "$(BOARD_REVISION)" ""
BOARD_REVISION=1
endif
endif
endif

ifeq "$(BOARD)" "WS_Rev1"
ifeq "$(I2S_PERIPHERAL)" ""
I2S_PERIPHERAL=tlv320aic3204
endif
ifeq "$(OCM_PERIPHERAL)" ""
OCM_PERIPHERAL=is66wvs
endif
# options: none, mcp7940n
ifeq "$(RTC_PERIPHERAL)" ""
RTC_PERIPHERAL=mcp7940n
endif
ifeq "$(DHT_PERIPHERAL)" ""
DHT_PERIPHERAL=none
endif
endif

ifeq "$(BOARD)" "FTHR_RevA"
ifeq "$(I2S_PERIPHERAL)" ""
# options: sph0645, max9867
I2S_PERIPHERAL=max9867
endif
ifeq "$(OCM_PERIPHERAL)" ""
OCM_PERIPHERAL=n01s830
endif
# No External RTC on FTHR_RevA
ifeq "$(RTC_PERIPHERAL)" ""
RTC_PERIPHERAL=none
endif
endif

LIBS_DIR=$(CURDIR)/../externals/maxim/ai8x-synthesis/sdk/Libraries
CMSIS_ROOT=$(LIBS_DIR)/CMSIS

#Use this for other library make files so they are all based off the same as root as the project
export CMSIS_ROOT

WHAL_PATH=../lib/hal/src/max78000/
WHAL_PERIPHERAL_PATH=../lib/hal/src/peripheral/
WHAL_I2S_PERIPHERAL_FILE=$(WHAL_PERIPHERAL_PATH)w_hal_i2s_$(I2S_PERIPHERAL).cpp
WHAL_OCM_PERIPHERAL_COMMON=$(WHAL_PERIPHERAL_PATH)w_hal_ocm_common.cpp
WHAL_OCM_PERIPHERAL_FILE=$(WHAL_PERIPHERAL_PATH)w_hal_ocm_$(OCM_PERIPHERAL).cpp
WHAL_RTC_PERIPHERAL_FILE=$(WHAL_PERIPHERAL_PATH)w_hal_rtc_$(RTC_PERIPHERAL).cpp
WHAL_DHT_PERIPHERAL_FILE=$(WHAL_PERIPHERAL_PATH)w_hal_dht_$(DHT_PERIPHERAL).cpp

# Source files for this test (add path to VPATH below)
SRCS=$(PROJ_CXX_FILES)
SRCS+=$(wildcard $(WHAL_PATH)*.cpp)
SRCS+=$(WHAL_I2S_PERIPHERAL_FILE)
SRCS+=$(WHAL_OCM_PERIPHERAL_COMMON) $(WHAL_OCM_PERIPHERAL_FILE)
SRCS+=$(WHAL_RTC_PERIPHERAL_FILE)
SRCS+=$(WHAL_DHT_PERIPHERAL_FILE)

# Where to find source files for this test
VPATH=$(PROJ_FOLDERS)
VPATH+=$(WHAL_PATH)
VPATH+=$(WHAL_PERIPHERAL_PATH)
# Where to find header files for this test
IPATH=$(PROJ_INCLUDES:-I%=%)

# Enable debug
PROJ_CFLAGS+=-g

PROJ_CFLAGS+=-fno-builtin-printf

# Enable assertion checking for development
PROJ_CFLAGS+=-DMXC_ASSERT_ENABLE
ifeq "$(RISCV_CORE)" ""
PROJ_CFLAGS+=-DARM_MATH_CM4
else
# RISC-V settings
PROJ_CFLAGS+=-DRV32
endif

# Define which Board is being used
PROJ_CFLAGS+=-D$(BOARD) -DBOARD_REVISION=$(BOARD_REVISION)

# Enable all warnings
PROJ_CFLAGS+=-Wall -Wcast-align -Werror

# Specify STACK SIZE
STACK_SIZE=4096
# HEAP not used
HEAP_SIZE=16

ifneq "$(BOOT)" ""
BUILD_DIR=$(CURDIR)/out/$(TARGET)/$(TARGET).boot
PROJECT=$(TARGET).boot
else
BUILD_DIR=$(CURDIR)/out/$(TARGET)/$(TARGET).$(CORE)
PROJECT=$(TARGET).$(CORE)
endif

$(TARGET).boot: all
$(TARGET).$(CORE): all

# Override the default optimization level using this variable
MXC_OPTIMIZE_CFLAGS=-Os

# Point this variable to a linker file to override the default file
ifeq "$(RISCV_CORE)" ""
ifeq "$(BOOT)" ""
LINKERFILE=$(CURDIR)/$(TARGET_LC)_arm.ld
else
LINKERFILE=$(CURDIR)/$(TARGET_LC)_arm_boot.ld
endif
else
LINKERFILE=$(CURDIR)/$(TARGET_LC)_riscv.ld
endif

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
FAT32_DRIVER_DIR=$(SDHC_DRIVER_DIR)/ff15
include $(SDHC_DRIVER_DIR)/sdhc.mk
include $(FAT32_DRIVER_DIR)/fat32.mk

################################################################################
# Include the rules for building for this target. All other makefiles should be
# included before this one.
include $(CMSIS_ROOT)/Device/Maxim/$(TARGET_UC)/Source/$(COMPILER)/$(TARGET_LC).mk

libclean:
	$(MAKE)  -f $(PERIPH_DRIVER_DIR)/periphdriver.mk clean.periph

clean:
	rm -rf $(PROJ_OUT_DIR)

# Remove spurious generated build folder
$(TARGET): all
	rmdir ../build..