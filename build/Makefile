# Specify the target
ifeq "$(TARGET)" ""
TARGET=SIM
endif

CC=g++
CFLAGS=-std=c++11 -g -Wall
CFLAGS+=-pedantic -Wall -Wextra -Wcast-align -Wcast-qual -Wctor-dtor-privacy -Wdisabled-optimization
CFLAGS+=-Wformat=2 -Winit-self -Wlogical-op -Wmissing-declarations -Wmissing-include-dirs -Wnoexcept
CFLAGS+=-Wold-style-cast -Woverloaded-virtual -Wredundant-decls -Wshadow -Wsign-conversion -Wsign-promo
CFLAGS+=-Wstrict-null-sentinel -Wstrict-overflow=5 -Wswitch-default -Wundef -Werror -Wno-unused
CFLAGS+=-I../app/include/ -I../lib/queue/include/ -I../lib/task/include/

OUT_DIR=out
OBJ_DIR=obj
LDIR =../lib

LIBS=-lm

CPPFILES = $(shell find ../app -type f -name '*.cpp')
CPPFILES += $(shell find ../lib -type f -name '*.cpp')

_OBJ_1 = $(CPPFILES:.cpp=.o)
_OBJ = $(_OBJ_1:../%=%)	# Remove prefix
OBJ = $(patsubst %,$(OUT_DIR)/$(TARGET)/$(OBJ_DIR)/%,$(_OBJ))

$(OUT_DIR)/$(TARGET)/$(OBJ_DIR)/%.o: ../%.cpp
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))
	$(CC) -c $< -o $@ $(CFLAGS)


$(TARGET): $(OBJ)
	$(shell [ -d $(dir $@) ] || mkdir -p $(dir $@))

	$(CC) -o $(OUT_DIR)/$(TARGET)/$@.out $^ $(CFLAGS) $(LIBS)

.PHONY: clean
clean:
	rm -rf $(OUT_DIR)