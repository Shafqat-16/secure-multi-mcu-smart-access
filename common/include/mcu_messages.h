/**
 * @file mcu_messages.h
 * @brief Payload layouts for each mcu_msg_type_t. These structs describe
 *        the *decoded* payload; on-wire encoding is little-endian, tightly
 *        packed (see mcu_messages.c pack/unpack helpers) -- the structs
 *        themselves are NOT transmitted directly to avoid relying on
 *        compiler struct-packing/padding behaviour.
 */
#ifndef MCU_MESSAGES_H
#define MCU_MESSAGES_H

#include "mcu_types.h"
#include "mcu_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- MSG_HELLO ---------------------------------------------------- */
typedef struct msg_hello {
    uint8_t  protocol_version;
    uint8_t  device_role;     /* mcu_device_role_t */
    uint32_t device_id;
} msg_hello_t;

typedef enum mcu_device_role {
    ROLE_NRF52840 = 1,
    ROLE_ESP32    = 2,
    ROLE_NRF9160  = 3,
    ROLE_MOBILE_APP = 4,
} mcu_device_role_t;

/* ---- MSG_DEVICE_STATUS --------------------------------------------- */
typedef struct msg_device_status {
    uint8_t  battery_percent;   /* 0..100, 0xFF = unknown/mains powered */
    uint8_t  lock_state;        /* access_control_state_t */
    uint8_t  door_state;        /* lock_door_state_t */
    uint8_t  fault_flags;       /* bitmask, see mcu_fault_flags_t */
    uint32_t uptime_seconds;
} msg_device_status_t;

typedef enum mcu_fault_flags {
    FAULT_NONE               = 0,
    FAULT_MOTOR              = (1u << 0),
    FAULT_SENSOR_MISMATCH    = (1u << 1),
    FAULT_COMM_LINK          = (1u << 2),
    FAULT_LOW_BATTERY        = (1u << 3),
    FAULT_TAMPER             = (1u << 4),
    FAULT_WATCHDOG_RESET     = (1u << 5),
    FAULT_STORAGE_CORRUPT    = (1u << 6),
} mcu_fault_flags_t;

/* ---- MSG_AUTH_REQUEST (peer -> nRF52840): "I am credential X, here is
 * my nonce" -- see nrf52840/security/session.h for the full 3-message
 * mutual challenge/response flow this kicks off. */
typedef struct msg_auth_request {
    uint32_t credential_id;
    uint8_t  nonce[SESSION_NONCE_LEN]; /* peer-generated nonce */
} msg_auth_request_t;

/* ---- MSG_AUTH_RESPONSE ---------------------------------------------- */
#define SHA256_TAG_LEN_IN_AUTH 32u
typedef struct msg_auth_response {
    uint8_t  nonce_echo[SESSION_NONCE_LEN]; /* echoes the challenge nonce */
    uint8_t  proof[SHA256_TAG_LEN_IN_AUTH];  /* HMAC(session_key, nonce)   */
} msg_auth_response_t;

/* ---- MSG_LOCK_COMMAND / MSG_UNLOCK_COMMAND --------------------------- */
typedef struct msg_lock_command {
    uint32_t request_id;   /* correlates command with its result/event */
    uint8_t  actor_id;      /* opaque credential/user identifier */
} msg_lock_command_t;

/* ---- MSG_LOCK_STATUS -------------------------------------------------- */
/**
 * `state` carries whichever state space the SENDER owns and is only
 * meaningful to a consumer that knows that sender:
 *   - nRF52840 -> mobile app (BLE Lock Status characteristic): an
 *     access_control_state_t value (see nrf52840/access_control/access_control_sm.h).
 *   - ESP32 -> nRF52840 (UART link): an esp32 lock_state_t value (see
 *     esp32/safety/lock_sm.h), carried for diagnostics/logging only.
 * `reason`, by contrast, is a stable cross-MCU contract on the ESP32 ->
 * nRF52840 link: it is always one of actuator_result_t below, so the
 * nRF52840 can decide which access_control_event_t to raise without
 * needing to know the ESP32's internal state numbering.
 */
