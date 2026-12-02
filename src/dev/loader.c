/**
 * @file loader.c
 *
 * The program loaders (PGZ, PGX, ELF, plus any a program registers), and finding and loading a
 * runnable file by name. See loader.h. 2.2.0: moved here from fsys.c.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "elf.h"
#include "fatfs/ff.h"
#include "log.h"
#include "syscalls.h"
#include "dev/loader.h"
#include "errors.h"
#include "fsys.h"
#include "memory.h"
#include "sys_general.h"
#include "simpleio.h"
#include "utilities.h"

#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
/* Memory the loaders must not write to (see fsys_check_load):
 *   $0000_0000 up to ___USER_STACK ($0001_0000, linker script): the vectors,
 *   the MCP's variables and the stack the MCP gives a program;
 *   the top of RAM (mem_get_ramtop) up to the end of system RAM: the MCP's own
 *   RAM (BSS, heap, supervisor stack) and whatever programs reserved with
 *   sys_mem_reserve (TSRs). VBCC adds one underscore to C names. */
extern char __USER_STACK[];
#define SYSRAM_END      0x00400000UL    /* 4 MB of system RAM (SRAM) */
#endif


#define MAX_LOADERS     10      /* Maximum number of file loaders */
#define MAX_EXT         4

static const char *const elf_cpu_desc[] = {
    "NONE","M32","SPARC","386","68K","88K","IAMCU","860","MIPS","S370",
    "MIPS_RS3_LE","UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN","PARISC","UNKNOWN",
    "VPP500","SPARC32PLUS","960","PPC","PPC64","S390","SPU","UNKNOWN",
    "UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN",
    "UNKNOWN","UNKNOWN","UNKNOWN","UNKNOWN","V800","FR20","RH32","RCE","ARM"
};


/*
 * Types
 */

typedef struct s_loader_record {
    unsigned char status;                   /* Is the loader registered or not */
    char extension[MAX_EXT];                /* The file extension for this file loader */
    p_file_loader loader;                   /* Pointer to the loader */
} t_loader_record, *p_loader_record;

static t_loader_record g_file_loader[MAX_LOADERS]; /* Array of file types the loader will understand */


/*
 * fsys_check_load - may a loader write this block of memory?
 *
 * Input:  address = the first byte the loader wants to write
 *         count   = the number of bytes
 * Output: 0 when the block is free for programs, ERR_PROTECTED_MEMORY when it
 *         overlaps memory the MCP uses (or runs past the end of the address space)
 *
 * The file formats name their own load addresses, and the loaders used to write
 * there without looking: a program linked for the wrong memory overwrote the
 * MCP's variables or stack and the machine crashed while loading. System RAM is
 * guarded, and 2.2.0: SDRAM too (blocks in use are refused, free pages are claimed
 * for the load); other memory (video RAM, I/O) stays allowed, since data files are
 * loaded there on purpose. Models without a known layout allow all of system RAM.
 */
static short fsys_check_load(unsigned long address, unsigned long count) {
#if MODEL == MODEL_FOENIX_A2560K || MODEL == MODEL_FOENIX_GENX || MODEL == MODEL_FOENIX_A2560X
    unsigned long end = address + count;        /* one past the last byte */
    unsigned long low = (unsigned long)__USER_STACK;
    unsigned long top = mem_get_ramtop();

    if (count == 0) {
        return 0;
    }
    if (end < address) {
        return ERR_PROTECTED_MEMORY;            /* wraps around: a broken header */
    }
    if (address < low || (end > top && address < SYSRAM_END)) {
        log_num(LOG_ERROR, "load refused, MCP memory at: ", address);
        return ERR_PROTECTED_MEMORY;
    }
#endif
    /* 2.2.0: in SDRAM, the load takes the free pages it writes and may not write another owner's
       block (memory.c, mem_load_check) */
    if (mem_load_check(address, count) != 0) {
        log_num(LOG_ERROR, "load refused, SDRAM in use at: ", address);
        return ERR_PROTECTED_MEMORY;
    }
    return 0;
}

