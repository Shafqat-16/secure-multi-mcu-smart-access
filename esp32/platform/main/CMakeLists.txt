# "main" component: wires the platform-independent host-testable logic
# (safety/, actuator/, sensors/, communication/, storage/, power/, plus
# the shared common/ library) together with the ESP-IDF-specific
# hardware backends and app_main.c.
#
# *** NOT BUILD-VERIFIED IN THIS ENVIRONMENT *** -- see esp32/README.md.
# Paths below are relative to esp32/platform/main/ and reference the
# same source files exercised by esp32/tests/Makefile on the host,
# plus the two ESP-IDF-only backend files that host tests never build
# (actuator_esp32_ledc.c, door_sensor_esp32_gpio.c).

idf_component_register(
    SRCS
        "app_main.c"
        "../../safety/lock_sm.c"
        "../../safety/safety_monitor.c"
        "../../actuator/actuator.c"
        "../../actuator/actuator_esp32_ledc.c"
        "../../sensors/door_sensor.c"
        "../../sensors/door_sensor_esp32_gpio.c"
        "../../communication/command_validator.c"
        "../../communication/esp32_comm.c"
        "../../storage/local_event_buffer.c"
        "../../power/power.c"
        "../../../common/src/mcu_types.c"
        "../../../common/src/mcu_protocol.c"
        "../../../common/src/mcu_messages.c"
        "../../../common/src/mcu_sequence.c"
        "../../../common/src/mcu_link.c"
        "../../../common/src/event_log.c"
        "../../../common/src/fsm.c"
        "../../../common/src/ring_buffer.c"
        "../../../common/src/crc16.c"
        "../../../common/src/sha256.c"
    INCLUDE_DIRS
        "."
        "../../safety"
        "../../actuator"
        "../../sensors"
        "../../communication"
        "../../storage"
        "../../power"
        "../../../common/include"
    REQUIRES
        driver
        nvs_flash
        esp_wifi
        esp_pm
)
