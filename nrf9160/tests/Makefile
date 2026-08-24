# Host-side test build for the nrf9160/ subsystem.
# Mirrors common/tests/Makefile's style exactly: no CMake dependency, gcc +
# make only (see docs/testing_strategy.md and nrf9160/README.md).

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -g -O0
COMMON_INC   = -I../../common/include -I../../common/tests
NRF9160_INC  = -I../cellular -I../telemetry -I../alerts -I../cloud -I../ota -I../power
INCLUDES = $(COMMON_INC) $(NRF9160_INC)

COMMON_SRC  = ../../common/src
CELLULAR    = ../cellular
TELEMETRY   = ../telemetry
ALERTS      = ../alerts
CLOUD       = ../cloud
OTA         = ../ota
POWER       = ../power
BUILD_DIR   = build

TESTS = test_cellular_sm test_telemetry_batcher test_alert_manager \
        test_cloud_client test_ota_manager test_power

.PHONY: all test clean

all: test

test: $(addprefix $(BUILD_DIR)/,$(TESTS))
	@echo "=== Running nrf9160/ host test suite ==="
	@fail=0; \
	for t in $(TESTS); do \
		echo "--- $$t ---"; \
		./$(BUILD_DIR)/$$t || fail=1; \
	done; \
	exit $$fail

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_cellular_sm: test_cellular_sm.c \
		$(CELLULAR)/cellular_sm.c \
		$(COMMON_SRC)/fsm.c $(COMMON_SRC)/event_log.c $(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_telemetry_batcher: test_telemetry_batcher.c \
		$(TELEMETRY)/telemetry_batcher.c \
		$(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_alert_manager: test_alert_manager.c \
		$(ALERTS)/alert_manager.c $(TELEMETRY)/telemetry_batcher.c \
		$(COMMON_SRC)/event_log.c $(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_cloud_client: test_cloud_client.c \
		$(CLOUD)/cloud_client.c $(CLOUD)/cloud_mock_transport.c \
		$(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_ota_manager: test_ota_manager.c \
		$(OTA)/ota_manager.c $(OTA)/ota_mock_ops.c \
		$(COMMON_SRC)/ota_sm.c $(COMMON_SRC)/fsm.c $(COMMON_SRC)/event_log.c $(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_power: test_power.c \
		$(POWER)/power.c $(CELLULAR)/cellular_sm.c $(TELEMETRY)/telemetry_batcher.c \
		$(COMMON_SRC)/fsm.c $(COMMON_SRC)/event_log.c $(COMMON_SRC)/mcu_types.c \
		| $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

clean:
	rm -rf $(BUILD_DIR)