/*
 * fsys_default_loader - load a file as it is, at a given address (a file with no known
 * extension, loaded with a destination)
 * Input:  chan, destination, start as for every loader (p_file_loader in loader.h)
 * Output: 0, or a negative error; *start = 0 (not a program)
 */
short fsys_default_loader(short chan, long destination, long * start) {
    short n = ERR_GENERAL;
    unsigned char * dest = (unsigned char *)destination;

    TRACE("fsys_default_loader");
    log_num(LOG_DEBUG, "Channel: ", chan);

    /* The default loader cannot be used to load executable files, so clear the start address */
    *start = 0;

    while (1) {
        /* Check a whole chunk before reading into it: the file size is not
         * known here, so a file that ends just below the MCP's memory but
         * whose last chunk would reach into it is refused too. */
        short check = fsys_check_load((unsigned long)dest, DEFAULT_CHUNK_SIZE);
        if (check != 0) {
            return check;
        }
        n = sys_chan_read(chan, dest, DEFAULT_CHUNK_SIZE);
        if (n > 0) {
            /* If we transferred some bytes, keep going */
            dest += n;
        } else {
            /* If we got back nothing or an error, stop and return */
            break;
        }
    }
    return n;
}

#define FYS_SREC_MAX_LINE_LENGTH    80   /* Assume no more than 80 characters per line */

/*
 * atoi_hex_1 - the value of one hexadecimal digit
 * Input:  hex = '0'-'9', 'A'-'F' or 'a'-'f'
 * Output: 0 - 15
 */
unsigned short atoi_hex_1(char hex) {
    if ((hex >= '0') || (hex <= '9')) {
        return hex - '0';
    } else if ((hex >= 'a') || (hex <= 'f')) {
        return hex - 'a' + 10;
    } else if ((hex >= 'A') || (hex <= 'F')) {
        return hex - 'A' + 10;
    } else {
        return 0;
    }
}

/*
 * atoi_hex - the value of two hexadecimal digits
 * Input:  hex = the two characters
 * Output: 0 - 255
 */
unsigned short atoi_hex(char * hex) {
    return (atoi_hex_1(hex[0]) << 4 | atoi_hex_1(hex[1]));
}

/*
 * fsys_pgz_loader - the loader for PGZ files, both the original 24-bit and the 32-bit format
 * Input:  chan, destination (ignored), start as for every loader (p_file_loader in loader.h)
 * Output: 0, or a negative error
 *
 * The PGZ format:
 * First byte: ASCII "Z" for 24-bit PGZ, ASCII "z" for 32-bit PGZ
 * Remaining bytes are segments of two types:
 * 1) Data segment.
 *    Each data segment starts with an address, which is either 24-bit or 32-bit long, depending on
 *    which flavor of PGZ is used. The address expressed in little-endian form and is the starting
 *    address of the destination for this data block.
 *    Immediately following the address is the size of the block, also either 24-bits or 32-bits,
 *    and also in little-endian form. This size is the number of bytes in the data segment.
 *    Immediately following the size are the data bytes (as many as were specified in the size field)
 *
 * 2) Start segment.
 *    A start segment consists of the same address and size fields as the data segment, but the size
 *    is 0. The start segment specifies the starting address of the executable. The start segment
 *    is not required unless the PGZ is intended as an executable file. If none is present, the
 *    PGZ can be loaded but not executed. There should be at most one start segment in a PGZ file,
 *    if more than one is present, only the last will be honored.
 */
