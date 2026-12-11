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

# Project-wide float ABI: hard, not the vendor SDK's softfp default.
#
# Why: lib/detect's mel_frontend.c calls into CMSIS-DSP's prebuilt
# arm_rfft_fast_f32 (1024-pt real FFT) via libarm_cortexM4lf_math.a -
# this exact pinned SDK only ships that function as a hard-float-ABI
# prebuilt archive (confirmed: readelf shows Tag_ABI_VFP_args on it, and
# no DSP source is bundled to rebuild it as softfp instead). A link unit
# cannot mix hard and softfp/soft objects (confirmed empirically: "uses
# VFP register arguments, ... does not" from the linker) - mel_frontend.c
# needs the FPU-accelerated FFT (the softfp-compatible alternative library
# has no hardware FPU usage internally at all, i.e. pure software float
# for a 1024-point FFT - see doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md
# for why that risks the measured real-time budget), so the WHOLE project
# must agree on hard, not just lib/detect.
#
# Scope: ARM only (RISCV_CORE is a separate toolchain/ABI world entirely,
# unaffected). Applies to BOTH the bootloader and the app build, for one
# consistent convention project-wide, even though strictly only the app
# build (where lib/detect lives) needs it - the bootloader and app are
# separately-linked .elf images that never call each other directly, so
# this isn't required for correctness, only for consistency.
#
# Mechanism: two prior approaches were tried and found broken, in order:
#
# 1) `PROJ_CFLAGS/PROJ_LDFLAGS += -mfloat-abi=hard`, relying on gcc.mk's
#    own `CFLAGS+=$(PROJ_CFLAGS)`/`LDFLAGS+=$(PROJ_LDFLAGS)` to append it
#    AFTER gcc.mk's hardcoded `-mfloat-abi=softfp`, assuming GCC/ld take
#    the LAST -mfloat-abi= flag on the command line. Disproven
#    empirically: the final boot.elf link had `-mfloat-abi=hard` textually
#    last, yet every linked object was reported "uses VFP register
#    arguments" while the .elf itself was reported "does not" - ld's own
#    output-ABI-tag computation is not a simple last-flag-wins over two
#    occurrences of this flag.
# 2) `override CFLAGS = <full vendor CFLAGS text, hand-duplicated with
#    hard>` + `export CFLAGS`, to force a single unambiguous flag. This
#    broke a different thing: `override` makes GNU Make silently discard
#    every LATER plain `CFLAGS+=` in gcc.mk for the rest of the run - not
#    just its softfp line, but also the `-I` include-path append
#    (`CFLAGS+=${patsubst %,-I%,...}`), `CFLAGS+=$(PROJ_CFLAGS)` itself,
#    and the -DTARGET/-DTARGET_REV/debug defines. Caught because it broke
#    an unrelated file (board.c failed with "mxc_device.h: No such file
#    or directory" - the override had silently dropped its own include
#    path).
#
# The actual fix (this block): gcc.mk itself was patched (see
# externals/maxim/ai8x-synthesis/sdk/.../MAX78000/Source/GCC/gcc.mk) so
# its single hardcoded `-mfloat-abi=softfp` in CFLAGS/CXXFLAGS/LDFLAGS is
# now `-mfloat-abi=$(MFLOAT_ABI)`, defaulting to softfp when MFLOAT_ABI is
# unset - so there is exactly one -mfloat-abi= flag on any given command
# line, selected by a variable, with no duplicate-flag ambiguity and no
# `override` needed anywhere.
#
# PeriphDrivers/SDHC/FAT32 each build via their own RECURSIVE $(MAKE)
# sub-process (confirmed in the build log: separate "make[2]: Entering
# directory" sections) that re-`include`s this same gcc.mk fresh. A
# recursive $(MAKE) does NOT automatically inherit a plain variable from
# this process - confirmed periphdriver.mk's recipe
# (`$(MAKE) -f .../libPeriphDriver.mk lib BUILD_DIR=...`) only forwards
# BUILD_DIR explicitly - so MFLOAT_ABI must be `export`ed to reach those
# sub-processes via the environment; once there, each sub-process's own
# fresh gcc.mk inclusion picks it up the same way, so no further wiring is
# needed per sub-make.
#
# Must be set before every `include` of a vendor .mk later in this file
# (board.mk/periphdriver.mk/sdhc.mk/fat32.mk/gcc.mk) - confirmed by an
# earlier, empirically-diagnosed bug in this same file where a
# too-late-positioned PROJ_CFLAGS/PROJ_LIBS addition was silently dropped;
# see the comment further down near the lib/detect block for the full
# story. Do not move this below those includes.
ifeq "$(RISCV_CORE)" ""
MFLOAT_ABI=hard
export MFLOAT_ABI
# PeriphDrivers' own periphdriver.mk/libPeriphDriver.mk separately select
# their "hardfp" vs "softfp" OUTPUT FILENAME via MFLOAT_FLAGS (unrelated
# to gcc.mk's actual -mfloat-abi compile flag, which MFLOAT_ABI above now
# drives) - without this, the link step (evaluated directly in this
# process, sees MFLOAT_FLAGS fine) expects libPeriphDriver_hardfp.a, but
# the actual recursive build (which didn't see MFLOAT_FLAGS at all)
# produces libPeriphDriver_softfp.a instead - confirmed empirically: that
# exact filename mismatch is what happened before this export was added.
MFLOAT_FLAGS=hard
export MFLOAT_FLAGS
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
# GSM/cellular transfer (CommTask, lib/hal/src/max78000/w_hal_gsm*.cpp) is
# disabled by default - this product doesn't ship with cellular transfer
# and the code costs ~44 KB of CORE_0's flash budget it can't currently
# spare (see doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md ss5.4 and the
# flash-partitioning work around it). Disabling is a supported, already-
# anticipated configuration, not a new code path: AudioTask.cpp already
# branches on `#if COMM_CORE == INVALID_CORE_NUM` to push a "fake"
# response directly instead of routing through CommTask - the same
# fail-safe, recording-must-not-depend-on-this pattern already used for
# AI detection. Still overridable (ifeq "$(COMM_CORE)" "" below), same as
# DETECT_CORE, if cellular transfer is ever added back for a build that
# can afford it.
ifeq "$(COMM_CORE)" ""
COMM_CORE=$(INVALID_CORE_NUM)
endif
ifeq "$(BLE_CORE)" ""
BLE_CORE=$(CORE_0)
endif
CONSOLE_CORE=$(CORE_0)
# DetectTask runs on CORE_0 (ARM M4), cooperatively scheduled alongside
# AudioTask/StorageTask - NOT the idle RISC-V core (CORE_1). The mel
# front-end's CMSIS-DSP FFT (arm_rfft_fast_f32) is ARM M4-only; porting a
# fixed-point FFT to RISC-V was considered and deferred - see
# doc/AI_DETECTION_INTEGRATION_DESIGN.md section 3. Measured real-time
# headroom (doc section 2.3) is ~4.2x, which is why this is safe on CORE_0
# as long as DetectTask::run() stays chunked (see DetectTask.cpp).
ifeq "$(DETECT_CORE)" ""
DETECT_CORE=$(CORE_0)
endif
OFF_CHIP_MEMORY_CORE=$(CORE_0)
PM_CORE=$(CORE_0)
RTC_CORE=$(CORE_1)
STORAGE_CORE=$(CORE_0)
endif

