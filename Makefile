CXX ?= c++
CXXFLAGS ?= -std=c++17 -Wall -Wextra
BUILD_DIR := build

.PHONY: test clean

test: $(BUILD_DIR)/test_rts_decoder
	$(BUILD_DIR)/test_rts_decoder

$(BUILD_DIR)/test_rts_decoder: tests/test_rts_decoder.cpp components/somfy/rts_decoder.h
	@mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -Icomponents/somfy $< -o $@

clean:
	rm -rf $(BUILD_DIR)
