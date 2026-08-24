#include "mcu_sequence.h"

void mcu_sequence_reset(mcu_sequence_tracker_t *tracker)
{
    tracker->initialized = false;
    tracker->highest_seen = 0;
    tracker->window_bitmap = 0;
}

mcu_seq_result_t mcu_sequence_validate(mcu_sequence_tracker_t *tracker, uint16_t seq)
{
    if (!tracker->initialized) {
        tracker->initialized = true;
        tracker->highest_seen = seq;
        tracker->window_bitmap = 1u; /* bit 0 == highest_seen itself */
        return MCU_SEQ_ACCEPT_NEW;
    }

    /* Signed 16-bit delta correctly handles wrap-around: e.g.
     * highest_seen = 65535, seq = 0 => delta = +1 (newer). */
    int16_t delta = (int16_t)(seq - tracker->highest_seen);

    if (delta > 0) {
        uint32_t shift = (uint32_t)delta;
        tracker->window_bitmap = (shift >= 64u) ? 0u : (tracker->window_bitmap << shift);
        tracker->window_bitmap |= 1u;
        tracker->highest_seen = seq;
        return MCU_SEQ_ACCEPT_NEW;
    }

    if (delta == 0) {
        return MCU_SEQ_REJECT_DUPLICATE;
    }

    /* delta < 0: packet is behind the current high-water mark. */
    uint32_t offset = (uint32_t)(-delta);
    if (offset >= MCU_SEQ_WINDOW_SIZE) {
        return MCU_SEQ_REJECT_TOO_OLD;
    }

    uint64_t bit = (uint64_t)1u << offset;
    if (tracker->window_bitmap & bit) {
        return MCU_SEQ_REJECT_DUPLICATE;
    }
    tracker->window_bitmap |= bit;
    return MCU_SEQ_ACCEPT_NEW;
}

void mcu_sequence_generator_init(mcu_sequence_generator_t *gen, uint16_t start)
{
    gen->next_seq = start;
}

uint16_t mcu_sequence_generator_next(mcu_sequence_generator_t *gen)
{
    uint16_t value = gen->next_seq;
    gen->next_seq = (uint16_t)(gen->next_seq + 1u); /* wraps naturally at 65535 -> 0 */
    return value;
}