short fsys_pgz_loader(short chan, long destination, long * start) {
    unsigned char * chunk = 0;
    unsigned char * dest = 0;
    long file_idx = 0;          /* Offset within the file */
    long segment_idx = 0;       /* Offset within a segment */
    long address = -1;          /* Current segment address */
    long count = -1;            /* Current segment size */
    short use_32bits = 0;       /* File format is either 24-bit or 32-bit */
    short size_idx = 0;         /* Expected offset for first byte of the size */
    short data_idx = 0;         /* Expected offset for the first byte of the data */
    short result = 0;

    TRACE("fsys_pgz_loader");

    /* Allocate the buffer we'll use for reading the file */
    chunk = malloc(DEFAULT_CHUNK_SIZE);
    if (chunk == 0) {
        result = ERR_OUT_OF_MEMORY;

    } else {
        /* We have our buffer... start reading chunks into it */
        while (result == 0) {
            /* Try to read a chunk of data */
            short n = chan_read(chan, chunk, DEFAULT_CHUNK_SIZE);
            if (n > 0) {
                int i;
                for (i = 0; i < n; i++, file_idx++) {
                    if (file_idx == 0) {
                        /* Signature byte... must be either "Z", or "z" */
                        if (chunk[i] == 'Z') {
                            /* PGZ 24-bit signature byte */
                            use_32bits = 0;
                            size_idx = 3;
                            data_idx = 6;

                        } else if (chunk[i] == 'z') {
                            /* PGZ 32-bit signature byte */
                            use_32bits = 1;
                            size_idx = 4;
                            data_idx = 8;

                        } else {
                            /* Signature byte does not match expectation */
                            result = ERR_BAD_BINARY;
                            break;
                        }

                    } else {
                        /* We're in the segments... */
                        if ((segment_idx >= 0) && (segment_idx < size_idx)) {
                            /* We're in the address bytes */
                            switch (segment_idx) {
                                case 0:
                                    address = chunk[i];
                                    count = -1;
                                    break;
                                case 1:
                                    address = address | chunk[i] << 8;
                                    break;
                                case 2:
                                    address = address | chunk[i] << 16;
                                    log_num(LOG_INFO, "PGZ 24-bit address: ", address);
                                    break;
                                case 3:
                                    address = address | chunk[i] << 24;
                                    log_num(LOG_INFO, "PGZ 32-bit address: ", address);
                                    break;
                            }

                        } else if ((segment_idx >= size_idx) && (segment_idx < data_idx)) {
                            /* We're in the size bytes */
                            switch (segment_idx - size_idx) {
                                case 0:
                                    dest = (unsigned char *)address;
                                    count = chunk[i];
                                    break;
                                case 1:
                                    count = count | chunk[i] << 8;
                                    break;
                                case 2:
                                    count = count | chunk[i] << 16;
                                    if (!use_32bits) {
                                        if (count == 0) {
                                            *start = address;
                                        }
                                        result = fsys_check_load(address, count);
                                    }
                                    log_num(LOG_INFO, "PGZ 24-bit count: ", count);
                                    break;
                                case 3:
                                    count = count | chunk[i] << 24;
                                    if (use_32bits) {
                                        if (count == 0) {
                                            *start = address;
                                        }
                                        result = fsys_check_load(address, count);
                                    }
                                    log_num(LOG_INFO, "PGZ 32-bit count: ", count);
                                    break;
                            }
                        } else {
                            /* We're in the data bytes */
                            if (segment_idx - data_idx < count) {
                                *dest++ = chunk[i];
                            }
                        }

                        if (result != 0) {
                            break;              /* segment refused: write nothing of it */
                        }

                        segment_idx++;
                        if (count >= 0) {
                            if (segment_idx >= data_idx + count) {
                                /* If we've reached the end of the segment, start the next */
                                segment_idx = 0;
                                address = -1;
                                count = -1;
                            }
                        }
                    }
                }

            } else {
                /* We've reached the end of the file */
                break;
            }
        }
    }

    if (chunk != 0) {
        free(chunk);                            /* was never freed: every load lost 1 chunk */
    }
    return result;
}

/*
 * fsys_elf_loader - the loader for ELF files: loads the program segments of a 68k ELF
 * executable where its program headers say
 * Input:  chan, destination, start as for every loader (p_file_loader in loader.h)
 * Output: 0, or a negative error (not ELF, another CPU, protected memory, ...)
 */
