CC      := cc
CFLAGS  := -std=c11 -Wall -Wextra -Wpedantic -g -O0 -Isrc
SRC_DIR := src
TOOLS_DIR := tools
TEST_DIR:= tests
BUILD_DIR := build

# All src/*.c except main.c form the shared "core" object set, linked
# into the main client, the debug tool, and every test binary.
CORE_SRCS := $(filter-out $(SRC_DIR)/main.c,$(wildcard $(SRC_DIR)/*.c))
CORE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(CORE_SRCS))

.PHONY: all test test-integration clean

all: $(BUILD_DIR)/bt-client $(BUILD_DIR)/bendump

# --- main client -------------------------------------------------------

$(BUILD_DIR)/bt-client: $(BUILD_DIR)/main.o $(CORE_OBJS)
	$(CC) $(CFLAGS) -o $@ $^

$(BUILD_DIR)/main.o: $(SRC_DIR)/main.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c $(SRC_DIR)/%.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# --- debug tool ----------------------------------------------------------

$(BUILD_DIR)/bendump: $(TOOLS_DIR)/bendump.c $(BUILD_DIR)/bencode.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TOOLS_DIR)/bendump.c $(BUILD_DIR)/bencode.o

# --- tests -----------------------------------------------------------------

test: $(BUILD_DIR)/test_bencode $(BUILD_DIR)/test_sha1 $(BUILD_DIR)/test_torrent $(BUILD_DIR)/test_tracker
	@echo "--- bencode ---"; $(BUILD_DIR)/test_bencode
	@echo "--- sha1 ---";     $(BUILD_DIR)/test_sha1
	@echo "--- torrent ---";  $(BUILD_DIR)/test_torrent
	@echo "--- tracker ---";  $(BUILD_DIR)/test_tracker

$(BUILD_DIR)/test_bencode: $(TEST_DIR)/test_bencode.c $(BUILD_DIR)/bencode.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_bencode.c $(BUILD_DIR)/bencode.o

$(BUILD_DIR)/test_sha1: $(TEST_DIR)/test_sha1.c $(BUILD_DIR)/sha1.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_sha1.c $(BUILD_DIR)/sha1.o

$(BUILD_DIR)/test_torrent: $(TEST_DIR)/test_torrent.c $(CORE_OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_torrent.c $(CORE_OBJS)

$(BUILD_DIR)/test_tracker: $(TEST_DIR)/test_tracker.c $(CORE_OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_tracker.c $(CORE_OBJS)

$(BUILD_DIR)/test_tracker_live: $(TEST_DIR)/test_tracker_live.c $(CORE_OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $(TEST_DIR)/test_tracker_live.c $(CORE_OBJS)

# Real end-to-end test: starts a fake tracker over loopback and runs the
# actual socket/HTTP client in tracker.c against it. Separate from
# `test` because it needs python3 and working loopback networking,
# which not every environment provides.
test-integration: $(BUILD_DIR)/test_tracker_live
	./tests/run_tracker_integration_test.sh

# --- housekeeping ----------------------------------------------------------

clean:
	rm -rf $(BUILD_DIR)
