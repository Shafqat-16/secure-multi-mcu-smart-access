#include "ring_buffer.h"

void ring_buffer_init(ring_buffer_t *rb, uint8_t *storage, size_t capacity)
{
    rb->storage = storage;
    rb->capacity = capacity;
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

void ring_buffer_clear(ring_buffer_t *rb)
{
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

size_t ring_buffer_capacity(const ring_buffer_t *rb) { return rb->capacity; }
size_t ring_buffer_count(const ring_buffer_t *rb) { return rb->count; }
size_t ring_buffer_free_space(const ring_buffer_t *rb) { return rb->capacity - rb->count; }
bool ring_buffer_is_empty(const ring_buffer_t *rb) { return rb->count == 0; }
bool ring_buffer_is_full(const ring_buffer_t *rb) { return rb->count == rb->capacity; }

mcu_status_t ring_buffer_push(ring_buffer_t *rb, const uint8_t *data, size_t len)
{
    if (rb == NULL || data == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (len > ring_buffer_free_space(rb)) {
        return MCU_ERR_BUFFER_OVERFLOW;
    }
    for (size_t i = 0; i < len; i++) {
        rb->storage[rb->head] = data[i];
        rb->head = (rb->head + 1) % rb->capacity;
    }
    rb->count += len;
    return MCU_OK;
}

mcu_status_t ring_buffer_pop(ring_buffer_t *rb, uint8_t *out, size_t len, size_t *out_read)
{
    if (rb == NULL || out == NULL || out_read == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    size_t to_read = (len < rb->count) ? len : rb->count;
    for (size_t i = 0; i < to_read; i++) {
        out[i] = rb->storage[rb->tail];
        rb->tail = (rb->tail + 1) % rb->capacity;
    }
    rb->count -= to_read;
    *out_read = to_read;
    return MCU_OK;
}

mcu_status_t ring_buffer_peek(const ring_buffer_t *rb, uint8_t *out, size_t len, size_t *out_read)
{
    if (rb == NULL || out == NULL || out_read == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    size_t to_read = (len < rb->count) ? len : rb->count;
    size_t idx = rb->tail;
    for (size_t i = 0; i < to_read; i++) {
        out[i] = rb->storage[idx];
        idx = (idx + 1) % rb->capacity;
    }
    *out_read = to_read;
    return MCU_OK;
}

size_t ring_buffer_discard(ring_buffer_t *rb, size_t len)
{
    size_t to_discard = (len < rb->count) ? len : rb->count;
    rb->tail = (rb->tail + to_discard) % rb->capacity;
    rb->count -= to_discard;
    return to_discard;
}
