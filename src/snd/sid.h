/**
 * @file sid.h
 *
 * The SID chips: the FPGA's (Gideon) SIDs and external ones.
 */

#ifndef __SID_H
#define __SID_H

/*
 * sid_init - reset all SID registers on the given SID chip
 * Input:  sid = number of the SID to initialize (0 = Gideon mono, 1 = Gideon Left, 2 = Gideon
 *         Right, 3 = External Left, 4 = External Right)
 * Output: none
 */
extern void sid_init(short sid);

/*
 * sid_init_all - initialize all the SID chips
 * Input:  none
 * Output: none
 */
extern void sid_init_all();

/*
 * sid_test_internal - test the internal SID implementation
 * Input:  none
 * Output: none
 */
extern void sid_test_internal();

#if HAS_EXTERNAL_SIDS
/*
 * sid_test_external - test the external SID implementation
 * Input:  none
 * Output: none
 */
extern void sid_test_external();
#endif

#endif