short fsys_elf_loader(short chan, long destination, long * start) {
    char log_buffer[100];
    size_t numBytes, highMem = 0, progIndex = 0, lowMem = ~0;
    elf32_header header;
    elf32_program_header progHeader;

    chan_seek(chan, 0, 0);
    numBytes = chan_read(chan, (uint8_t*)&header, sizeof(header));

    if (header.ident.magic[0] != 0x7F ||
        header.ident.magic[1] != 'E' ||
        header.ident.magic[2] != 'L' ||
        header.ident.magic[3] != 'F') {
            DEBUG("[!] Not an ELF file");
            return ERR_BAD_BINARY;
    }

    if (header.machine != CPU_ARCH) {
        sprintf((char*)&log_buffer, "[!] Incompatible CPU arch: expected %s, but found %s\n", (char*)elf_cpu_desc[CPU_ARCH], (char*)elf_cpu_desc[header.machine]);
        DEBUG(log_buffer);
        return ERR_BAD_BINARY;
    }

    switch (header.type) {
        case ET_REL:
            // ELF type: relocatable"
            break;
        case ET_EXEC:
            // ELF type: executable"
            break;
        case ET_DYN:
            DEBUG("[!] Cannot load ELF: loading shared objects is not supported");
            return ERR_NOT_EXECUTABLE;
        default:
            DEBUG("[!] Cannot load ELF: invalid type flag (file probably corrupted)");
            return ERR_NOT_EXECUTABLE;
    }

    while (progIndex < header.progNum) {
        chan_seek(chan, progIndex * header.progSize + header.progOffset, 0);
        numBytes = chan_read(chan, (uint8_t*)&progHeader, sizeof(progHeader));
        switch (progHeader.type) {
            case PT_NULL:
            case PT_PHDR:
            case PT_NOTE:
                break;
            case PT_DYNAMIC:
            case PT_SHLIB:
                DEBUG("[!] Dynamically linked ELFs not supported");
                return ERR_NOT_EXECUTABLE;
            case PT_LOAD:
                {
                    /* the segment takes memSize bytes (fileSize read, the rest zeroed) */
                    unsigned long size = progHeader.memSize > progHeader.fileSize ? progHeader.memSize : progHeader.fileSize;
                    short check = fsys_check_load(progHeader.physAddr, size);
                    if (check != 0) {
                        return check;
                    }
                }
                chan_seek(chan, progHeader.offset, 0);
                uint8_t * write_buffer = (uint8_t *) progHeader.physAddr;
                numBytes = chan_read(chan, write_buffer, progHeader.fileSize);
                if (progHeader.fileSize < progHeader.memSize)
                    memset((uint8_t*)progHeader.physAddr + progHeader.fileSize, 0, progHeader.memSize - progHeader.fileSize);
                if (progHeader.physAddr + progHeader.fileSize > highMem) highMem = progHeader.physAddr + progHeader.fileSize;
                if (progHeader.physAddr < lowMem) lowMem = progHeader.physAddr + progHeader.align;
                break;
            case PT_INTERP:
                DEBUG("[!] Interpreted ELFs are not supported");
                return ERR_NOT_EXECUTABLE;
        }
        progIndex++;
    }

    *start = header.entry;
    return 0;
}

/*
 * fsys_pgx_loader - the loader for PGX files: one block of code at the address in its header,
 * which is also the start address
 * Input:  chan, destination (ignored), start as for every loader (p_file_loader in loader.h)
 * Output: 0, or a negative error
 */
