/**
 * @file sid.c
 *
 * The SID chips: see sid.h.
 */

#include "log_level.h"
#ifndef DEFAULT_LOG_LEVEL
    #define DEFAULT_LOG_LEVEL LOG_TRACE
#endif

#include "features.h"
#include "sys_general.h"
#include "snd/sid.h"
#include "sound_reg.h"
#include "dev/rtc.h"

/*
 * sid_get_base - return the base address of the given SID chip
 * Input:  sid = number of the SID to initialize (0 = Gideon mono, 1 = Gideon Left, 2 = Gideon
 *         Right, 3 = External Left, 4 = External Right)
 * Output: address of the first SID register, 0 if the SID number is not valid
 */
volatile unsigned char * sid_get_base(short sid) {
    switch (sid) {
        case 0:
            return SID_INT_N_V1_FREQ_LO;
#if MODEL == MODEL_FOENIX_A2560U || MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
        case 1:
            return SID_INT_L_V1_FREQ_LO;
        case 2:
            return SID_INT_R_V1_FREQ_LO;
#endif
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
        case 3:
            return SID_EXT_L_V1_FREQ_LO;
        case 4:
            return SID_EXT_R_V1_FREQ_LO;
#endif
        default:
            return 0;
    }
}

void sid_init(short sid) {
    volatile unsigned char *sid_base = sid_get_base(sid);
    if (sid_base) {
        int offset;
        for (offset = 0; offset < 32; offset++) { // 32 is the number of register of a SID
            sid_base[offset] = 0;
        }
    }
}

void sid_init_all() {
    int sid;
#if HAS_EXTERNAL_SIDS
    #define N_EXT_SIDS 2
#else
    #define N_EXT_SIDS 0
#endif
    for (sid = 0; sid <= 2+N_EXT_SIDS; sid++) {
        sid_init(sid);
    }

}

/* The registers of a SID, from its base (sid_get_base): voice v (0 - 2) at 7 x v */
#define SID_VOICE(v)        (7 * (v))
#define SID_FREQ_LO         0
#define SID_FREQ_HI         1
#define SID_CTRL            4
#define SID_ATCK_DECY       5
#define SID_SSTN_RLSE       6
#define SID_MODE_VOL        0x18

/* sid_wait - wait a number of jiffies */
static void sid_wait(long count) {
    long jiffies = rtc_get_jiffies() + count;
    while (jiffies > rtc_get_jiffies());
}

/*
 * sid_test_pair - play a chord on a left / right pair of SIDs, then fade it out
 * Input:  left, right = the base addresses of the two SIDs (sid_get_base)
 * Output: none
 *
 * 2.2.0: one test for both pairs; sid_test_internal and sid_test_external were the same code for
 * different registers. It also released voice 2 twice and voice 3 never: the last release is
 * voice 3 now.
 */
static void sid_test_pair(volatile unsigned char * left, volatile unsigned char * right) {
    /* Each voice's note (frequency low, high): F-3, then two more */
    static const unsigned char notes[3][2] = { { 96, 22 }, { 49, 8 }, { 135, 33 } };
    static const long note_waits[3] = { 3, 3, 25 };     /* jiffies after starting each voice */
    static const long release_waits[3] = { 3, 3, 10 };  /* jiffies after releasing each voice */
    short v;
    unsigned char i;

    if ((left == 0) || (right == 0)) {
        return;                                         /* this machine does not have them */
    }

    for (v = 0; v < 3; v++) {
        left[SID_VOICE(v) + SID_ATCK_DECY] = 0x29;      /* attack 2, decay 9 */
        right[SID_VOICE(v) + SID_ATCK_DECY] = 0x29;
        left[SID_VOICE(v) + SID_SSTN_RLSE] = 0x1F;      /* sustain 1, release 15 */
        right[SID_VOICE(v) + SID_SSTN_RLSE] = 0x1F;
    }
    left[SID_MODE_VOL] = 0x0F;
    right[SID_MODE_VOL] = 0x0F;

    /* Start the voices one by one (triangle wave, gate on) */
    for (v = 0; v < 3; v++) {
        left[SID_VOICE(v) + SID_FREQ_LO] = notes[v][0];
        left[SID_VOICE(v) + SID_FREQ_HI] = notes[v][1];
        right[SID_VOICE(v) + SID_FREQ_LO] = notes[v][0];
        right[SID_VOICE(v) + SID_FREQ_HI] = notes[v][1];
        left[SID_VOICE(v) + SID_CTRL] = 0x11;
        right[SID_VOICE(v) + SID_CTRL] = 0x11;
        sid_wait(note_waits[v]);
    }

    /* Release them one by one (gate off) */
    for (v = 0; v < 3; v++) {
        left[SID_VOICE(v) + SID_CTRL] = 0x10;
        right[SID_VOICE(v) + SID_CTRL] = 0x10;
        sid_wait(release_waits[v]);
    }

    for (i = 0; i < 16; i++) {
        left[SID_MODE_VOL] = 15 - i;
        right[SID_MODE_VOL] = 15 - i;
    }
    left[SID_MODE_VOL] = 0;
    right[SID_MODE_VOL] = 0;
}

void sid_test_internal() {
    sid_test_pair(sid_get_base(1), sid_get_base(2));
}

#if HAS_EXTERNAL_SIDS
void sid_test_external() {
    sid_test_pair(sid_get_base(3), sid_get_base(4));
}
#endif /* HAS_EXTERNAL_SIDS */
