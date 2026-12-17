/**
 * @file indicators.c
 *
 * The indicator LEDs: see indicators.h.
 */

#include "gabe_reg.h"
#include "indicators.h"
#include "sys_general.h"

#if MODEL == MODEL_FOENIX_A2560K
#include "dev/kbd_a2560k.h"
#endif

#if ( MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X)
/* LED colours: three bits, red 4, green 2, blue 1 (the same bit order on the A2560X, untested there) */
#define IND_RED             0x04

/* The colours per drive LED (indexed by IND_SDC, IND_HDC, IND_FDC): reading, writing. Red is kept for
   errors. The SD card keeps the green it always had. */
static const unsigned char ind_colors[4][2] = {
    { 0x00, 0x00 },                 /* IND_POWER: not a drive (ind_set_power) */
    { 0x02, 0x03 },                 /* IND_SDC: green, cyan */
    { 0x06, 0x07 },                 /* IND_HDC: yellow, white */
    { 0x01, 0x05 }                  /* IND_FDC: blue, magenta */
};

/* Did the last access fail? Then the LED stays red until the next access. The A2560K's keyboard
   has one working drive LED (bits 6-8 of GABE_MO_LEDS; the floppy and SD card bits light nothing on
   the K25): every drive shows on it in its own colour, so there is one failure flag for all. */
#if MODEL == MODEL_FOENIX_A2560K
#define IND_FAIL_INDEX(n)   0
#else
#define IND_FAIL_INDEX(n)   (n)
#endif
static unsigned char ind_failed[4];

/*
 * ind_drive_color - the colour of a drive LED for a state, remembering a failed access
 * Input:  ind_number = IND_SDC, IND_HDC or IND_FDC
 *         state = IND_OFF, IND_ON, IND_WRITE or IND_ERROR
 * Output: the colour: reading or writing colour, red after an error (also when switched off), else 0
 */
static short ind_drive_color(short ind_number, short state) {
    if (state == IND_ERROR) {
        ind_failed[IND_FAIL_INDEX(ind_number)] = 1;
    } else if (state != IND_OFF) {
        ind_failed[IND_FAIL_INDEX(ind_number)] = 0;     /* a new access: the old error no longer counts */
    }

    if (ind_failed[IND_FAIL_INDEX(ind_number)]) {
        return IND_RED;
    }

    switch (state) {
        case IND_ON:
            return ind_colors[ind_number][0];

        case IND_WRITE:
            return ind_colors[ind_number][1];

        default:
            return 0;
    }
}

/*
 * ind_set_power - the power LED: dark green for on (per machine), red for error, off
 * Input:  state = IND_OFF, IND_ON or IND_ERROR (IND_WRITE is for the drive LEDs: here it means off)
 * Output: none
 */
void ind_set_power(short state) {
    switch (state) {
        case IND_ON:
            /* Dark green for on */
#if MODEL == MODEL_FOENIX_A2560K
            *RGB_LED = 0x00004000;
#elif MODEL == MODEL_FOENIX_A2560X
            *RGB_LED = 0x00D42E00;
#else
            *RGB_LED = 0x00004020;
#endif
            break;

        case IND_ERROR:
            /* Red for error */
            *RGB_LED = 0x00FF0000;
            break;

        default:
            /* Anything else is off */
            *RGB_LED = 0;
            break;
    }
}

#endif

/*
 * ind_set_fdc, ind_set_sdc, ind_set_hdc - the floppy, SD card and hard drive LEDs: on the
 * A2560K all three show on the keyboard's one drive LED (its own colour per drive), through GAVIN
 * on the GenX / A2560X (an LED per drive), none elsewhere
 * Input:  state = IND_OFF, IND_ON, IND_WRITE or IND_ERROR
 * Output: none
 */
#if MODEL == MODEL_FOENIX_A2560K
void ind_set_fdc(short state) {
    kbd_a2560k_set_hdc_led(ind_drive_color(IND_FDC, state));
}

void ind_set_sdc(short state) {
    kbd_a2560k_set_hdc_led(ind_drive_color(IND_SDC, state));
}

void ind_set_hdc(short state) {
    kbd_a2560k_set_hdc_led(ind_drive_color(IND_HDC, state));
}
#elif MODEL == MODEL_FOENIX_A2560X
void ind_set_fdc(short state) {
    genx_set_fdc_led(ind_drive_color(IND_FDC, state));
}

void ind_set_sdc(short state) {
    genx_set_sdc_led(ind_drive_color(IND_SDC, state));
}

void ind_set_hdc(short state) {
    genx_set_hdc_led(ind_drive_color(IND_HDC, state));
}
#else
void ind_set_fdc(short state) {

}

void ind_set_sdc(short state) {

}

void ind_set_hdc(short state) {

}
#endif

void ind_set(short ind_number, short state) {
    switch (ind_number) {
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_A2560X
        case IND_POWER:
            ind_set_power(state);
            break;

        case IND_FDC:
            ind_set_fdc(state);
            break;
#endif
        case IND_SDC:
            ind_set_sdc(state);
            break;

        case IND_HDC:
            ind_set_hdc(state);
            break;

        default:
            break;
    }
}

void ind_init() {
    ind_set(IND_POWER, IND_ON);
    ind_set(IND_FDC, IND_OFF);
    ind_set(IND_SDC, IND_OFF);
    ind_set(IND_HDC, IND_OFF);
}
