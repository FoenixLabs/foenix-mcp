/**
 * @file syscalls.c
 *
 * The system call functions: each one passes its arguments to the kernel with syscall
 * (TRAP #15). What each call does is described in syscalls.h.
 */

#include "syscalls.h"
#include "interrupt.h"
#include "dev/channel.h"
#include "dev/block.h"
#include "dev/rtc.h"

/***
 *** Core system calls
 ***/

void sys_exit(short result) {
    syscall(KFN_EXIT, result);
}

void sys_int_enable_all() {
    syscall(KFN_INT_ENABLE_ALL);
}

void sys_int_disable_all() {
    syscall(KFN_INT_DISABLE_ALL);
}

void sys_int_disable(unsigned short n) {
    syscall(KFN_INT_DISABLE, n);
}

void sys_int_enable(unsigned short n) {
    syscall(KFN_INT_ENABLE, n);
}

void sys_get_info(p_sys_info info) {
    syscall(KFN_SYS_GET_INFO, info);
}

p_int_handler sys_int_register(unsigned short n, p_int_handler handler) {
    return (p_int_handler)syscall(KFN_INT_REGISTER, n, handler);
}

short sys_int_pending(unsigned short n) {
    return syscall(KFN_INT_PENDING, n);
}

void sys_int_clear(unsigned short n) {
    syscall(KFN_INT_CLEAR, n);
}

/***
 *** Channel system calls
 ***/

short sys_chan_read_b(short channel) {
    return syscall(KFN_CHAN_READ_B, channel);
}

short sys_chan_read(short channel, unsigned char * buffer, short size) {
    return syscall(KFN_CHAN_READ, channel, buffer, size);
}

short sys_chan_readline(short channel, unsigned char * buffer, short size) {
    return syscall(KFN_CHAN_READ_LINE, channel, buffer, size);
}


short sys_chan_write_b(short channel, unsigned char b) {
    return syscall(KFN_CHAN_WRITE_B, channel, b);
}

short sys_chan_write(short channel, const unsigned char * buffer, short size) {
    return syscall(KFN_CHAN_WRITE, channel, buffer, size);
}

short sys_chan_status(short channel) {
    return syscall(KFN_CHAN_STATUS, channel);
}

short sys_chan_flush(short channel) {
    return syscall(KFN_CHAN_FLUSH, channel);
}

short sys_chan_seek(short channel, long position, short base) {
    return syscall(KFN_CHAN_SEEK, channel, position, base);
}

short sys_chan_ioctrl(short channel, short command, uint8_t * buffer, short size) {
    return syscall(KFN_CHAN_IOCTRL, channel, command, buffer, size);
}

short sys_chan_open(short dev, const uint8_t * path, short mode) {
    return syscall(KFN_CHAN_OPEN, dev, path, mode);
}

short sys_chan_close(short chan) {
    return syscall(KFN_CHAN_CLOSE, chan);
}

short sys_chan_swap(short channel1, short channel2) {
    return syscall(KFN_CHAN_SWAP, channel1, channel2);
}

short sys_chan_device(short channel) {
    return syscall(KFN_CHAN_DEVICE, channel);
}

void sys_text_setsizes(short chan) {
    syscall(KFN_TEXT_SETSIZES, chan);
}

/***
 *** Block device system calls
 ***/

short sys_bdev_register(p_dev_block device) {
    return syscall(KFN_BDEV_REGISTER, device);
}

short sys_bdev_read(short dev, long lba, unsigned char * buffer, short size) {
    return syscall(KFN_BDEV_GETBLOCK, dev, lba, buffer, size);
}

short sys_bdev_write(short dev, long lba, const unsigned char * buffer, short size) {
    return syscall(KFN_BDEV_PUTBLOCK, dev, lba, buffer, size);
}

short sys_bdev_status(short dev) {
    return syscall(KFN_BDEV_STATUS, dev);
}

short sys_bdev_flush(short dev) {
    return syscall(KFN_BDEV_FLUSH, dev);
}

short sys_bdev_ioctrl(short dev, short command, unsigned char * buffer, short size) {
    return syscall(KFN_BDEV_IOCTRL, dev, command, buffer, size);
}

/***
 *** File system calls
 ***/

short sys_fsys_open(const char * path, short mode) {
    return (short)syscall(KFN_OPEN, path, mode);
}

short sys_fsys_close(short fd) {
    return (short)syscall(KFN_CLOSE, fd);
}

short sys_fsys_opendir(const char * path) {
    return (short)syscall(KFN_OPENDIR, path);
}

short sys_fsys_closedir(short dir) {
    return (short)syscall(KFN_CLOSEDIR, dir);
}

short sys_fsys_readdir(short dir, p_file_info file) {
    return (short)syscall(KFN_READDIR, dir, file);
}

short sys_fsys_findfirst(const char * path, const char * pattern, p_file_info file) {
    return (short)syscall(KFN_FINDFIRST, path, pattern, file);
}

short sys_fsys_findnext(short dir, p_file_info file) {
    return (short)syscall(KFN_FINDNEXT, dir, file);
}

short sys_fsys_get_label(const char * path, char * label) {
    return (short)syscall(KFN_GET_LABEL, path, label);
}

short sys_fsys_set_label(short drive, const char * label) {
    return (short)syscall(KFN_SET_LABEL, drive, label);
}

