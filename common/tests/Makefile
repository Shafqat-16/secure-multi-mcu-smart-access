# Host-side test build for the common/ library.
# No CMake dependency by design: the CI/dev environment for this project
# guarantees gcc + make but not cmake (see docs/testing_strategy.md).

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -g -O0
INCLUDES = -I../include -I../../nrf52840/access_control
SRC_DIR  = ../src
BUILD_DIR = build

COMMON_SRCS = $(SRC_DIR)/crc16.c $(SRC_DIR)/sha256.c $(SRC_DIR)/hkdf.c \
              $(SRC_DIR)/mcu_types.c $(SRC_DIR)/mcu_protocol.c $(SRC_DIR)/mcu_messages.c \
              $(SRC_DIR)/mcu_sequence.c $(SRC_DIR)/ring_buffer.c $(SRC_DIR)/event_log.c \
              $(SRC_DIR)/fsm.c $(SRC_DIR)/mcu_link.c
AC_SRCS = ../../nrf52840/access_control/access_control_sm.c

TESTS = test_crc16 test_sha256 test_hkdf test_protocol test_sequence \
        test_ring_buffer test_event_log test_fsm test_messages test_access_control test_link test_ota_sm

.PHONY: all test clean

all: test

test: $(addprefix $(BUILD_DIR)/,$(TESTS))
	@echo "=== Running common/ host test suite ==="
	@fail=0; \
	for t in $(TESTS); do \
		echo "--- $$t ---"; \
		./$(BUILD_DIR)/$$t || fail=1; \
	done; \
	exit $$fail

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_crc16: test_crc16.c $(SRC_DIR)/crc16.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_sha256: test_sha256.c $(SRC_DIR)/sha256.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_hkdf: test_hkdf.c $(SRC_DIR)/hkdf.c $(SRC_DIR)/sha256.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_protocol: test_protocol.c $(SRC_DIR)/mcu_protocol.c $(SRC_DIR)/mcu_types.c $(SRC_DIR)/crc16.c $(SRC_DIR)/sha256.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_sequence: test_sequence.c $(SRC_DIR)/mcu_sequence.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_ring_buffer: test_ring_buffer.c $(SRC_DIR)/ring_buffer.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_event_log: test_event_log.c $(SRC_DIR)/event_log.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_fsm: test_fsm.c $(SRC_DIR)/fsm.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_messages: test_messages.c $(SRC_DIR)/mcu_messages.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_access_control: test_access_control.c $(AC_SRCS) $(SRC_DIR)/fsm.c $(SRC_DIR)/event_log.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_link: test_link.c $(SRC_DIR)/mcu_link.c $(SRC_DIR)/mcu_protocol.c $(SRC_DIR)/mcu_sequence.c $(SRC_DIR)/crc16.c $(SRC_DIR)/sha256.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_ota_sm: test_ota_sm.c $(SRC_DIR)/ota_sm.c $(SRC_DIR)/fsm.c $(SRC_DIR)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

clean:
	rm -rf $(BUILD_DIR)
