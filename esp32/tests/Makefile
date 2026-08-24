# Host-side test build for the ESP32 subsystem's platform-independent
# application logic (safety, actuator/sensor abstractions + host-sim
# backends, communication validation). ESP-IDF-specific driver backends
# (actuator_esp32_ledc.c, door_sensor_esp32_gpio.c) and platform/
# (FreeRTOS app skeleton) are intentionally excluded here -- they require
# the ESP-IDF toolchain, which is not installed in this environment (see
# esp32/README.md). No CMake dependency by design, mirroring
# common/tests/Makefile and nrf52840/tests/Makefile exactly.

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -g -O0

COMMON_INC = -I../../common/include -I../../common/tests
LOCAL_INC  = -I../safety -I../actuator -I../sensors -I../communication -I../storage -I../power
INCLUDES   = $(COMMON_INC) $(LOCAL_INC)

COMMON_SRC = ../../common/src
SAFETY     = ../safety
ACTUATOR   = ../actuator
SENSORS    = ../sensors
COMM       = ../communication
STORAGE    = ../storage

BUILD_DIR = build

# Shared common/ objects every ESP32 test needs (fsm + event_log are the
# minimum for lock_sm; protocol/messages/link/sequence/crc16/sha256 are
# needed once command_validator/esp32_comm come into play).
COMMON_CORE = $(COMMON_SRC)/mcu_types.c $(COMMON_SRC)/fsm.c $(COMMON_SRC)/event_log.c
COMMON_PROTO = $(COMMON_SRC)/mcu_protocol.c $(COMMON_SRC)/mcu_messages.c \
               $(COMMON_SRC)/mcu_sequence.c $(COMMON_SRC)/mcu_link.c \
               $(COMMON_SRC)/crc16.c $(COMMON_SRC)/sha256.c

TESTS = test_lock_sm test_actuator_host_sim test_door_sensor_host_sim \
        test_command_validator test_safety_monitor test_local_event_buffer

.PHONY: all test clean

all: test

test: $(addprefix $(BUILD_DIR)/,$(TESTS))
	@echo "=== Running esp32/ host test suite ==="
	@fail=0; \
	for t in $(TESTS); do \
		echo "--- $$t ---"; \
		./$(BUILD_DIR)/$$t || fail=1; \
	done; \
	exit $$fail

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_lock_sm: test_lock_sm.c $(SAFETY)/lock_sm.c $(COMMON_CORE) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_actuator_host_sim: test_actuator_host_sim.c $(ACTUATOR)/actuator.c \
		$(ACTUATOR)/actuator_host_sim.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_door_sensor_host_sim: test_door_sensor_host_sim.c $(SENSORS)/door_sensor.c \
		$(SENSORS)/door_sensor_host_sim.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_command_validator: test_command_validator.c $(COMM)/command_validator.c \
		$(SAFETY)/lock_sm.c $(COMMON_CORE) $(COMMON_PROTO) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_safety_monitor: test_safety_monitor.c $(SAFETY)/safety_monitor.c \
		$(SAFETY)/lock_sm.c $(ACTUATOR)/actuator.c $(ACTUATOR)/actuator_host_sim.c \
		$(SENSORS)/door_sensor.c $(SENSORS)/door_sensor_host_sim.c $(COMMON_CORE) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_local_event_buffer: test_local_event_buffer.c $(STORAGE)/local_event_buffer.c \
		$(COMMON_SRC)/event_log.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

clean:
	rm -rf $(BUILD_DIR)
