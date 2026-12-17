/*
 * Define the locations of all the FDC registers (their bits are in fdc_reg.h)
 */

#ifndef __FDC_A2560K_H
#define __FDC_A2560K_H

#define FDC_BASE    ((volatile unsigned char *)0xFEC023F0)
#define FDC_DOR     ((volatile unsigned char *)0xFEC023F2) /* Read/Write - Digital Output Register */

#define FDC_MSR     ((volatile unsigned char *)0xFEC023F4) /* Read - Main Status Register */

#define FDC_DSR     ((volatile unsigned char *)0xFEC023F4) /* Write - Data Select Register */

#define FDC_DATA    ((volatile unsigned char *)0xFEC023F5) /* Read/Write - Data - FIFO */

#define FDC_RSV     ((volatile unsigned char *)0xFEC023F6) /* Reserved */

#define FDC_DIR     ((volatile unsigned char *)0xFEC023F7) /* Read - Digital Input Register */

#define FDC_CCR     ((volatile unsigned char *)0xFEC023F7) /* Write - Configuration Control Register */

#endif