short sys_fsys_mkdir(const char * path) {
    return (short)syscall(KFN_MKDIR, path);
}

short sys_fsys_delete(const char * path) {
    return (short)syscall(KFN_DELETE, path);
}

short sys_fsys_rename(const char * old_path, const char * new_path) {
    return (short)syscall(KFN_RENAME, old_path, new_path);
}

short sys_fsys_set_cwd(const char * path) {
    return (short)syscall(KFN_SET_CWD, path);
}

short sys_fsys_get_cwd(char * path, short size) {
    return (short)syscall(KFN_GET_CWD, path, size);
}

short sys_fsys_load(const char * path, long destination, long * start) {
    return (short)syscall(KFN_LOAD, path, destination, start);
}

short sys_fsys_register_loader(const char * extension, p_file_loader loader) {
    return (short)syscall(KFN_LOAD_REGISTER, extension, loader);
}

short sys_fsys_stat(const char * path, p_file_info file) {
    return (short)syscall(KFN_STAT, path, file);
}

unsigned long sys_mem_get_ramtop() {
    return (unsigned long)syscall(KFN_MEM_GET_RAMTOP);
}

unsigned long sys_mem_reserve(unsigned long bytes) {
    return (unsigned long)syscall(KFN_MEM_RESERVE, bytes);   /* an address: was cut to a short */
}

unsigned long sys_mem_alloc(unsigned long size, unsigned short flags) {
    return (unsigned long)syscall(KFN_MEM_ALLOC, size, flags);
}

short sys_mem_free(unsigned long address) {
    return (short)syscall(KFN_MEM_FREE, address);
}

short sys_mem_info(p_mem_info info) {
    return (short)syscall(KFN_MEM_INFO, info);
}

short sys_clip_set(const char * text, long length) {
    return (short)syscall(KFN_CLIP_SET, text, length);
}

long sys_clip_get(char * buffer, long size) {
    return syscall(KFN_CLIP_GET, buffer, size);
}

/***
 *** Miscellaneous
 ***/

long sys_time_jiffies() {
    return syscall(KFN_TIME_JIFFIES);
}

void sys_time_setrtc(p_time time) {
    syscall(KFN_TIME_SETRTC, time);
}

void sys_rtc_set_time(p_time time) {
    sys_time_setrtc(time);
}

void sys_time_getrtc(p_time time) {
    syscall(KFN_TIME_GETRTC, time);
}

void sys_rtc_get_time(p_time time) {
    sys_time_getrtc(time);
}

unsigned short sys_kbd_scancode() {
    return syscall(KFN_KBD_SCANCODE);
}

const char * sys_err_message(short err_number) {
    return (const char *)syscall(KFN_ERR_MESSAGE, (short)err_number);
}

short sys_kbd_layout(const char * tables) {
    return syscall(KFN_KBD_LAYOUT, tables);
}

short sys_proc_run(const char * path, int argc, char * argv[]) {
    return syscall(KFN_RUN, path, argc, argv);
}

short sys_var_set(const char *name, const char *value) {
    return syscall(KFN_VAR_SET, name, value);
}

const char * sys_var_get(const char *name) {
    return (const char *)syscall(KFN_VAR_GET, name);
}

/***
 *** Text screen calls
 ***/

const p_txt_capabilities sys_txt_get_capabilities(short screen) {
    return (const p_txt_capabilities)syscall(KFN_TXT_GET_CAPS, screen);
}

short sys_txt_set_mode(short screen, short mode) {
    return syscall(KFN_TXT_SET_MODE, screen, mode);
}

void sys_txt_set_xy(short screen, short x, short y) {
    syscall(KFN_TXT_SET_XY, screen, x, y);
}

void sys_txt_get_xy(short screen, p_point position) {
    syscall(KFN_TXT_GET_XY, screen, position);
}

short sys_txt_get_region(short screen, p_rect region) {
    return syscall(KFN_TXT_GET_REGION, screen, region);
}

short sys_txt_set_region(short screen, p_rect region) {
    return syscall(KFN_TXT_SET_REGION, screen, region);
}

void sys_txt_set_color(short screen, unsigned char foreground, unsigned char background) {
    syscall(KFN_TXT_SET_COLOR, screen, foreground, background);
}

void sys_txt_get_color(short screen, unsigned char * foreground, unsigned char * background) {
    syscall(KFN_TXT_GET_COLOR, screen, foreground, background);
}

void sys_txt_set_cursor_visible(short screen, short is_visible) {
    syscall(KFN_TXT_SET_CURSOR_VIS, screen, is_visible);
}


short sys_txt_set_font(short screen, short width, short height, unsigned char * data) {
    return syscall(KFN_TXT_SET_FONT, screen, width, height, data);
}

void sys_txt_get_sizes(short screen, p_extent text_size, p_extent pixel_size) {
    syscall(KFN_TXT_GET_SIZES, screen, text_size, pixel_size);
}

short sys_txt_topbar(short screen, const char * text) {
    return (short)syscall(KFN_TXT_TOPBAR, screen, text);
}

void sys_txt_set_border(short screen, short width, short height) {
    syscall(KFN_TXT_SET_BORDER, screen, width, height);
}

void sys_txt_set_border_color(short screen, unsigned char red, unsigned char green, unsigned char blue) {
    syscall(KFN_TXT_SET_BORDERCOLOR, screen, red, green, blue);
}
