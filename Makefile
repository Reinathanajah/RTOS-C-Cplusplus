CXX      := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -O2
SANFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer

SRC_DIR  := src/embedded_cpp20_oop
BIN_DIR  := build/bin
SAN_DIR  := build/san

MODULES  := \
	BessManager \
	HardwareDriverCrtp \
	QuadrupedRaiiController \
	CubeSatAdcsSensor \
	DroneRadioFrameParser

BINS     := $(addprefix $(BIN_DIR)/,$(MODULES))
SAN_BINS := $(addprefix $(SAN_DIR)/,$(MODULES))

.PHONY: all run sanitize clean

all: $(BINS)

$(BIN_DIR)/%: $(SRC_DIR)/%.cpp
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

$(SAN_DIR)/%: $(SRC_DIR)/%.cpp
	@mkdir -p $(SAN_DIR)
	$(CXX) $(SANFLAGS) $< -o $@

run: all
	@for bin in $(BINS); do \
		echo "=========================================="; \
		echo "Running $$bin"; \
		echo "=========================================="; \
		$$bin || exit 1; \
	done

sanitize: $(SAN_BINS)
	@for bin in $(SAN_BINS); do \
		echo "=========================================="; \
		echo "Sanitizing $$bin"; \
		echo "=========================================="; \
		$$bin || exit 1; \
	done

clean:
	rm -rf build
