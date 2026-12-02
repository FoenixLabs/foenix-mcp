/**
 * @file sound_cmds.h
 *
 * The sound and MIDI tests of the TEST command (TEST PSG, TEST SID, ...). Each is a
 * cli_cmd_handler (cli.h): it gets the channel to print on and the command line (argv[0] is the
 * test's name), and returns 0 or a negative error.
 */

#ifndef __SOUND_CMDS_H
#define __SOUND_CMDS_H

/* psg_test - TEST PSG [EXT|INTL|INTR|INTS]: play notes on the PSG: the external chip, or the
 * FPGA's left, right or both */
extern short psg_test(short channel, int argc, const char * argv[]);

/* sid_test - TEST SID [EXT|INT]: play a sound on the SID chips */
extern short sid_test(short channel, int argc, const char * argv[]);

/* opl3_test - TEST OPL3 <delay>: play a sound on the OPL3, with an optional pause between bytes */
extern short opl3_test(short channel, int argc, const char * argv[]);

/* opm_test - TEST OPM [EXT|INT]: play a sound on the OPM */
extern short opm_test(short channel, int argc, const char * argv[]);

/* opn_test - TEST OPN [EXT|INT]: play a sound on the OPN2 */
extern short opn_test(short channel, int argc, const char * argv[]);

/* midi_tx_test - TEST MIDITX: send a note to a MIDI keyboard */
extern short midi_tx_test(short channel, int argc, const char * argv[]);

/* midi_rx_test - TEST MIDIRX: show what arrives on the MIDI input */
extern short midi_rx_test(short channel, int argc, const char * argv[]);

/* midi_loop_test - TEST MIDILOOP: a loopback test (MIDI out cabled to MIDI in) */
extern short midi_loop_test(short channel, int argc, const char * argv[]);

#endif
