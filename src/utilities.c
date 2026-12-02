/**
 * @file utilities.c
 *
 * Small helpers: see utilities.h.
 */

#include <ctype.h>
#include <string.h>
#include "utilities.h"

char * mcp_strtok_r(char * source, const char * delimiter, char ** saveptr) {
    char * x = *saveptr;
    char * y;

    /* Skip over leading delimiters */
    for (x = *saveptr; *x && (*x == delimiter[0]); x++) {

    }

    /* If we reached the end of the string, return NULL */
    if (*x == 0) {
        return 0;
    }

    for (y = x; *y && (*y != delimiter[0]); y++) {

    }

    /* If we reached the end of the string, return x */
    if (*y == 0) {
        *saveptr = y;
        return x;
    }

    /* Otherwise, make that position in the source string NULL, and return x */
    *y = 0;
    *saveptr = y + 1;
    return x;
}

short strcicmp(char const *str1, char const *str2) {
    for (;; str1++, str2++) {
        short diff = tolower((unsigned char)*str1) - tolower((unsigned char)*str2);
        if (diff != 0 || !*str1) {
            return diff;
        }
    }
}

void strtrimnl(char * text) {
    char * x;
    for (x = text; *x; x++) {
        if ((*x == '\r') || (*x == '\n')) {
            *x = 0;
            return;
        }
    }
}

/* path_file_name - see utilities.h */
const char * path_file_name(const char * path) {
    const char * slash = strrchr(path, '/');
    return (slash != 0) ? slash + 1 : path;
}
