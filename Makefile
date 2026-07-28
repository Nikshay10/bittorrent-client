CC      := cc
CFLAGS  := -std=c11 -Wall -Wextra -Wpedantic -g -O0
SRC_DIR := src
TEST_DIR:= tests
BUILD_DIR := build

# All source files except main.c go into the shared "core" object set,
# so both the main binary and the test binary can link against them.
CORE_SRCS := $(filter-out $(SRC_DIR)/main.c,$(wildcard $(SRC_DIR)/*.c))
CORE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(CORE_SRCS))

.PHONY: all test clean

all: $(BUILD_DIR)/bt-client

# --- main binary -----------------------------------------------------------

$(BUILD_DIR)/bt-client: $(BUILD_DIR)/main.o $(CORE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

$(BUILD_DIR)/main.o: $(SRC_DIR)/main.c $(SRC_DIR)/bencode.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c $(SRC_DIR)/%.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# --- tests -------------------------------------------------------------

test: $(BUILD_DIR)/test_bencode
	$(BUILD_DIR)/test_bencode

$(BUILD_DIR)/test_bencode: $(TEST_DIR)/test_bencode.c $(CORE_OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_bencode.c $(CORE_OBJS)

# --- housekeeping --------------------------------------------------------

clean:
	rm -rf $(BUILD_DIR)