short fsys_pgx_loader(short chan, long destination, long * start) {
    const char signature[] = "PGX\x02";
    unsigned char * chunk = 0;
    unsigned char * dest = 0;
    long file_idx = 0;
    long address = 0;
    short result = 0;

    TRACE("fsys_pgx_loader");

    chunk = malloc(DEFAULT_CHUNK_SIZE);
    if (chunk == 0) {
        result = ERR_OUT_OF_MEMORY;

    } else {
        /* We have our buffer... start reading chunks into it */
        short n = 1;

        while (result == 0) {
            /* Try to read a chunk of data */
            n = chan_read(chan, chunk, DEFAULT_CHUNK_SIZE);
            if (n > 0) {
                short i;
                short checked = 0;      /* data part of this chunk checked yet? */

                /* Loop through all the bytes of the chunk that we read */
                for (i = 0; i < n; i++, file_idx++) {
                    if (file_idx < 4) {
                        /* Check that the first four bytes match the signature for this CPU */
                        if (chunk[i] != signature[i]) {
                            /* If signature does not match, quit */
                            result = ERR_BAD_BINARY;
                            break;
                        }

                    } else if (file_idx < 8) {
                        /* Parse the next four bytes as the target address */
                        address = (address << 8) + chunk[i];

                    } else {
                        /* Treat the remaining bytes as data */
                        if (file_idx == 8) {
                            /* For the first data byte, set our destination pointer */
                            dest = (unsigned char *)address;
                        }

                        /* The file size is not known up front: check the
                         * rest of this chunk before writing any of it */
                        if (!checked) {
                            result = fsys_check_load((unsigned long)dest, n - i);
                            if (result != 0) {
                                break;
                            }
                            checked = 1;
                        }

                        /* Store the data in the destination address */
                        *dest++ = chunk[i];
                    }
                }
            } else if (n < 0) {
                /* We got an error while reading... pass it to the caller */
                result = n;
                break;
            } else if (n == 0) {
                break;
            }
        }
    }

    /* Start address is the first byte of the data */
    *start = address;

    if (chunk != 0) {
        free(chunk);
    }
    return result;
}

/*
 * loader_exists - is there a loader for this extension?
 * Input:  extension = in upper case
 * Output: true or false
 */
static bool loader_exists(const char * extension) {
    int i;
    for (i = 0; i < MAX_LOADERS; i++) {
        if (g_file_loader[i].status) {
            if (strcmp(g_file_loader[i].extension, extension) == 0) {
                return true;
            }
        }
    }
    return false;
}

/*
 * is_batch_extension - 2.2.0: is this the extension of a batch file (.MCP)? Batch files are run by
 * the command line (cli_run_batch), not by a loader, but count as runnable files.
 *
 * Input:  extension = in upper case
 * Output: true or false
 */
static bool is_batch_extension(const char * extension) {
    return strcmp(extension, "MCP") == 0;
}

/*
 * get_app_ext - the extension of the file name in a path, in upper case
 * Input:  path = the path to the file
 * Output: true if the file name has an extension (a dot that is not its first character);
 *         extension = the extension (room for MAX_EXT characters, 0 included)
 *
 * 2.0.34: looks only at the file name (see path_file_name), and always ends the extension with a
 * 0. An extension longer than MAX_EXT - 1 characters used to be copied without its 0 (and the
 * function then fell off its end without a return value); now it gives "?", which no loader has,
 * so the load fails with "bad extension".
 */
static bool get_app_ext(const char * path, char * extension) {
    const char * name = path_file_name(path);
    const char * point = strrchr(name, '.');
    int i;

    extension[0] = 0;
    if ((point == 0) || (point == name)) {
        /* No dot, or only a leading one (".", "..", ".hidden"): no extension */
        return false;
    }

    point++;
    for (i = 0; (i < MAX_EXT - 1) && (point[i] != 0); i++) {
        extension[i] = toupper(point[i]);
    }
    extension[i] = 0;

    if (point[i] != 0) {
        /* Too long for any loader */
        extension[0] = '?';
        extension[1] = 0;
    }
    return true;
}

