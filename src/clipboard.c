/**
 * @file clipboard.c
 *
 * The clipboard (2.2.0): see clipboard.h.
 */

#include <stdlib.h>
#include <string.h>

#include "errors.h"
#include "clipboard.h"

static char * clip_data = 0;        /* the text, or 0 when the clipboard is empty */
static long clip_length = 0;        /* its length */

short clip_set(const char * text, long length) {
    char * copy = 0;

    if ((length < 0) || (length > CLIP_MAX) || ((length > 0) && (text == 0))) {
        return ERR_BAD_ARGUMENT;
    }

    /* The old text is freed first, so its room can be used for the new one; but text may be the
     * clipboard's own text (clip_text), so then it is copied before the old block goes */
    if ((clip_data != 0) && ((text < clip_data) || (text >= clip_data + clip_length))) {
        free(clip_data);
        clip_data = 0;
    }
    if (length > 0) {
        copy = (char *)malloc((size_t)length);
        if (copy != 0) {
            memcpy(copy, text, (size_t)length);
        }
    }
    if (clip_data != 0) {
        free(clip_data);
    }
    clip_data = copy;
    clip_length = (copy != 0) ? length : 0;

    return ((length > 0) && (copy == 0)) ? ERR_OUT_OF_MEMORY : 0;
}

long clip_get(char * buffer, long size) {
    long n = clip_length;

    if (size < 0) {
        return ERR_BAD_ARGUMENT;
    }
    if ((buffer != 0) && (size > 0)) {
        if (n > size - 1) {
            n = size - 1;
        }
        if (n > 0) {
            memcpy(buffer, clip_data, (size_t)n);
        }
        buffer[n] = 0;
    }
    return clip_length;
}

const char * clip_text(long * length) {
    *length = clip_length;
    return clip_data;
}
