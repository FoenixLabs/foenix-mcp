/**
 * @file superio.c
 *
 * The SuperIO chip's start-up: see superio.h.
 */

#include "features.h"
#include "superio.h"

#if HAS_SUPERIO

 void superio_init(void) {


     *GP10_REG = 0x01;
    *GP11_REG = 0x01;
    *GP12_REG = 0x01;
    *GP13_REG = 0x01;
    *GP14_REG = 0x05;
    *GP15_REG = 0x05;
    *GP16_REG = 0x05;
    *GP17_REG = 0x05;

    *GP20_REG = 0x00;
    *GP24_REG = 0x01;
    *GP25_REG = 0x05;
    *GP26_REG = 0x84;

    *GP30_REG = 0x01;
    *GP31_REG = 0x01;
    *GP32_REG = 0x01;
    *GP33_REG = 0x04; // FAN1 GPIO Config
    *GP34_REG = 0x01;
    *GP35_REG = 0x01;
    *GP36_REG = 0x01;
    *GP37_REG = 0x01;

    *GP42_REG = 0x01;
    *GP43_REG = 0x01;

    *GP50_REG = 0x05;
    *GP51_REG = 0x05;
    *GP52_REG = 0x05;
    *GP53_REG = 0x04;
    *GP54_REG = 0x05;
    *GP55_REG = 0x04;
    *GP56_REG = 0x05;
    *GP57_REG = 0x04;

    *GP60_REG = 0x84;
    *GP61_REG = 0x84;

    *GP1_REG = 0x00;
    *GP2_REG = 0x01;
    *GP3_REG = 0x00;
    *GP4_REG = 0x00;
    *GP5_REG = 0x00;
    *GP6_REG = 0x00;

    *LED1_REG = 0x01;
    *LED2_REG = 0x02;

    *FAN1_REG = 0xE0;       /* fan on ($80 starts it; the other bits set its PWM speed) */
    *FAN_CTRL_REG = 0x01;
 }

void configure_zones(void) {
    // First step is to get into the Configuration Mode
    *CONFIG_0x2E_REG = 0x55;    // $55 to the index port: configuration mode

    // Setting Up Device 0 - Floppy
    // {8'h06,16'h03F0,8'h00};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x00;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x03;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0xF0;
    // INT
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x06;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

    // Setting Up Device 3 - Parallel Port
    // {8'h07,16'h0378,8'h03};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x03;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x03;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0x78;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x07;
    // Parallel Mode
    *CONFIG_0x2E_REG = 0xF0;
    *CONFIG_0x2F_REG = 0x3A;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

    // Setting Up Device 4 - Serial Port 1
    // {8'h04,16'h03F8,8'h04};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x04;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x03;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0xF8;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x04;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

     // Setting Up Device 5 - Serial Port 2
    // {8'h03,16'h02F8,8'h05};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x05;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x02;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0xF8;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x03;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

     // Setting Up Device 7 - Keyboard
    // {8'h01, 16'h0060,8'h07};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x07;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x00;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0x60;
    // INT0 (Keyboard)
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x01;
    // INT1 (mouse)
    *CONFIG_0x2E_REG = 0x72;
    *CONFIG_0x2F_REG = 0x02;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

      // Setting Up Device 9 - Game Port
    // {8'h00, 16'h0200,8'h09};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x09;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x02;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0x00;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x00;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

      // Setting Up Device 10 - PME (Power Management)
    // {8'h00, 16'h0100,8'h0A};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x0A;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x01;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0x00;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x00;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

    // Setting Up Device 11 - PME (Power Management)
    // {8'h05,16'h0330,8'h0B};
    // LD
    *CONFIG_0x2E_REG = 0x07;
    *CONFIG_0x2F_REG = 0x0B;
    // BA_H (Base address)
    *CONFIG_0x2E_REG = 0x60;
    *CONFIG_0x2F_REG = 0x03;
    // BA_L
    *CONFIG_0x2E_REG = 0x61;
    *CONFIG_0x2F_REG = 0x30;
    // INT0
    *CONFIG_0x2E_REG = 0x70;
    *CONFIG_0x2F_REG = 0x05;
    // Enable the Zone
    *CONFIG_0x2E_REG = 0x30;
    *CONFIG_0x2F_REG = 0x01;

    // Supplemental Settings
     // Power On Device
    *CONFIG_0x2E_REG = 0x22;
    *CONFIG_0x2F_REG = 0xFF;
    // We are done with config.
    *CONFIG_0x2E_REG = 0xAA;    // $AA: leave configuration mode

    *GP60_REG = 0x84;           // as the FPGA did when it configured the chip
    *LED1_REG = 0x01;
 }

void UnReset_LPC( ) {
  unsigned int i;
  *GABE_CTRL_LPC = *GABE_CTRL_LPC | 0x100;     /* LPC_RSTn = 1: running */
  for (i = 0; i< 1000; i++);

  *GABE_CTRL_LPC = *GABE_CTRL_LPC & 0xFEFF;    /* LPC_RSTn = 0: reset */
  for (i = 0; i< 400000; i++);
  *GABE_CTRL_LPC = *GABE_CTRL_LPC | 0x100;     /* running again */
  for (i = 0; i< 2000000; i++);                /* give the chip time before it is configured */
}

#endif