/*
 * fsys_load_ext - load a file with the loader for its extension (no extension and a
 * destination: as it is)
 * Input:  path = the file; extension = its extension in upper case ("" if none);
 *         destination, start as for fsys_load
 * Output: 0, or a negative error (ERR_BAD_EXTENSION: no loader for it)
 */
static short fsys_load_ext(const char * path, const char * extension, long destination, long * start) {
    int i;
    short chan = -1;
    p_file_loader loader = 0;

    TRACE("fsys_load_ext");

    log2(LOG_VERBOSE, "fsys_load_ext ext: ", extension);

    if (extension[0] == 0) {
        if (destination != 0) {
            /* If a destination was specified, just load it into memory without interpretation */
            loader = fsys_default_loader;

        } else {
            /* Couldn't find a file extension to find the correct loader */
            return ERR_BAD_EXTENSION;
        }
    }

    /* Find the loader for the file extension */
    for (i = 0; i < MAX_LOADERS; i++) {
        if (g_file_loader[i].status) {
            if (strcmp(g_file_loader[i].extension, extension) == 0) {
                /* If the extensions match, pass back the loader */
                loader = g_file_loader[i].loader;
                log2(LOG_DEBUG, "loader found: ", g_file_loader[i].extension);
            }
        }
    }

    TRACE("fsys_load_ext: loader search");

    if (loader == 0) {
        if (destination != 0) {
            /* If a destination was specified, just load it into memory without interpretation */
            logmsg(LOG_DEBUG, "Setting default loader.");
            loader = fsys_default_loader;

        } else {
            logmsg(LOG_DEBUG, "Returning a bad extension.");
            /* Return bad extension */
            return ERR_BAD_EXTENSION;
        }
    }

    if (loader == fsys_default_loader) {
        TRACE("default loader!");
    } else {
        TRACE("another loader");
    }

    /* Open the file for reading */
    chan = fsys_open(path, FA_READ);
    if (chan >= 0) {
        /* If it opened correctly, load the file */
        short result = loader(chan, destination, start);
        fsys_close(chan);

        if (result != 0) {
            log_num(LOG_ERROR, "Could not load file: ", result);
        }

        return result;
    } else {
        /* File open returned an error... pass it along */
        log_num(LOG_ERROR, "Could not open file: ", chan);
        return chan;
    }
}


/*
 * fsys_load_file - fsys_load without the SDRAM bookkeeping: find the file (a name without an
 * extension: the first "<name>.*" that has a loader) and load it
 * Input:  path, destination, start as for fsys_load
 * Output: 0, or a negative error
 */
