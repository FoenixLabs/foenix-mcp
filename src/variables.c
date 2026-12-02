/**
 * @file variables.c
 *
 * System variables: see variables.h.
 */

#include <stdlib.h>
#include <string.h>

#include "errors.h"
#include "log.h"
#include "utilities.h"
#include "variables.h"

/* A variable (the variables are a list) */

typedef struct s_var_entry {
    char * name;
    char * value;
    struct s_var_entry * next;
} t_var_entry, *p_var_entry;

/* The first variable of the list */
static p_var_entry var_first_entry = 0;

void var_init() {
    var_first_entry = 0;
}

/*
 * var_find - the variable with this name (not case sensitive)
 * Input:  name = the name
 * Output: its entry, or 0 if there is none
 */
p_var_entry var_find(const char * name) {
    TRACE("var_find");
    p_var_entry entry = var_first_entry;

    while (entry) {
        if (strcicmp(name, entry->name) == 0) {
            // If found, return it...
            return entry;

        } else {
            // Otherwise, try the next entry
            entry = entry->next;
        }
    }

    return 0;
}

/*
 * var_set_value - give a variable a new value: a copy of the text (0 counts as "")
 * Input:  entry = the variable; value = the text
 * Output: 0, or ERR_OUT_OF_MEMORY
 */
short var_set_value(p_var_entry entry, const char * value) {
    TRACE("var_set_value");

    if (entry->value) {
        // Return the old value, if there is one
        free(entry->value);
        entry->value = 0;           /* 2.2.0: not left pointing at freed memory if malloc fails */
    }

    if (value != 0) {
        /* 2.2.0: + 1 for the closing 0 (strcpy writes it; one byte too few overwrote the next
           heap block's bookkeeping) */
        entry->value = malloc(strlen(value) + 1);
        if (entry->value == 0) {
            return ERR_OUT_OF_MEMORY;
        }
        strcpy(entry->value, value);

    } else {
        entry->value = malloc(1);
        if (entry->value == 0) {
            return ERR_OUT_OF_MEMORY;
        }
        entry->value[0] = 0;
    }

    return 0;
}

short var_set(const char *name, const char *value) {
    TRACE("var_set");

    p_var_entry entry = var_find(name);
    short result = 0;

    if (entry) {
        // Try to set the value
        return var_set_value(entry, value);

    } else {
        // Not found... make a new entry
        entry = (p_var_entry)malloc(sizeof(t_var_entry));
        if (entry == 0) {
            return ERR_OUT_OF_MEMORY;
        }
        entry->value = 0;
        entry->name = 0;

        // Make a copy of the name (2.2.0: + 1 for the closing 0)
        entry->name = malloc(strlen(name) + 1);
        if (entry->name == 0) {
            free(entry);                /* 2.2.0: was left behind */
            return ERR_OUT_OF_MEMORY;
        }
        strcpy(entry->name, name);

        // try to set the value
        result = var_set_value(entry, value);
        if (result) {
            free(entry->name);          /* 2.2.0: the entry is not in the list: give it back */
            free(entry);
            return result;
        }

        // Add the entry to the linked list
        entry->next = var_first_entry;
        var_first_entry = entry;

        // Return success
        return 0;
    }
}

const char * var_get(const char *name) {
    TRACE("var_get");
    p_var_entry entry = var_find(name);
    if (entry) {
        return entry->value;
    } else {
        return 0;
    }
}
