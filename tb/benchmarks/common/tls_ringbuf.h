#ifndef RV32_BENCH_TLS_RINGBUF_H
#define RV32_BENCH_TLS_RINGBUF_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint8_t *data;
    size_t cap;
    size_t head;
    size_t tail;
    size_t count;
} tls_ringbuf_t;

static inline void tls_ringbuf_init(tls_ringbuf_t *rb, uint8_t *storage, size_t cap)
{
    rb->data = storage;
    rb->cap = cap;
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

static inline void tls_ringbuf_reset(tls_ringbuf_t *rb)
{
    rb->head = 0;
    rb->tail = 0;
    rb->count = 0;
}

static inline size_t tls_ringbuf_write(tls_ringbuf_t *rb, const uint8_t *buf, size_t len)
{
    if (len == 0 || rb->count >= rb->cap) {
        return 0;
    }
    size_t avail = rb->cap - rb->count;
    size_t n = len < avail ? len : avail;
    size_t contiguous = rb->cap - rb->tail;
    size_t first = n < contiguous ? n : contiguous;
    memcpy(rb->data + rb->tail, buf, first);
    if (first == contiguous) {
        size_t wrapped = n - first;
        if (wrapped != 0) {
            memcpy(rb->data, buf + first, wrapped);
        }
        rb->tail = wrapped;
    } else {
        rb->tail += first;
    }
    rb->count += n;
    return n;
}

static inline size_t tls_ringbuf_read(tls_ringbuf_t *rb, uint8_t *buf, size_t len)
{
    if (len == 0 || rb->count == 0) {
        return 0;
    }
    size_t n = len < rb->count ? len : rb->count;
    size_t contiguous = rb->cap - rb->head;
    size_t first = n < contiguous ? n : contiguous;
    memcpy(buf, rb->data + rb->head, first);
    if (first == contiguous) {
        size_t wrapped = n - first;
        if (wrapped != 0) {
            memcpy(buf + first, rb->data, wrapped);
        }
        rb->head = wrapped;
    } else {
        rb->head += first;
    }
    rb->count -= n;
    return n;
}

#endif /* RV32_BENCH_TLS_RINGBUF_H */
