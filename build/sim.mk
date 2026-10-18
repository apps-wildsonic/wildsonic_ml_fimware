INVALID_CORE_NUM=-1
CORE_0=0
NUM_CORES=1
AUDIO_CORE=$(CORE_0)
COMM_CORE=$(CORE_0)
CONSOLE_CORE=$(CORE_0)
# Host simulation has no CNN accelerator to simulate and no MAX78000/CMSIS
# headers available to a host g++ build - DetectTask.cpp's #if __CORE__ ==
# DETECT_CORE guard must evaluate false here so it (and everything it pulls
# in via w_hal_cnn.cpp: cnn.h, mxc.h, the vendored model) never gets
# compiled for SIM. AudioTask's own #if DETECT_CORE == INVALID_CORE_NUM
# fallback (always "detected") then applies, unchanged from before this
# merge. See doc/AI_DETECTION_LOW_LEVEL_IMPLEMENTATION.md section 8.
DETECT_CORE=$(INVALID_CORE_NUM)
OFF_CHIP_MEMORY_CORE=$(CORE_0)
PM_CORE=$(CORE_0)
RTC_CORE=$(CORE_0)
STORAGE_CORE=$(CORE_0)

CORE=$(CORE_0)

DEFINES=-D__CORE__=$(CORE) -DINVALID_CORE_NUM=$(INVALID_CORE_NUM) -DCORE_0=$(CORE_0) -DNUM_CORES=$(NUM_CORES)
DEFINES+=-DAUDIO_CORE=$(AUDIO_CORE) -DCOMM_CORE=$(COMM_CORE) -DCONSOLE_CORE=$(CONSOLE_CORE)
DEFINES+=-DDETECT_CORE=$(DETECT_CORE) -DOFF_CHIP_MEMORY_CORE=$(OFF_CHIP_MEMORY_CORE)
DEFINES+=-DPM_CORE=$(PM_CORE) -DRTC_CORE=$(RTC_CORE)
DEFINES+=-DSTORAGE_CORE=$(STORAGE_CORE)

CC=gcc
CXX=g++

COMMON_FLAGS=-g -fno-builtin-printf
COMMON_FLAGS+=-pedantic -Wall -Wextra -Wcast-align -Wcast-qual -Wdisabled-optimization
COMMON_FLAGS+=-Wformat=2 -Winit-self -Wlogical-op -Wmissing-declarations
COMMON_FLAGS+=-Wmissing-include-dirs -Wredundant-decls -Wshadow -Wsign-conversion
COMMON_FLAGS+=-Wstrict-overflow=5 -Wswitch-default -Wundef -Werror -Wno-unused

CCFLAGS=-std=c99
CCFLAGS+=$(COMMON_FLAGS)

CXXFLAGS=-std=c++11 -Wctor-dtor-privacy -Wnoexcept -Wold-style-cast
CXXFLAGS+=-Woverloaded-virtual -Wsign-promo -Wstrict-null-sentinel
CXXFLAGS+=$(COMMON_FLAGS)

SRCS=$(PROJ_CXX_FILES)
SRCS+=$(wildcard ../lib/hal/src/sim/*.cpp)

INCLUDES=$(PROJ_INCLUDES)

LIBS=-lm -lboost_thread -lpthread

_OBJ_1 = $(SRCS:.cpp=.o)
_OBJ_2 = $(_OBJ_1:.c=.o)
_OBJ = $(_OBJ_2:../%=%)	# Remove prefix
OBJ = $(patsubst %,$(PROJ_OUT_DIR)/$(TARGET)/$(PROJ_OBJ_DIR)/%,$(_OBJ))

$(PROJ_OUT_DIR)/$(TARGET)/$(PROJ_OBJ_DIR)/%.o: ../%.cpp
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	$(CXX) -c $< -o $@ $(CXXFLAGS) $(INCLUDES) $(DEFINES)

$(PROJ_OUT_DIR)/$(TARGET)/$(PROJ_OBJ_DIR)/%.o: ../%.c
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	$(CC) -c $< -o $@ $(CCFLAGS) $(INCLUDES) $(DEFINES)

$(TARGET): $(OBJ)
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))

	$(CXX) -o $(PROJ_OUT_DIR)/$(TARGET)/$@.out $^ $(CXXFLAGS) $(LIBS)

.PHONY: clean
clean:
	@rm -rf $(PROJ_OUT_DIR)
	@rm -f $(EXTRA_BUILD_DEPENDENCIES)