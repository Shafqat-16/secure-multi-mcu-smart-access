# nRF9160 cellular IoT gateway application -- nRF Connect SDK / Zephyr v3.4.
#
# Target board: nrf9160dk/nrf9160/ns (Cortex-M33 non-secure image, TF-M
# secure firmware handles the secure partition -- see prj.conf's
# CONFIG_TFM_PROFILE_TYPE_MINIMAL).
#
# This CMakeLists wires the portable, host-tested C11 application logic
# from ../cellular, ../telemetry, ../alerts, ../cloud, ../ota, ../power and
# ../../common/src straight into the Zephyr app image -- none of those
# sources depend on any Zephyr header, so they build unmodified here and
# under nrf9160/tests/Makefile's plain-gcc host harness.
cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(nrf9160_gateway)

set(COMMON_DIR   ${CMAKE_CURRENT_SOURCE_DIR}/../../common)
set(NRF9160_DIR  ${CMAKE_CURRENT_SOURCE_DIR}/..)

# NORDIC SDK APP START
target_sources(app PRIVATE
    src/main.c
    src/cloud_transport_mqtt.c
    src/ota_platform_ops.c

    # Portable application logic (shared with the host test build).
    ${NRF9160_DIR}/cellular/cellular_sm.c
    ${NRF9160_DIR}/telemetry/telemetry_batcher.c
    ${NRF9160_DIR}/alerts/alert_manager.c
    ${NRF9160_DIR}/cloud/cloud_client.c
    ${NRF9160_DIR}/ota/ota_manager.c
    ${NRF9160_DIR}/power/power.c

    # Shared common/ library (protocol, messages, event log, fsm, ota_sm).
    ${COMMON_DIR}/src/mcu_types.c
    ${COMMON_DIR}/src/mcu_protocol.c
    ${COMMON_DIR}/src/mcu_messages.c
    ${COMMON_DIR}/src/mcu_sequence.c
    ${COMMON_DIR}/src/mcu_link.c
    ${COMMON_DIR}/src/crc16.c
    ${COMMON_DIR}/src/sha256.c
    ${COMMON_DIR}/src/hkdf.c
    ${COMMON_DIR}/src/ring_buffer.c
    ${COMMON_DIR}/src/event_log.c
    ${COMMON_DIR}/src/fsm.c
    ${COMMON_DIR}/src/ota_sm.c
)
# NORDIC SDK APP END

zephyr_include_directories(
    src
    ${COMMON_DIR}/include
    ${NRF9160_DIR}/cellular
    ${NRF9160_DIR}/telemetry
    ${NRF9160_DIR}/alerts
    ${NRF9160_DIR}/cloud
    ${NRF9160_DIR}/ota
    ${NRF9160_DIR}/power
)
