# Host-side test build for nRF52840 portable application logic
# (security/session/access-control). BLE and Zephyr driver code is
# excluded here by design -- it requires the nRF Connect SDK / Zephyr
# toolchain and is built via the top-level west workspace instead (see
# nrf52840/README.md).

CC      ?= gcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -g -O0
COMMON_INC  = -I../../common/include
LOCAL_INC   = -I../security -I../access_control -I../ble -I../src -I../communication -I../storage -I../power
INCLUDES = $(COMMON_INC) $(LOCAL_INC) -I../../common/tests
COMMON_SRC = ../../common/src
BUILD_DIR = build

TESTS = test_credential_store test_session test_device_app test_uart_framer test_nvs_storage test_power

DEVICE_APP_SRCS = ../src/device_app.c \
                   ../ble/ble_server.c ../ble/ble_gatt_service.c \
                   ../ble/ble_auth_handler.c ../ble/ble_command_handler.c ../ble/ble_status_notifier.c \
                   ../security/session.c ../security/credential_store.c \
                   ../access_control/access_control_sm.c \
                   $(COMMON_SRC)/mcu_link.c $(COMMON_SRC)/mcu_messages.c $(COMMON_SRC)/mcu_sequence.c \
                   $(COMMON_SRC)/mcu_protocol.c $(COMMON_SRC)/crc16.c $(COMMON_SRC)/sha256.c \
                   $(COMMON_SRC)/hkdf.c $(COMMON_SRC)/event_log.c $(COMMON_SRC)/fsm.c $(COMMON_SRC)/mcu_types.c

.PHONY: all test clean
all: test

test: $(addprefix $(BUILD_DIR)/,$(TESTS))
	@echo "=== Running nrf52840/ host test suite ==="
	@fail=0; \
	for t in $(TESTS); do \
		echo "--- $$t ---"; \
		./$(BUILD_DIR)/$$t || fail=1; \
	done; \
	exit $$fail

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/test_credential_store: test_credential_store.c ../security/credential_store.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_session: test_session.c ../security/session.c ../security/credential_store.c \
		$(COMMON_SRC)/hkdf.c $(COMMON_SRC)/sha256.c $(COMMON_SRC)/mcu_protocol.c \
		$(COMMON_SRC)/crc16.c $(COMMON_SRC)/mcu_sequence.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_device_app: test_device_app.c $(DEVICE_APP_SRCS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_uart_framer: test_uart_framer.c ../communication/uart_framer.c \
		$(COMMON_SRC)/mcu_protocol.c $(COMMON_SRC)/crc16.c $(COMMON_SRC)/sha256.c \
		$(COMMON_SRC)/ring_buffer.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_nvs_storage: test_nvs_storage.c ../storage/nvs_storage.c ../security/credential_store.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

$(BUILD_DIR)/test_power: test_power.c ../power/power.c $(COMMON_SRC)/mcu_types.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(INCLUDES) -o $@ $^ -lm

clean:
	rm -rf $(BUILD_DIR)