static short fsys_load_file(const char * path, long destination, long * start) {
    int i;
    char extension[MAX_EXT];
    char spath[MAX_PATH_LEN];
    short chan = -1;
    p_file_loader loader = 0;
    int found_extension = 0;
    int found_loader = 0;

    FRESULT fr;     /* Return value */
    DIR dj;         /* Directory object */
    FILINFO fno;    /* File information */

    TRACE("fsys_load");

    /* Clear out the extension (2.0.34: this wrote one byte past its end) */
    for (i = 0; i < MAX_EXT; i++) {
        extension[i] = 0;
    }

    found_extension = get_app_ext(path, extension);

    if (found_extension || destination != 0) {
        // extension provided, pass to loader (and pass its result back: it was
        // dropped, so every load error showed up as "file is not executable")
        return fsys_load_ext(path, extension, destination, start);
    } else {
        // Extension not provided: search for "<name>.*" with a loader for its extension.
        // 2.0.34: in the folder the path names ("/sd/games/pinball", "../pinball", "./pinball"),
        // not always in the current one with the whole path as the pattern; the FAT library
        // understands "/sd", "..", "." and relative folders itself. The file found is then loaded
        // from that folder too (before, the folder was dropped from its path).
        const char * name = path_file_name(path);
        short dir_len = (short)(name - path);         /* folder part, with its final '/' */
        char pattern[MAX_PATH_LEN];

        if ((name[0] == 0) || (strlen(path) + 2 >= MAX_PATH_LEN)) {
            /* No file name ("/sd/games/") or too long to add ".*" */
            return ERR_NOT_FOUND;
        }

        /* The folder to search: "" = the current one; "/" stays "/"; else without the final '/'.
         * 2.2.0: the current folder by its full name. In FatFS (with "/sd" drive names) an empty
         * folder name is the root of the current drive, so a name typed in a subfolder was looked
         * for in the root (and then loaded from the current folder, where it was not). */
        memcpy(spath, path, dir_len);
        spath[dir_len] = 0;
        if (dir_len > 1) {
            spath[dir_len - 1] = 0;
        }
        if (dir_len == 0) {
            fsys_get_cwd(spath, MAX_PATH_LEN);
        }

        strcpy(pattern, name);
        strcat(pattern, ".*");

        fr = f_findfirst(&dj, &fno, spath, pattern); /* Start to search for executables */
        while (fr == FR_OK && fno.fname[0]) {         /* Repeat while an item is found */
            get_app_ext(fno.fname, extension);
            if (loader_exists(extension)) {
                /* The folder part as given, then the name found */
                if (dir_len + strlen(fno.fname) >= MAX_PATH_LEN) {
                    break;
                }
                memcpy(spath, path, dir_len);
                strcpy(spath + dir_len, fno.fname);
                found_loader = 1;
                break;
            }
            fr = f_findnext(&dj, &fno);               /* Search for next item */
        }
        f_closedir(&dj);

        if ((fr == FR_NO_PATH) || (fr == FR_INVALID_NAME)) {
            /* 2.0.34: the folder does not exist: that is "not found", not a disk error */
            return ERR_NOT_FOUND;
        } else if (fr != FR_OK && fr != FR_NO_FILE) {
            log_num(LOG_ERROR, "File system error: ", fr);
            return FSYS_ERR_DISK_ERR;
        }

        if(found_loader) {
            return fsys_load_ext(spath, extension, destination, start);
        } else {
            logmsg(LOG_ERROR, "Command not found.");
            return ERR_NOT_FOUND;
        }
    }
    return 0;
}

/*
 * join_found - put "<folder>/<file>" (or only the file, for the current folder) in found
 * Input:  found = room for the path (checked by the caller); folder ("" = current); file
 * Output: 0
 */
static short join_found(char * found, const char * folder, const char * file) {
    if (folder[0] != 0) {
        strcpy(found, folder);
        strcat(found, "/");
        strcat(found, file);
    } else {
        strcpy(found, file);
    }
    return 0;
}

/*
 * fsys_find_runnable uses the same rule as fsys_load: a name without an extension
 * matches "<name>.*" with a known loader; a name with an extension must have a loader for it.
 * Batch files (.MCP) count too, but a program with the same name comes first.
 */
