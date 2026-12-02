/**
 * @file variables.h
 *
 * System variables: names with a text value (the SHELL setting, and sys_var_set / sys_var_get for
 * programs), kept in a list in the MCP's memory. Names are not case sensitive.
 */

#ifndef __VARIABLES_H
#define __VARIABLES_H

/*
 * var_init - start with no variables (at boot)
 * Input:  none
 * Output: none
 */
extern void var_init();

/*
 * var_set - set a variable, making it if it does not exist (sys_var_set)
 * Input:  name = the variable
 *         value = its value (copied; 0 counts as "")
 * Output: 0, or ERR_OUT_OF_MEMORY
 */
extern short var_set(const char *name, const char *value);

/*
 * var_get - a variable's value (sys_var_get)
 * Input:  name = the variable
 * Output: its value, or 0 if there is no such variable
 */
extern const char * var_get(const char *name);

#endif
