/**
 * @file clipboard.h
 *
 * The clipboard (2.2.0): one piece of text that Ctrl+C (copy) and Ctrl+X (cut) put there and
 * Ctrl+V (paste) takes from there. The command line and VI share it, and programs reach it with
 * sys_clip_set and sys_clip_get, so text copied in one place can be pasted in another.
 *
 * The text is kept in the MCP's own memory (malloc), at most CLIP_MAX bytes. It stays until the
 * next copy or the next start: a program that ends leaves it as it is.
 */

#ifndef __CLIPBOARD_H
#define __CLIPBOARD_H

#define CLIP_MAX    32768L      /* the most the clipboard holds, in bytes */

/*
 * clip_set - put text on the clipboard, in place of what was there
 * Input:  text = the text (any bytes; it need not end in a 0)
 *         length = how many bytes (0 empties the clipboard)
 * Output: 0; ERR_BAD_ARGUMENT for a length below 0 or above CLIP_MAX, or for no text with a
 *         length; ERR_OUT_OF_MEMORY when the MCP has no room (the clipboard is then empty)
 */
extern short clip_set(const char * text, long length);

/*
 * clip_get - copy the clipboard's text into a buffer
 * Input:  buffer = where the text goes, followed by a 0 (may be 0 when size is 0)
 *         size = the buffer's size: at most size - 1 bytes of text are copied
 * Output: the length of the whole text on the clipboard, also when it did not all fit (so
 *         clip_get(0, 0) asks for the length); ERR_BAD_ARGUMENT for a size below 0
 */
extern long clip_get(char * buffer, long size);

/*
 * clip_text - the clipboard's text, for the MCP's own editors (the command line, VI), which read
 * it without a copy
 * Input:  length = where the length goes
 * Output: the text (not followed by a 0), or 0 when the clipboard is empty
 */
extern const char * clip_text(long * length);

#endif
