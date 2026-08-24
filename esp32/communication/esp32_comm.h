/**
 * @file esp32_comm.h
 * @brief ESP32 side of the UART link to the nRF52840, built on top of
 *        common/include/mcu_link.h (retry/backoff/ACK/NACK/dedup) rather
 *        than re-implementing reliability logic.
 *
 * This module owns:
 *   - Routing inbound MSG_ACK/MSG_NACK to the link's retry engine.
 *   - Routing inbound MSG_LOCK_COMMAND/MSG_UNLOCK_COMMAND through
 *     command_validator.h before ever touching the lock state machine,
 *     and replying with MSG_ACK or MSG_NACK(+reason) accordingly.
 *   - Emitting MSG_LOCK_STATUS / MSG_DOOR_STATUS / MSG_HEARTBEAT.
 *   - Turning a link retry-budget exhaustion (mcu_link_tick() returning
 *     MCU_ERR_RETRY_EXHAUSTED) into LOCK_EVT_COMM_TIMEOUT for the lock
 *     state machine, which -- per its documented safety invariant --
 *     never lets a dead uplink cause an implicit unlock.
 *
 * Byte-stream framing/resync against the UART wire and the actual
 * uart_read_bytes()/uart_write_bytes() calls are the platform driver's
 * job (see platform/main/app_main.c's CommunicationTask doc comment);
 * this module only deals in already-extracted candidate frames, exactly
 * like mcu_link itself.
 */
#ifndef ESP32_COMM_H
#define ESP32_COMM_H

#include "mcu_types.h"
#include "mcu_link.h"
#include "lock_sm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct esp32_comm {
    mcu_link_t *link;    /**< Not owned. */
    lock_sm_t  *lock_sm; /**< Not owned. */
} esp32_comm_t;

mcu_status_t esp32_comm_init(esp32_comm_t *comm, mcu_link_t *link, lock_sm_t *sm);

/**
 * @brief Handle one already frame/sequence-validated frame, i.e. the
 *        `out_frame` produced by a successful mcu_link_receive() call.
 */
mcu_status_t esp32_comm_handle_frame(esp32_comm_t *comm, uint32_t now_ms, const mcu_frame_t *frame);

/**
 * @brief Must be called periodically. Drives mcu_link_tick(); on retry
 *        exhaustion, feeds LOCK_EVT_COMM_TIMEOUT into the lock state
 *        machine.
 */
mcu_status_t esp32_comm_tick(esp32_comm_t *comm, uint32_t now_ms);

/** Send the current lock state (state/reason/request_id) reliably (ACK expected). */
mcu_status_t esp32_comm_send_lock_status(esp32_comm_t *comm, uint32_t now_ms);

/** Send the current door position, best-effort (no ACK required). */
mcu_status_t esp32_comm_send_door_status(esp32_comm_t *comm, uint32_t now_ms);

/** Send a liveness heartbeat, best-effort (no ACK required). */
mcu_status_t esp32_comm_send_heartbeat(esp32_comm_t *comm, uint32_t now_ms, uint32_t uptime_seconds,
                                        uint8_t free_resource_percent);

#ifdef __cplusplus
}
#endif

#endif /* ESP32_COMM_H */