typedef struct msg_lock_status {
    uint8_t  state;
    uint8_t  reason;
    uint32_t request_id;    /* echoes the triggering command, 0 if spontaneous */
} msg_lock_status_t;

/** ESP32 -> nRF52840 actuator outcome, carried in msg_lock_status_t.reason. */
typedef enum actuator_result {
    ACTUATOR_RESULT_SUCCESS = 0, /* commanded transition completed (now UNLOCKED or LOCKED) */
    ACTUATOR_RESULT_TIMEOUT = 1, /* motor/actuator did not confirm within the bounded timeout */
    ACTUATOR_RESULT_FAULT   = 2, /* actuator or sensor hardware fault */
    ACTUATOR_RESULT_JAMMED  = 3, /* commanded/sensed state disagreement (e.g. door open while locking) */
    ACTUATOR_RESULT_REJECTED = 4, /* command failed ESP32-side validation, never attempted */
} actuator_result_t;

/* ---- MSG_DOOR_STATUS --------------------------------------------------- */
typedef struct msg_door_status {
    uint8_t door_state;     /* lock_door_state_t */
} msg_door_status_t;

/* ---- MSG_EVENT ----------------------------------------------------------- */
typedef struct msg_event {
    uint8_t  event_type;    /* event_type_t */
    uint32_t timestamp;     /* seconds since boot (or epoch on nRF9160) */
    uint32_t metadata;      /* event-specific (request_id, error code, ...) */
} msg_event_t;

/* ---- MSG_CONFIGURATION ---------------------------------------------------- */
typedef struct msg_configuration {
    uint8_t  key;           /* mcu_config_key_t */
    uint32_t value;
} msg_configuration_t;

typedef enum mcu_config_key {
    CFG_AUTH_MAX_ATTEMPTS       = 1,
    CFG_LOCKOUT_DURATION_MS     = 2,
    CFG_SESSION_TIMEOUT_MS      = 3,
    CFG_ACTUATOR_TIMEOUT_MS     = 4,
    CFG_HEARTBEAT_PERIOD_MS     = 5,
    CFG_TELEMETRY_BATCH_PERIOD_S = 6,
} mcu_config_key_t;

/* ---- MSG_NACK -------------------------------------------------------------- */
typedef struct msg_nack {
    uint8_t  reason;         /* mcu_nack_reason_t */
    uint16_t rejected_seq;
} msg_nack_t;

/* ---- MSG_ACK ----------------------------------------------------------------- */
typedef struct msg_ack {
    uint16_t acked_seq;
} msg_ack_t;

/* ---- MSG_HEARTBEAT -------------------------------------------------------------- */
typedef struct msg_heartbeat {
    uint32_t uptime_seconds;
    uint8_t  free_resource_percent; /* generic headroom indicator (heap/queue) */
} msg_heartbeat_t;

/* ---- MSG_ERROR ------------------------------------------------------------------ */
typedef struct msg_error {
    uint8_t  error_code;     /* maps to mcu_status_t (negated to fit uint8) */
    uint32_t context;
} msg_error_t;

/* ---- MSG_FIRMWARE_INFO ------------------------------------------------------------ */
typedef struct msg_firmware_info {
    uint8_t major, minor, patch;
    uint32_t build_id;
} msg_firmware_info_t;

/* ---- MSG_OTA_STATUS ------------------------------------------------------------------ */
typedef struct msg_ota_status {
    uint8_t  state;         /* ota_state_t */
    uint8_t  progress_percent;
    uint8_t  last_error;    /* ota_error_t */
} msg_ota_status_t;

