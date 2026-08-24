/**
 * @file ring_buffer.h
 * @brief Generic fixed-capacity, statically-allocated byte ring buffer.
 *
 * Used as the building block for UART RX/TX buffering and for the event
 * log. No dynamic allocation; capacity is fixed at construction time by
 * the caller-supplied backing array, making worst-case RAM usage
 * analyzable at compile time (see docs/memory_architecture.md).
 *
 * Not interrupt-safe by itself -- callers that push from an ISR and pop
 * from task context must add their own critical section, consistent with
 * the target RTOS (documented per platform in rtos/README).
 */
#ifndef RING_BUFFER_H
#define RING_BUFFER_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ring_buffer {
    uint8_t *storage;
    size_t   capacity;
    size_t   head;   /* next write index */
    size_t   tail;   /* next read index */
    size_t   count;  /* number of valid bytes currently stored */
} ring_buffer_t;

/** Initialize a ring buffer over caller-owned storage of `capacity` bytes. */
void ring_buffer_init(ring_buffer_t *rb, uint8_t *storage, size_t capacity);

/** Reset to empty without touching storage contents. */
void ring_buffer_clear(ring_buffer_t *rb);

size_t ring_buffer_capacity(const ring_buffer_t *rb);
size_t ring_buffer_count(const ring_buffer_t *rb);
size_t ring_buffer_free_space(const ring_buffer_t *rb);
bool   ring_buffer_is_empty(const ring_buffer_t *rb);
bool   ring_buffer_is_full(const ring_buffer_t *rb);

/**
 * @brief Push up to `len` bytes. Fails atomically (no partial write) if
 *        there is insufficient free space.
 * @return MCU_OK, or MCU_ERR_BUFFER_OVERFLOW if not enough free space.
 */
mcu_status_t ring_buffer_push(ring_buffer_t *rb, const uint8_t *data, size_t len);

/**
 * @brief Pop up to `len` bytes into `out`.
 * @param out_read  Receives the number of bytes actually popped (<= len).
 */
mcu_status_t ring_buffer_pop(ring_buffer_t *rb, uint8_t *out, size_t len, size_t *out_read);

/** Peek without consuming, same semantics as pop otherwise. */
mcu_status_t ring_buffer_peek(const ring_buffer_t *rb, uint8_t *out, size_t len, size_t *out_read);

/** Discard `len` bytes from the front (e.g. after peeking). Clamps to count. */
size_t ring_buffer_discard(ring_buffer_t *rb, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* RING_BUFFER_H */
