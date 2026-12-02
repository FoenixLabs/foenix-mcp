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

#if ( MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X)
/*
 * ind_state_color - the colour of a drive LED for a state (three bits: red 4, green 2, blue 1)
 * Input:  state = IND_OFF, IND_ON or IND_ERROR
 * Output: the colour: green-ish for on (per machine), red for error, 0 for off
 */
short ind_state_color(short state) {
    switch (state) {
        case IND_ON:
            /* Green for on */
#if MODEL == MODEL_FOENIX_A2560K
            return 0x02;
#elif MODEL == MODEL_FOENIX_GENX
            return 0x05;
#elif MODEL == MODEL_FOENIX_A2560X
            return 0x06;
#else
            return 0x03;
#endif
        case IND_ERROR:
            /* Red for error */
            return 0x04;

        default:
            /* Anything else is off */
            return 0;
    }
}

/*
 * ind_set_power - the power LED: dark green for on (per machine), red for error, off
 * Input:  state = IND_OFF, IND_ON or IND_ERROR
 * Output: none
 */
void ind_set_power(short state) {
    switch (state) {
        case IND_ON:
            /* Dark green for on */
#if MODEL == MODEL_FOENIX_A2560K
            *RGB_LED = 0x00004000;
#elif MODEL == MODEL_FOENIX_GENX
            *RGB_LED = 0x0000DD00;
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
 * A2560K's keyboard, through GAVIN on the GenX / A2560X, none elsewhere
 * Input:  state = IND_OFF, IND_ON or IND_ERROR
 * Output: none
 */
#if MODEL == MODEL_FOENIX_A2560K
void ind_set_fdc(short state) {
    kbd_a2560k_set_fdc_led(ind_state_color(state));
}

void ind_set_sdc(short state) {
    kbd_a2560k_set_sdc_led(ind_state_color(state));
}

void ind_set_hdc(short state) {
    kbd_a2560k_set_hdc_led(ind_state_color(state));
}
#elif MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
void ind_set_fdc(short state) {
    genx_set_fdc_led(ind_state_color(state));
}

void ind_set_sdc(short state) {
    genx_set_sdc_led(ind_state_color(state));
}

void ind_set_hdc(short state) {
    genx_set_hdc_led(ind_state_color(state));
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
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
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