short fsys_find_runnable(const char * folder, const char * name, char * found, short size) {
    char extension[MAX_EXT];
    char pattern[MAX_PATH_LEN];
    char batch[MAX_PATH_LEN];
    char search[MAX_PATH_LEN];
    short folder_len = (short)strlen(folder);
    DIR dj;
    FILINFO fno;
    FRESULT fr;

    if (name[0] == 0 || folder_len + strlen(name) + 3 >= (size_t)size || strlen(name) + 3 >= MAX_PATH_LEN) {
        return ERR_NOT_FOUND;
    }

    if (get_app_ext(name, extension)) {
        /* With an extension: the file itself, if a loader knows that extension */
        t_file_info info;
        if (!loader_exists(extension) && !is_batch_extension(extension)) {
            return ERR_NOT_FOUND;
        }
        if (folder_len > 0) {
            strcpy(found, folder);
            strcat(found, "/");
            strcat(found, name);
        } else {
            strcpy(found, name);
        }
        return (fsys_stat(found, &info) == 0 && (info.attributes & AM_DIR) == 0) ? 0 : ERR_NOT_FOUND;
    }

    /* Without one: the first "<name>.*" whose extension has a loader. 2.2.0: a batch file
       ("<name>.MCP") only when no program has that name (a program comes first). */
    strcpy(pattern, name);
    strcat(pattern, ".*");
    batch[0] = 0;

    /* A drive's root is searched as "/sd/": with FatFS's "/sd" drive names, "/sd" alone is the
       current folder on that drive (a relative path), not its root */
    strcpy(search, folder);
    if (folder[0] == '/' && strchr(folder + 1, '/') == 0) {
        strcat(search, "/");
    }
    fr = f_findfirst(&dj, &fno, search, pattern);
    while (fr == FR_OK && fno.fname[0]) {
        get_app_ext(fno.fname, extension);
        if (folder_len + strlen(fno.fname) + 2 < (size_t)size) {
            if (loader_exists(extension)) {
                f_closedir(&dj);
                return join_found(found, folder, fno.fname);
            }
            if (is_batch_extension(extension) && batch[0] == 0) {
                strcpy(batch, fno.fname);
            }
        }
        fr = f_findnext(&dj, &fno);
    }
    f_closedir(&dj);
    if (batch[0] != 0) {
        return join_found(found, folder, batch);
    }
    return ERR_NOT_FOUND;
}

/*
 * fsys_load: 2.2.0: around the load, the SDRAM it writes is claimed (mem_load_begin / mem_load_end): for the
 * running program (or the program about to run), or as a kept block for a LOAD at the command
 * line. A failed load gives that SDRAM back.
 */
short fsys_load(const char * path, long destination, long * start) {
    short result;

    mem_load_begin(path);
    result = fsys_load_file(path, destination, start);
    mem_load_end(result == 0);
    return result;
}

short fsys_register_loader(const char * extension, p_file_loader loader) {
    int i, j;

    for (i = 0; i < MAX_LOADERS; i++) {
        if (g_file_loader[i].status == 0) {
            g_file_loader[i].status = 1;                    /* Claim this loader record */
            g_file_loader[i].loader = loader;               /* Set the loader routine */
            for (j = 0; j <= MAX_EXT; j++) {                /* Clear out the extension */
                g_file_loader[i].extension[j] = 0;
            }

            for (j = 0; j < MAX_EXT; j++) {                 /* Copy the extension */
                char c;
                c = extension[j];
                if (c) {
                    g_file_loader[i].extension[j] = toupper(c);
                } else {
                    break;
                }
            }

            return 0;
        }
    }
    return ERR_OUT_OF_HANDLES;
}

short fsys_is_executable(const char * name) {
    char extension[MAX_EXT];
    const char * slash = strrchr(name, '/');
    const char * point;
    short i;

    if (slash != 0) {
        name = slash + 1;
    }
    point = strrchr(name, '.');
    if (point == 0) {
        return 0;
    }
    point++;

    /* The extension in upper case, as the loaders are registered; too long = no loader */
    for (i = 0; point[i] != 0; i++) {
        if (i >= MAX_EXT - 1) {
            return 0;
        }
        extension[i] = toupper(point[i]);
    }
    extension[i] = 0;
    if (i == 0) {
        return 0;
    }

    return (loader_exists(extension) || is_batch_extension(extension)) ? 1 : 0;     /* 2.2.0: .MCP too */
}

/* loader_init - see loader.h */
void loader_init() {
    int i, j;

    for (i = 0; i < MAX_LOADERS; i++) {
        g_file_loader[i].status = 0;
        g_file_loader[i].loader = 0;
        /* 2.2.0: < MAX_EXT; with <= this wrote one byte past the extension */
        for (j = 0; j < MAX_EXT; j++) {
            g_file_loader[i].extension[j] = 0;
        }
    }

    /* Register the built-in binary file loaders */
    fsys_register_loader("PGZ", fsys_pgz_loader);
    fsys_register_loader("PGX", fsys_pgx_loader);
    fsys_register_loader("ELF", fsys_elf_loader);
}
