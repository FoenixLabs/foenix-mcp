/**
 * @file simpleio.c
 *
 * Small printing helpers: see simpleio.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif


#include <ctype.h>
#include <string.h>
#include <stdio.h>
#include "log.h"
#include "syscalls.h"
#include "simpleio.h"
#include "dev/txt_screen.h"

void print_c(short channel, char c) {
    txt_put(channel, c);
}

void print(short channel, const char * message) {
    TRACE1("print(%d,..)", channel);

    short ret = sys_chan_write(channel, (const unsigned char *)message, strlen(message));
    if (ret < 0)
        ERROR1("Error while printing: %d", ret);
}

void print_box(short channel, const char * message) {
    const char * x;
    char c;
    for (x = message; *x; x++) {
        switch (*x) {
            case 0x1B:
                // ESC... print this and the next character
                sys_chan_write_b(channel, 0x1B);
                if (*(x+1) == '[') {
                    sys_chan_write_b(channel, '[');
                    x++;
                }
                break;

            case '{':
                // Upper-left angle
                c = 0xDA;
                break;

            case '}':
                // Upper-right angle
                c = 0xBF;
                break;

            case '[':
                // Lower-left angle
                c = 0xC0;
                break;

            case ']':
                // Lower-right angle
                c = 0xD9;
                break;

            case '-':
                // Horizontal
                c = 0xC4;
                break;

            case '|':
                // Vertical
                c = 0xB3;
                break;

            case '!':
                // T down
                c = 0xC2;
                break;

            case '@':
                // T up
                c = 0xC1;
                break;

            case '>':
                // T right
                c = 0xC3;
                break;

            case '<':
                // T left
                c = 0xB4;
                break;

            case '#':
                // Cross
                c = 0xC5;
                break;

            case '*':
                // Block
                c = 0xDB;
                break;

            default:
                c = *x;
                break;
        }

        sys_chan_write_b(channel, c);
    }
}

const unsigned char hex_digits[] = "0123456789ABCDEF";

void print_hex_8(short channel, unsigned short x) {
    short digit;
    char number[3];

    digit = (x & 0xf0) >> 4;
    number[0] = hex_digits[digit];

    digit = (x & 0x0f);
    number[1] = hex_digits[digit];

    number[2] = 0;

    print(channel, number);
}

void print_hex_16(short channel, unsigned short x) {
    short digit;
    char number[5];

    digit = (x >> 12) & 0x000f;
    number[0] = hex_digits[digit];

    digit = (x >> 8) & 0x000f;
    number[1] = hex_digits[digit];

    digit = (x >> 4) & 0x000f;
    number[2] = hex_digits[digit];

    digit = x & 0x000f;
    number[3] = hex_digits[digit];

    number[4] = 0;

    print(channel, number);
}

void print_hex_32(short channel, unsigned long n) {
    char number[9];
    short digit;
    short i;

    for (i = 0; i < 8; i++) {
        number[7 - i] = hex_digits[n & 0x0f];
        n = n >> 4;
    }
    number[8] = 0;

    print(channel, number);
}

unsigned short bcd_to_i(unsigned char bcd) {
    short tens = (bcd >> 4) & 0x0f;
    short ones = bcd & 0x0f;

    if ((ones > 9) || (tens > 9)) {
        /* Byte was not in BCD... just return a 0 */
        return 0;
    } else {
        return tens * 10 + ones;
    }
}

unsigned char i_to_bcd(unsigned short n) {
    if (n > 99) {
        /* Input was out of range... just return 0 */
        return 0;

    } else {
        unsigned short tens = n / 10;
        unsigned short ones = n - (tens * 10);

        return tens << 4 | ones;
    }
}

void dump_buffer(short channel, const unsigned char * buffer, short size, short labels) {
    char line[100];             /* one line: label, 16 bytes in hex, the same 16 as text */
    char * p;
    short i, j, n;
    unsigned char c;

    /* 2.0.34: printed on the channel with print(); it used printf, which does not reach the screen,
     * so DUMP showed nothing. One line per 16 bytes, the label first: the offset or the address
     * of the line's first byte (it showed the buffer's address + 1 on every line).
     */
    for (i = 0; i < size; i += 16) {
        p = line;
        if (labels == 1) {
            sprintf(p, "%04X:", (unsigned short)i);
        } else if (labels == 2) {
            sprintf(p, "%08lX:", (unsigned long)(buffer + i));
        } else {
            *p = 0;
        }
        p += strlen(p);

        n = size - i;
        if (n > 16) {
            n = 16;
        }

        /* The bytes in hex, with an extra space after the eighth */
        for (j = 0; j < 16; j++) {
            if (j % 8 == 0) {
                *p++ = ' ';
            }
            if (j < n) {
                sprintf(p, "%02X", buffer[i + j]);
                p += 2;
            } else {
                *p++ = ' ';
                *p++ = ' ';
            }
        }

        /* The same bytes as text: '.' for what cannot be printed */
        *p++ = ' ';
        *p++ = ' ';
        for (j = 0; j < n; j++) {
            c = buffer[i + j];
            *p++ = isgraph(c) ? c : '.';
        }
        *p++ = '\n';
        *p = 0;

        print(channel, line);
    }
}

void str_upcase(const char * src, char * dst) {
    int i;
    for (i = 0; i < strlen(src); i++) {
        dst[i] = toupper(src[i]);
    }
    dst[strlen(src)] = 0;
}
