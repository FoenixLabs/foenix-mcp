/**
 * @file ring_buffer.h
 *
 * A ring buffer of 16-bit words (the keyboard drivers' scan code and character queues): one
 * side puts words in (an interrupt), the other takes them out.
 */

#ifndef __RING_BUFFER_H
#define __RING_BUFFER_H

#include "types.h"

#define MAX_BUFFER_SIZE 128     /* Words a buffer can hold (one place stays free) */

/* A ring buffer of words: head is where the next word goes in, tail where the next comes out */
typedef struct s_word_ring {
    unsigned short buffer[MAX_BUFFER_SIZE];
    unsigned short head;
    unsigned short tail;
} t_word_ring, *p_word_ring;

/*
 * rb_word_init - empty a ring buffer
 * Input:  r = the buffer
 * Output: none
 */
extern void rb_word_init(p_word_ring r);

/*
 * rb_word_full - is the buffer full?
 * Input:  r = the buffer
 * Output: non-zero or 0
 */
extern unsigned short rb_word_full(p_word_ring r);

/*
 * rb_word_empty - is the buffer empty?
 * Input:  r = the buffer
 * Output: non-zero or 0
 */
extern unsigned short rb_word_empty(p_word_ring r);

/*
 * rb_word_put - add a word (lost when the buffer is full)
 * Input:  r = the buffer; data = the word
 * Output: none
 */
extern void rb_word_put(p_word_ring r, unsigned short data);

/*
 * rb_word_get - take the oldest word out
 * Input:  r = the buffer
 * Output: the word, or 0 if the buffer is empty
 */
extern unsigned short rb_word_get(p_word_ring r);

#endif