/* ---- MSG_TELEMETRY (batched, nRF9160 uplink; count-prefixed array of samples) ------- */
#define MCU_TELEMETRY_MAX_SAMPLES 8u
typedef struct telemetry_sample {
    uint32_t timestamp;
    uint8_t  sample_type;   /* reuses event_type_t / device metric ids */
    int32_t  value;
} telemetry_sample_t;

typedef struct msg_telemetry {
    uint8_t             count;
    telemetry_sample_t  samples[MCU_TELEMETRY_MAX_SAMPLES];
} msg_telemetry_t;

/* ---- MSG_ALERT ------------------------------------------------------------------------ */
typedef struct msg_alert {
    uint8_t  event_type;
    uint8_t  priority;      /* mcu_priority_t */
    uint32_t timestamp;
} msg_alert_t;

typedef enum mcu_priority {
    PRIORITY_LOW = 0,
    PRIORITY_MEDIUM = 1,
    PRIORITY_HIGH = 2,
} mcu_priority_t;

/* ---- MSG_TIME_SYNC ---------------------------------------------------------------------- */
typedef struct msg_time_sync {
    uint32_t epoch_seconds;
} msg_time_sync_t;

/* ------------------------------------------------------------------------
 * Pack/unpack helpers: encode struct <-> mcu_frame_t.payload bytes.
 * Little-endian, no padding. Each returns the encoded length or a
 * negative mcu_status_t on invalid input.
 * ------------------------------------------------------------------------ */
int mcu_pack_hello(const msg_hello_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_hello(const uint8_t *in, size_t len, msg_hello_t *out);

int mcu_pack_device_status(const msg_device_status_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_device_status(const uint8_t *in, size_t len, msg_device_status_t *out);

int mcu_pack_auth_request(const msg_auth_request_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_auth_request(const uint8_t *in, size_t len, msg_auth_request_t *out);

int mcu_pack_auth_response(const msg_auth_response_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_auth_response(const uint8_t *in, size_t len, msg_auth_response_t *out);

int mcu_pack_lock_command(const msg_lock_command_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_lock_command(const uint8_t *in, size_t len, msg_lock_command_t *out);

int mcu_pack_lock_status(const msg_lock_status_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_lock_status(const uint8_t *in, size_t len, msg_lock_status_t *out);

int mcu_pack_door_status(const msg_door_status_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_door_status(const uint8_t *in, size_t len, msg_door_status_t *out);

int mcu_pack_event(const msg_event_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_event(const uint8_t *in, size_t len, msg_event_t *out);

int mcu_pack_configuration(const msg_configuration_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_configuration(const uint8_t *in, size_t len, msg_configuration_t *out);

int mcu_pack_nack(const msg_nack_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_nack(const uint8_t *in, size_t len, msg_nack_t *out);

int mcu_pack_ack(const msg_ack_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_ack(const uint8_t *in, size_t len, msg_ack_t *out);

int mcu_pack_heartbeat(const msg_heartbeat_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_heartbeat(const uint8_t *in, size_t len, msg_heartbeat_t *out);

int mcu_pack_error(const msg_error_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_error(const uint8_t *in, size_t len, msg_error_t *out);

int mcu_pack_firmware_info(const msg_firmware_info_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_firmware_info(const uint8_t *in, size_t len, msg_firmware_info_t *out);

int mcu_pack_ota_status(const msg_ota_status_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_ota_status(const uint8_t *in, size_t len, msg_ota_status_t *out);

int mcu_pack_telemetry(const msg_telemetry_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_telemetry(const uint8_t *in, size_t len, msg_telemetry_t *out);

int mcu_pack_alert(const msg_alert_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_alert(const uint8_t *in, size_t len, msg_alert_t *out);

int mcu_pack_time_sync(const msg_time_sync_t *msg, uint8_t *out, size_t cap);
int mcu_unpack_time_sync(const uint8_t *in, size_t len, msg_time_sync_t *out);

#ifdef __cplusplus
}
#endif

#endif /* MCU_MESSAGES_H */
