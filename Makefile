APP := fablecraft
CC := clang

SRC_C := $(wildcard src/*.c)
SRC_M := $(wildcard src/*.m)
OBJ := $(SRC_C:src/%.c=build/%.o) $(SRC_M:src/%.m=build/%.o)
HDR := $(wildcard src/*.h)

CFLAGS := -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter -DGL_SILENCE_DEPRECATION
MFLAGS := -fobjc-arc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations -DGL_SILENCE_DEPRECATION
LDFLAGS := -framework Cocoa -framework OpenGL -framework AudioToolbox

$(APP): $(OBJ)
	$(CC) -o $@ $(OBJ) $(LDFLAGS)

build/%.o: src/%.c $(HDR) | build
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: src/%.m $(HDR) | build
	$(CC) $(MFLAGS) -c $< -o $@

build:
	mkdir -p build

run: $(APP)
	./$(APP)

clean:
	rm -rf build $(APP)

.PHONY: run clean
