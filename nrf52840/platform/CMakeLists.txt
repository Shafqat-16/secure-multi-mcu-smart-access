# Zephyr / nRF Connect SDK application build for the nRF52840 role.
#
# Build (from within an nRF Connect SDK west workspace, e.g. the one
# rooted at the NCS install used during development of this project):
#   west build -b nrf52840dk/nrf52840 -d build/nrf52840 nrf52840/platform
#
# This CMakeLists pulls in the portable, host-tested application core
# from common/ and nrf52840/{security,access_control,ble,communication,
# storage,power,src} directly -- there is exactly one implementation of
# each module, shared between the host test binaries (see
# nrf52840/tests/Makefile) and this real firmware build. Only main.c and
# the Zephyr BT GATT service definition in this directory are
# Zephyr-specific.

cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(secure_access_nrf52840)

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

target_include_directories(app PRIVATE
  ${REPO_ROOT}/common/include
  ${REPO_ROOT}/nrf52840/security
  ${REPO_ROOT}/nrf52840/access_control
  ${REPO_ROOT}/nrf52840/ble
  ${REPO_ROOT}/nrf52840/communication
  ${REPO_ROOT}/nrf52840/storage
  ${REPO_ROOT}/nrf52840/power
  ${REPO_ROOT}/nrf52840/src
)

target_sources(app PRIVATE
  # Portable core (identical to what nrf52840/tests/Makefile compiles for host tests)
  ${REPO_ROOT}/common/src/crc16.c
  ${REPO_ROOT}/common/src/sha256.c
  ${REPO_ROOT}/common/src/hkdf.c
  ${REPO_ROOT}/common/src/mcu_types.c
  ${REPO_ROOT}/common/src/mcu_protocol.c
  ${REPO_ROOT}/common/src/mcu_messages.c
  ${REPO_ROOT}/common/src/mcu_sequence.c
  ${REPO_ROOT}/common/src/mcu_link.c
  ${REPO_ROOT}/common/src/ring_buffer.c
  ${REPO_ROOT}/common/src/event_log.c
  ${REPO_ROOT}/common/src/fsm.c
  ${REPO_ROOT}/nrf52840/security/credential_store.c
  ${REPO_ROOT}/nrf52840/security/session.c
  ${REPO_ROOT}/nrf52840/access_control/access_control_sm.c
  ${REPO_ROOT}/nrf52840/ble/ble_server.c
  ${REPO_ROOT}/nrf52840/ble/ble_gatt_service.c
  ${REPO_ROOT}/nrf52840/ble/ble_auth_handler.c
  ${REPO_ROOT}/nrf52840/ble/ble_command_handler.c
  ${REPO_ROOT}/nrf52840/ble/ble_status_notifier.c
  ${REPO_ROOT}/nrf52840/communication/uart_framer.c
  ${REPO_ROOT}/nrf52840/storage/nvs_storage.c
  ${REPO_ROOT}/nrf52840/power/power.c
  ${REPO_ROOT}/nrf52840/src/device_app.c
  # Zephyr-specific glue (this directory only)
  src/main.c
  src/zephyr_gatt_service.c
  src/zephyr_uart_transport.c
  src/zephyr_storage_backend.c
)
