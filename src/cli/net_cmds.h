/**
 * @file net_cmds.h
 *
 * The network commands (2.1.0): NET, NSLOOKUP, and SET NET / GET NET, which the SET and GET
 * commands pass on here. Each is a cli_cmd_handler (cli.h): it gets the channel to print on and
 * the command line, and returns 0 or a negative error.
 */

#ifndef __NET_CMDS_H
#define __NET_CMDS_H

/* cmd_net - NET [ON|OFF|TCP|ARP|DNS|LOG [CLEAR]]: the network's state and settings, start or stop
 * it, FELINC's lists, the network log */
extern short cmd_net(short channel, int argc, const char * argv[]);

/* net_cmd_set - SET NET <name> <value>: DHCP ON|OFF, IP / MASK / GATEWAY a.b.c.d, MAC
 * xx:xx:xx:xx:xx:xx (used at the next NET ON) */
extern short net_cmd_set(short channel, int argc, const char * argv[]);

/* net_cmd_get - GET NET [<name>]: all network settings, or one */
extern short net_cmd_get(short channel, int argc, const char * argv[]);

/* cmd_nslookup - NSLOOKUP <name>: look up a name's address through DNS (the network must be on) */
extern short cmd_nslookup(short channel, int argc, const char * argv[]);

#endif