PROJ_CFLAGS+=-D__CORE__=$(CORE) -DINVALID_CORE_NUM=$(INVALID_CORE_NUM) -DCORE_0=$(CORE_0) -DCORE_1=$(CORE_1) -DNUM_CORES=$(NUM_CORES)
PROJ_CFLAGS+=-DAUDIO_CORE=$(AUDIO_CORE) -DCOMM_CORE=$(COMM_CORE) -DCONSOLE_CORE=$(CONSOLE_CORE)
PROJ_CFLAGS+=-DWS_PREDICTIONS_CSV
PROJ_CFLAGS+=-DDETECT_CORE=$(DETECT_CORE) -DOFF_CHIP_MEMORY_CORE=$(OFF_CHIP_MEMORY_CORE)
PROJ_CFLAGS+=-DPM_CORE=$(PM_CORE) -DRTC_CORE=$(RTC_CORE)
PROJ_CFLAGS+=-DSTORAGE_CORE=$(STORAGE_CORE)
PROJ_CFLAGS+=-DBLE_CORE=$(BLE_CORE)

# BLE module profile: HM-10 unless another is chosen
ifeq "$(BLE_FW)" ""
BLE_FW=BLE_HM10
endif

# Host RTC wake is off unless asked for
ifeq "$(RTC_WAKE)" ""
RTC_WAKE=0
endif

ifeq "$(filter $(RTC_WAKE),0 1)" ""
$(error Invalid RTC_WAKE=$(RTC_WAKE). RTC_WAKE must be 0 or 1)
endif
PROJ_CFLAGS+=-DRTC_WAKE=$(RTC_WAKE)

