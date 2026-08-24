/**
 * @file mcu_sequence.h
 * @brief Replay-protection / duplicate-detection window for the 16-bit
 *        frame sequence number carried in every mcu_frame_header_t.
 *
 * Uses a sliding-window scheme (similar in spirit to IPsec anti-replay):
 * a "highest sequence seen" counter plus a bitmap of the most recent
 * MCU_SEQ_WINDOW_SIZE sequence numbers below it. This tolerates bounded
 * reordering (e.g. two frames racing on retransmit) while rejecting
 * duplicates and stale/replayed frames, and correctly handles the u16
 * wrap-around.
 */
#ifndef MCU_SEQUENCE_H
#define MCU_SEQUENCE_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MCU_SEQ_WINDOW_SIZE 32u /* bits, must be <= 64 for the bitmap type */

typedef struct mcu_sequence_tracker {
    bool     initialized;
    uint16_t highest_seen;
    uint64_t window_bitmap; /* bit N set => (highest_seen - N) already seen */
} mcu_sequence_tracker_t;

typedef enum mcu_seq_result {
    MCU_SEQ_ACCEPT_NEW = 0,   /**< New in-order or in-window packet, accept. */
    MCU_SEQ_REJECT_DUPLICATE, /**< Already seen within the window. */
    MCU_SEQ_REJECT_TOO_OLD,   /**< Older than the tracked window, reject. */
} mcu_seq_result_t;

void mcu_sequence_reset(mcu_sequence_tracker_t *tracker);

/**
 * @brief Validate and record an inbound sequence number.
 *
 * Correctly handles u16 wrap-around by comparing signed 16-bit deltas.
 * On MCU_SEQ_ACCEPT_NEW the tracker state is updated; on rejection the
 * tracker is left unchanged.
 */
mcu_seq_result_t mcu_sequence_validate(mcu_sequence_tracker_t *tracker, uint16_t seq);

/** Sequence-number generator for the transmit side: monotonically
 *  increasing per-link counter that wraps at 65535 -> 0. */
typedef struct mcu_sequence_generator {
    uint16_t next_seq;
} mcu_sequence_generator_t;

void mcu_sequence_generator_init(mcu_sequence_generator_t *gen, uint16_t start);
uint16_t mcu_sequence_generator_next(mcu_sequence_generator_t *gen);

#ifdef __cplusplus
}
#endif

#endif /* MCU_SEQUENCE_H */
