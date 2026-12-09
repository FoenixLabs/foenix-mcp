/**
 * @file net.h
 *
 * 2.1.0: the network in the MCP. FELINC (the TCP/IP stack) runs inside the MCP; this part keeps
 * its settings (SET NET ...), starts and stops it (NET ON / NET OFF) and keeps the network log.
 *
 * FELINC never prints to the screen by itself: it can run while a program owns the screen.
 * Messages it gives in the background go to the network log (NET LOG); output the user asks for
 * at the command line goes to that command's screen.
 */

#ifndef __NET_H
#define __NET_H

#include <stdint.h>

/* The network settings (SET NET <name> <value>) */
#define NET_SET_DHCP        0       /* ON or OFF */
#define NET_SET_IP          1       /* our address, a.b.c.d */
#define NET_SET_MASK        2       /* subnet mask, a.b.c.d */
#define NET_SET_GATEWAY     3       /* gateway, a.b.c.d */
#define NET_SET_MAC         4       /* our MAC address, xx:xx:xx:xx:xx:xx */
#define NET_SET_HOSTNAME    5       /* 2.2.0: the name in our DHCP messages (FELINC 0.14); default: the machine */
#define NET_SET_COUNT       6

#define NET_VALUE_MAX       64      /* longest value: a host name of 63 characters + 0 */

/*
 * net_hostname_init - 2.2.0: make the machine's name (as in the banner, made fit for DHCP: "A2560K25",
 * "A2560X-CUBE") the network's host name, and hand it to FELINC. Call it at start-up, before anything
 * can start the network (mcp.init, a program). A machine that shows up as "FELINC" (FELINC's own
 * default) in a router's list is then not running the MCP's network, or the MCP has a fault.
 * Input:  none
 * Output: none
 */
extern void net_hostname_init(void);

/*
 * net_setting_index - find a network setting by name (DHCP, IP, MASK, GATEWAY, MAC, HOSTNAME; any case)
 * Input:  name = the name
 * Output: NET_SET_DHCP ... NET_SET_HOSTNAME, or -1 for an unknown name
 */
extern short net_setting_index(const char * name);

/*
 * net_setting_name - the name of a network setting, as SET NET and GET NET use it
 * Input:  index = NET_SET_DHCP ... NET_SET_HOSTNAME
 * Output: the name
 */
extern const char * net_setting_name(short index);

/*
 * net_setting_set - change a network setting. The value is checked; "" (or DEFAULT) makes it
 * the default again. A change is used at the next NET ON
 * Input:  index = NET_SET_DHCP ... NET_SET_HOSTNAME
 *         value = the new value
 * Output: 0, or ERR_BAD_ARGUMENT if the value is not valid for this setting
 */
extern short net_setting_set(short index, const char * value);

/*
 * net_setting_get - the value of a network setting
 * Input:  index = NET_SET_DHCP ... NET_SET_HOSTNAME
 * Output: the value; "" means the default (FELINC's own)
 */
extern const char * net_setting_get(short index);

/** The state of the network */
#define NET_STATE_OFF       0       /* not started (or stopped with NET OFF) */
#define NET_STATE_ON        1       /* FELINC runs */

/*
 * net_start - start the network with the current settings (NET ON)
 * Input:  channel = where to print what happens (the console of the NET ON command)
 * Output: 0 if the network runs, or a negative error
 */
extern short net_start(short channel);

/*
 * net_stop - stop the network (NET OFF)
 * Input:  channel = where to print what happens
 * Output: none
 */
extern void net_stop(short channel);

/*
 * net_poll - let the network do its work (received frames, timers, DHCP). Call it often while
 * the network is on; it does nothing when the network is off. Stops the network after an error
 * inside FELINC
 * Input:  none
 * Output: none
 */
extern void net_poll(void);

/*
 * net_lock - take / give back the lock around work inside FELINC (FELINC is not reentrant; the
 * background tick skips its turn while the lock is taken). Used by net.c and net_sys.c
 * Input:  none
 * Output: none
 */
extern void net_lock(void);
extern void net_unlock(void);

/*
 * net_tick - the network's turn in the background: called by the RTC interrupt every 15 ms.
 * Polls FELINC when nobody else is inside it
 * Input:  none
 * Output: the character for the top bar: ' ' off, 0xFA no address yet, 0x12 on with an address,
 *         0x13 stopped after an error
 */
extern char net_tick(void);

/* What net_print_status shows */
#define NET_LIST_STATUS     0       /* address, MAC and FELINC's counters */
#define NET_LIST_TCP        1       /* TCP connections */
#define NET_LIST_ARP        2       /* the ARP table */
#define NET_LIST_DNS        3       /* the DNS cache */

/*
 * net_print_status - show the network's address and one of FELINC's lists (only while the
 * network is on)
 * Input:  channel = the screen of the NET command that asks for it
 *         list = NET_LIST_STATUS, NET_LIST_TCP, NET_LIST_ARP or NET_LIST_DNS
 * Output: none
 */
extern void net_print_status(short channel, short list);

/*
 * net_resolve - look up a name through DNS and print its address (the NSLOOKUP command). Waits
 * up to 10 s
 * Input:  channel = where to print
 *         name = the name, like "gitlab.com"
 * Output: 0 if found, a negative error if not (or the network is off)
 */
extern short net_resolve(short channel, const char * name);

/*
 * net_print_ip - print an IPv4 address as a.b.c.d
 * Input:  channel = where to print
 *         ip = the address (a in the top byte)
 * Output: none
 */
extern void net_print_ip(short channel, uint32_t ip);

/*
 * net_state - the state of the network
 * Input:  none
 * Output: NET_STATE_OFF or NET_STATE_ON
 */
extern short net_state(void);

/*
 * net_log - add a line to the network log, with the time in front. Never prints to the screen.
 * Also the output hook for FELINC's background messages
 * Input:  text = the message; a newline at its end is not needed (one is added)
 * Output: none
 */
extern void net_log(const char * text);

/*
 * net_log_print - print the network log, oldest line first
 * Input:  channel = where to print
 * Output: none
 */
extern void net_log_print(short channel);

/*
 * net_log_clear - empty the network log
 * Input:  none
 * Output: none
 */
extern void net_log_clear(void);

#endif