ifeq "$(filter $(BLE_FW),BLE_HM10 BLE_CORE_HC42 BLE_CORE_HC42CUSTOM BLE_CORE_CUSTOM)" ""
$(error Invalid BLE_FW=$(BLE_FW). Supported: BLE_HM10, BLE_CORE_HC42, BLE_CORE_HC42CUSTOM, BLE_CORE_CUSTOM)
endif
PROJ_CFLAGS+=-D$(BLE_FW)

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
# options: sph0645, max9867, sgtl5000
I2S_PERIPHERAL=tlv320aic3204
endif
ifeq "$(OCM_PERIPHERAL)" ""
OCM_PERIPHERAL=n01s830
endif
# No External RTC on FTHR_RevA
ifeq "$(RTC_PERIPHERAL)" ""
RTC_PERIPHERAL=none
endif
# No DHT/humidity sensor on FTHR_RevA either - this board default was
# missing entirely (only WS_Rev1's block set one), which left
# DHT_PERIPHERAL empty and WHAL_DHT_PERIPHERAL_FILE pointing at a
# nonexistent "w_hal_dht_.cpp", breaking this target's build outright.
# Confirmed by hitting exactly that "No rule to make target
# .../w_hal_dht_.o" error building BOARD=FTHR_RevA directly.
ifeq "$(DHT_PERIPHERAL)" ""
DHT_PERIPHERAL=none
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
SRCS+=$(WHAL_RTC_PERIPHERAL_FILE)
# wildsonic hand-patch: the bootloader (BOOT=1) never calls into audio
# codec (I2S), off-chip memory (OCM), or humidity/temp (DHT) peripheral
# code - loader/main.cpp only uses the RTC peripheral driver. These were
# previously pulled into the bootloader unconditionally, which fit under
# WS_Rev1's smaller I2S/OCM drivers (sgtl5000/is66wvs) but overflowed the
# bootloader's fixed 128KB region by 956 bytes under FTHR_RevA's larger
# ones (max9867/n01s830 + the max20303 PMIC driver they pull in).
# --gc-sections can't recover this space because these are large,
# monolithic driver functions, not dead code the linker can split apart.
ifeq "$(BOOT)" ""
SRCS+=$(WHAL_I2S_PERIPHERAL_FILE)
SRCS+=$(WHAL_OCM_PERIPHERAL_COMMON) $(WHAL_OCM_PERIPHERAL_FILE)
SRCS+=$(WHAL_DHT_PERIPHERAL_FILE)
endif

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
# This core (RTC_CORE only - see the DETECT_CORE comment above) has a
# 4 KB FLASH budget and nothing on its actual boot path ever prints a
# float/double: every %f/%e call site in this codebase (console.cpp,
# CommTask.cpp, OnBootConfig.cpp, DeviceConfig::get_location()) is either
# gated to a CORE_0-only core or, for get_location(), confirmed absent
# from this core's linked image (--gc-sections never retains it).
# externals/printf's _vsnprintf() compiles its float-formatting support
# as one inseparable function body, though, so merely calling
# printf()/snprintf() at all for an unrelated (integer/string) message
# pulls that whole code path in regardless - -ffunction-sections/
# --gc-sections can't split a single function's internal branches.
# Measured cost before this: ~13 KB (printf's own float-formatting
# helpers plus the soft-float double-precision libgcc routines they
# require - __adddf3/__subdf3/__divdf3/__muldf3/etc). Disabling these
# externals/printf feature macros removes that code at preprocessing
# time, before the compiler ever sees it - scoped to this core's own
# compile of printf.c only, no effect on CORE_0's build or behavior.
PROJ_CFLAGS+=-DPRINTF_SUPPORT_DECIMAL_SPECIFIERS=0
PROJ_CFLAGS+=-DPRINTF_SUPPORT_EXPONENTIAL_SPECIFIERS=0
endif

# Define which Board is being used
PROJ_CFLAGS+=-D$(BOARD) -DBOARD_REVISION=$(BOARD_REVISION)

# Enable all warnings
PROJ_CFLAGS+=-Wall -Wcast-align -Werror
# NOTE: a temporary local-toolchain-compat shim lived here while
# externals/maxim/ai8x-synthesis's real pinned SDK (specifically its nested
# `sdk` submodule, git@github.com:wildsonictech/MAX78000_SDK.git) was
# inaccessible and a generic standalone MaximSDK install was substituted
# for it. That substitution surfaced a real MXC_I2C_GET_I2C API gap (fixed
# with a mechanically-derived compat macro) plus several -Werror-sensitive
# warnings attributable to a local arm-none-eabi-gcc point-release
# mismatch (2021.07 installed vs. 2021.10/12.3.rel1 recommended). Now that
# the real pinned SDK is checked out, MXC_I2C_GET_I2C is correctly defined
# by it directly (confirmed: the compat macro now conflicts/redefines
# rather than filling a gap) - that shim has been removed. The toolchain
# point-release question is independent of which SDK copy is used (it's
# about the compiler, not the library) and has not been re-verified since
# - if a cast-align/strict-prototypes/double-promotion/overflow warning
# reappears under -Werror with the real SDK, that is the toolchain-version
# question resurfacing, not a new regression; see
# externals/maxim/ai8x-synthesis/README.md's Toolchain section for the
# exact recommended version before adding any new suppression back.

