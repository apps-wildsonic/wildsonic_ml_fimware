CORE_0=0
AUDIO_CORE=$(CORE_0)
COMM_CORE=$(CORE_0)
DETECT_CORE=$(CORE_0)
STORAGE_CORE=$(CORE_0)

CORE=$(CORE_0)

DEFINES=-D__CORE__=$(CORE) -DCORE_0=$(CORE_0)
DEFINES+=-DAUDIO_CORE=$(AUDIO_CORE) -DCOMM_CORE=$(COMM_CORE)
DEFINES+=-DDETECT_CORE=$(DETECT_CORE) -DSTORAGE_CORE=$(STORAGE_CORE)

CXX=g++

CXXFLAGS=-std=c++11 -g
CXXFLAGS+=-pedantic -Wall -Wextra -Wcast-align -Wcast-qual -Wctor-dtor-privacy -Wdisabled-optimization
CXXFLAGS+=-Wformat=2 -Winit-self -Wlogical-op -Wmissing-declarations -Wmissing-include-dirs -Wnoexcept
CXXFLAGS+=-Wold-style-cast -Woverloaded-virtual -Wredundant-decls -Wshadow -Wsign-conversion -Wsign-promo
CXXFLAGS+=-Wstrict-null-sentinel -Wstrict-overflow=5 -Wswitch-default -Wundef -Werror -Wno-unused

SRCS=$(PROJ_CXX_FILES)
SRCS+=$(wildcard ../lib/hal/src/sim/*.cpp)

INCLUDES=$(PROJ_INCLUDES)

LIBS=-lm

_OBJ_1 = $(SRCS:.cpp=.o)
_OBJ = $(_OBJ_1:../%=%)	# Remove prefix
OBJ = $(patsubst %,$(PROJ_OUT_DIR)/$(TARGET)/$(PROJ_OBJ_DIR)/%,$(_OBJ))

$(PROJ_OUT_DIR)/$(TARGET)/$(PROJ_OBJ_DIR)/%.o: ../%.cpp
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	$(CXX) -c $< -o $@ $(CXXFLAGS) $(INCLUDES) $(DEFINES)


$(TARGET): $(OBJ)
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))

	$(CXX) -o $(PROJ_OUT_DIR)/$(TARGET)/$@.out $^ $(CXXFLAGS) $(LIBS)

.PHONY: clean
clean:
	rm -rf $(PROJ_OUT_DIR)