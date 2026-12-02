/**
 * @file ring_buffer.c
 *
 * Ring buffers of words: see ring_buffer.h.
 */

#include "ring_buffer.h"

void rb_word_init(p_word_ring r) {
    r->head = 0;
    r->tail = 0;
}

unsigned short rb_word_full(p_word_ring r) {
    return(r->head + 1 == r->tail);
}

unsigned short rb_word_empty(p_word_ring r) {
    return(r->head == r->tail);
}

void rb_word_put(p_word_ring r, unsigned short data) {
    if (!rb_word_full(r)) {
        r->buffer[r->head++] = data;
        if (r->head >= MAX_BUFFER_SIZE) {
            r->head = 0;
        }
    }
}

unsigned short rb_word_get(p_word_ring r) {
    if (!rb_word_empty(r)) {
        unsigned short data = r->buffer[r->tail++];
        if (r->tail >= MAX_BUFFER_SIZE) {
            r->tail = 0;
        }

        return data;
    } else {
        return 0;
    }
}