# AI detection pipeline (DetectTask) - ARM-core app build ONLY. Not BOOT
# (the bootloader never runs detection) and not RISCV_CORE (the vendored
# model/front-end and the CMSIS-DSP library below are ARM M4-only - see
# doc/AI_DETECTION_INTEGRATION_DESIGN.md section 3 for why RISC-V was
# considered and deferred). PROJ_FOLDERS/PROJ_CXX_FILES/PROJ_INCLUDES
# arrive here as command-line overrides from max78000.mk, so `override`
# is required for these additions to actually take effect rather than
# being silently discarded.
#
# IMPORTANT - placement matters: this block MUST be the last thing to
# touch PROJ_CFLAGS/PROJ_FOLDERS/PROJ_CXX_FILES/PROJ_INCLUDES/PROJ_LDFLAGS/
# PROJ_LIBS in this file. Once `override` is used on a variable, GNU Make
# silently discards every subsequent PLAIN (non-override) assignment to
# that same variable for the rest of the run - it does not just win
# precedence once, it locks the variable's origin. An earlier version of
# this block sat above the plain `PROJ_CFLAGS+=-Wall -Wcast-align -Werror`
# (and the ARM_MATH_CM4/board defines) and silently discarded all of them,
# so the build was actually compiling without -Werror for a time without
# any error being reported. Keep this block last, or that regression
# reappears silently.
ifeq "$(RISCV_CORE)$(BOOT)" ""
DETECT_FOLDER=$(CURDIR)/../lib/detect/src/
override PROJ_FOLDERS+=$(DETECT_FOLDER)
override PROJ_INCLUDES+=-I$(CURDIR)/../lib/detect/include/
override PROJ_CXX_FILES+=$(wildcard $(DETECT_FOLDER)*.c) $(wildcard $(DETECT_FOLDER)*.cpp) $(wildcard $(DETECT_FOLDER)*.S)
IPATH=$(PROJ_INCLUDES:-I%=%)
# Precompiled CMSIS-DSP (mel_frontend.c's arm_rfft_fast_f32 FFT).
override PROJ_LDFLAGS+=-L$(CMSIS_ROOT)/Lib/GCC
override PROJ_LIBS+=-larm_cortexM4lf_math
# NOTE: -l prefix added explicitly (not relying on gcc.mk's own
# PROJ_LIBS:=$(addprefix -l,...) step for this entry) because that step
# runs via `:=` (immediate expansion) before this block's own position in
# the file is reached - empirically confirmed: without the explicit -l
# here, this entry reaches the final link command unprefixed and
# arm-none-eabi-gcc tries to open it as a literal filename.
# cnn.c (generated, do-not-edit) calls MXC_NVIC_SetVector(), a newer-SDK
# naming convention this pinned SDK doesn't provide - see
# lib/detect/include/mxc_nvic_compat.h for why this is permanent, not a
# temporary shim. Scoped to this same build pass since that's the only
# place cnn.c is compiled.
override PROJ_CFLAGS+=-include $(CURDIR)/../lib/detect/include/mxc_nvic_compat.h
endif

# Specify STACK SIZE
STACK_SIZE=4096
# HEAP not used
HEAP_SIZE=16

ifneq "$(BOOT)" ""
BUILD_DIR=$(CURDIR)/out/$(TARGET)/$(TARGET).boot
PROJECT=$(TARGET_LC).boot
else
BUILD_DIR=$(CURDIR)/out/$(TARGET)/$(TARGET).$(CORE)
PROJECT=$(TARGET_LC).$(CORE)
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

# Replace 60KB Japanese DBCS ffunicode.o in FAT32.a with compact CP437 version (saves ~60KB flash)
FAT32_CP437_SRC=$(CURDIR)/../lib/hal/src/peripheral/ffunicode_cp437.c
${BUILD_DIR}/ffunicode.o: $(FAT32_CP437_SRC) ${FAT32_DRIVER_BUILD_DIR}/FAT32.a
	@$(CC) -c $(CFLAGS) -I$(FAT32_DRIVER_DIR)/source $(FAT32_CP437_SRC) -o $@
	@$(AR) rcs ${FAT32_DRIVER_BUILD_DIR}/FAT32.a $@

${BUILD_DIR}/${PROJECT}.elf: ${BUILD_DIR}/ffunicode.o

libclean:
	$(MAKE)  -f $(PERIPH_DRIVER_DIR)/periphdriver.mk clean.periph

clean:
	rm -rf $(PROJ_OUT_DIR)

# Remove spurious generated build folder
$(TARGET): all
	rmdir ../build..