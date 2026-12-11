/*
 * sdktest.c - tries the MCP's Calypsi SDK on the machine
 *
 * Run it from the MCP command line (sdktest.pgz). It calls the system calls whose layout or name
 * changed against Calypsi's own SDK and prints what came back, so it can be checked by eye:
 * - sys_get_info: the 2.1.0 record (sub_model, CPU and bus clocks)
 * - sys_fsys_get_cwd and its older name sys_fsys_getcwd: both give the current folder
 * - sys_fsys_stat: size and date of the program's own file
 * - sys_time_getrtc, sys_txt_get_sizes, sys_err_message
 * - sys_txt_topbar: text in the top bar until the program ends
 * - stdio (printf, fopen): Calypsi's library calls the MCP through the same functions
 * - 2.2.0: sys_mem_info, sys_mem_alloc, sys_mem_free (SDRAM blocks). One block is left on purpose:
 *   the MCP frees it when the program ends (TEST SDRAM then shows 0 blocks in use)
 * - 2.2.0: sys_fsys_mkdir makes a folder (before 2.2.0 it always gave "general error"); the folder
 *   is checked with sys_fsys_stat and removed again with sys_fsys_delete
 * - 2.2.0: sys_clip_set and sys_clip_get. The clipboard keeps the test's text afterwards: Ctrl+V
 *   on the command line shows it
 */

#include <stdio.h>
#include <string.h>
#include <mcp/syscalls.h>

/*
 * Print one line "name: result" for a call that returns an MCP result code.
 *
 * Input:  name = what was called; result = its result (0 or more is fine, negative an error)
 * Output: none
 */
static void show_result(const char * name, short result) {
    if (result < 0) {
        printf("%-22s error %d: %s\n", name, result, sys_err_message(result));
    } else {
        printf("%-22s %d\n", name, result);
    }
}

/*
 * 2.2.0: the SDRAM system calls. Prints what came back and "ok" / "WRONG" for what can be checked.
 *
 * Input:  none
 * Output: none. One block is not freed on purpose: the MCP frees it when the program ends.
 */
static void test_sdram(void) {
    t_mem_info mem, after;
    unsigned long a, k;
    unsigned char * p;
    unsigned long i;
    short zero = 1;

    show_result("sys_mem_info", sys_mem_info(&mem));
    printf("  SDRAM at %08lX, %lu KB, %lu KB free, largest %lu KB, %u of %u blocks, RAM top %08lX\n",
           (unsigned long)mem.sdram_base, (unsigned long)(mem.sdram_size / 1024),
           (unsigned long)(mem.sdram_free / 1024), (unsigned long)(mem.sdram_largest / 1024),
           mem.blocks, mem.max_blocks, (unsigned long)mem.ram_top);
    if (mem.sdram_size == 0) {
        printf("  no SDRAM: sys_mem_alloc gives %lu (should be 0)\n", sys_mem_alloc(1, 0));
        return;
    }

    /* A cleared block of 10000 bytes: 3 pages */
    a = sys_mem_alloc(10000, MEM_CLEAR);
    for (p = (unsigned char *)a, i = 0; a && i < 3 * MEM_PAGE_SIZE; i++) {
        if (p[i] != 0) {
            zero = 0;
        }
    }
    if (a) {
        p[0] = 0x5A;
        p[3 * MEM_PAGE_SIZE - 1] = 0xA5;
    }
    printf("sys_mem_alloc          %08lX %s\n", a,
           (a && (a % MEM_PAGE_SIZE) == 0 && zero && p[0] == 0x5A && p[3 * MEM_PAGE_SIZE - 1] == 0xA5) ?
           "ok (page, zeroes, written)" : "WRONG");

    /* A kept block: this program may free it too */
    k = sys_mem_alloc(1, MEM_KEEP);
    printf("sys_mem_alloc (keep)   %08lX %s\n", k, k ? "ok" : "WRONG");
    sys_mem_info(&after);
    printf("  blocks in use        %u %s\n", after.blocks, after.blocks == mem.blocks + 2 ? "ok" : "WRONG");
    show_result("sys_mem_free (keep)", sys_mem_free(k));
    show_result("sys_mem_free (wrong)", sys_mem_free(a + 4));
    printf("  (should be error -17, not found)\n");
    printf("  block %08lX is left for the MCP to free at the end\n\n", a);
}

/*
 * The test: each block calls one part of the SDK and prints what it got.
 *
 * Input:  argc, argv = the command line; argv[0] is the program's name as typed, used for the stat test
 * Output: 0
 */
int main(int argc, char * argv[]) {
    t_sys_info info;
    t_file_info file;
    t_time time;
    t_extent text_size, pixel_size;
    char cwd[MAX_PATH_LEN];
    char old_cwd[MAX_PATH_LEN];
    char prog[MAX_PATH_LEN];
    short result;
    const char * path = (argc > 0) ? argv[0] : "sdktest.pgz";
    FILE * f;
    char line[40];

    printf("MCP Calypsi SDK test (SDK %d.%d.%d)\n\n",
           MCP_SDK_VERSION_MAJOR, MCP_SDK_VERSION_MINOR, MCP_SDK_VERSION_BUILD);

    /* The record whose layout changed: every field after model moved */
    memset(&info, 0, sizeof(info));
    sys_get_info(&info);
    printf("MCP %d.%d.%d on %s (model %d, sub-model %d)\n",
           info.mcp_version, info.mcp_rev, info.mcp_build, info.model_name, info.model, info.sub_model);
    printf("CPU %s (%d) at %lu kHz, bus %lu kHz\n",
           info.cpu_name, info.cpu, (unsigned long)info.cpu_clock_khz, (unsigned long)info.bus_clock_khz);
    printf("FPGA %08lX model %08lX version %04X.%04X\n",
           (unsigned long)info.fpga_date, (unsigned long)info.fpga_model, info.fpga_version, info.fpga_subver);
    printf("RAM %lu bytes, %d screens, ethernet %s\n\n",
           (unsigned long)info.system_ram_size, info.screens, info.has_ethernet ? "yes" : "no");

    /* The current folder, under the 2.1.0 name and the older one */
    show_result("sys_fsys_get_cwd", sys_fsys_get_cwd(cwd, sizeof(cwd)));
    show_result("sys_fsys_getcwd", sys_fsys_getcwd(old_cwd, sizeof(old_cwd)));
    printf("  \"%s\" / \"%s\" %s\n\n", cwd, old_cwd, strcmp(cwd, old_cwd) == 0 ? "(same)" : "(DIFFERENT)");

    /* sys_fsys_stat, new to the SDK. argv[0] is the name as typed on the command line ("SDKTEST"):
     * the MCP found the file by adding ".PGZ", so do the same when the name has no extension. */
    strncpy(prog, path, sizeof(prog) - 5);
    prog[sizeof(prog) - 5] = 0;
    result = sys_fsys_stat(prog, &file);
    if (result < 0 && strchr(prog, '.') == 0) {
        strcat(prog, ".PGZ");
        result = sys_fsys_stat(prog, &file);
    }
    show_result("sys_fsys_stat", result);
    if (result >= 0) {
        /* Only on success: after an error the record holds nothing */
        printf("  %s: %ld bytes, %04d-%02d-%02d %02d:%02d, attributes %02X\n",
               prog, file.size,
               1980 + (file.date >> 9), (file.date >> 5) & 0x0F, file.date & 0x1F,
               file.time >> 11, (file.time >> 5) & 0x3F, file.attributes);
    }
    show_result("sys_fsys_stat (none)", sys_fsys_stat("no_such_file.xyz", &file));
    printf("\n");

    /* The clock and the screen */
    sys_time_getrtc(&time);
    printf("RTC %04d-%02d-%02d %02d:%02d:%02d\n", time.year, time.month, time.day,
           time.hour, time.minute, time.second);
    sys_txt_get_sizes(0, &text_size, &pixel_size);
    printf("Screen 0: %d x %d characters, %d x %d pixels\n\n",
           text_size.width, text_size.height, pixel_size.width, pixel_size.height);

    /* The top bar, new in 2.1.0 */
    show_result("sys_txt_topbar", sys_txt_topbar(0, "SDK test"));

    /* Elevate: 0 in 2.2.0 (the rest of the test then runs in supervisor mode), -37 in 2.1.x */
    show_result("sys_proc_elevate", sys_proc_elevate());

    /* stdio goes through the same system calls (Calypsi's stubs call sys_fsys_open, ...) */
    f = fopen("sdktest.txt", "w");
    if (f) {
        fputs("written by sdktest\n", f);
        fclose(f);
        f = fopen("sdktest.txt", "r");
        if (f && fgets(line, sizeof(line), f)) {
            printf("stdio file             %s", line);
        }
        if (f) {
            fclose(f);
        }
        show_result("sys_fsys_delete", sys_fsys_delete("sdktest.txt"));
    } else {
        printf("stdio file             fopen failed\n");
    }

    /* 2.2.0: sys_fsys_mkdir works (the MCP had no case for it and always answered ERR_GENERAL) */
    result = sys_fsys_mkdir("sdktest.dir");
    show_result("sys_fsys_mkdir", result);
    if (result >= 0) {
        result = sys_fsys_stat("sdktest.dir", &file);
        printf("  sdktest.dir %s\n", (result >= 0 && (file.attributes & AM_DIR)) ? "is a folder: ok" : "not found: WRONG");
        show_result("sys_fsys_delete", sys_fsys_delete("sdktest.dir"));
    }
    printf("\n");

    /* 2.2.0: the clipboard, which the command line and VI share */
    {
        static const char text[] = "copied by sdktest";
        char back[40];
        long length;

        show_result("sys_clip_set", sys_clip_set(text, (long)strlen(text)));
        length = sys_clip_get(back, sizeof(back));
        printf("sys_clip_get           %ld \"%s\" %s\n", length, back,
               ((length == (long)strlen(text)) && (strcmp(back, text) == 0)) ? "ok" : "WRONG");
        length = sys_clip_get(back, 7);
        printf("  in 7 bytes: %ld \"%s\" %s\n", length, back,
               ((length == (long)strlen(text)) && (strcmp(back, "copied") == 0)) ? "ok" : "WRONG");
        printf("  (Ctrl+V on the command line pastes it)\n\n");
    }

    /* 2.2.0: SDRAM blocks */
    test_sdram();

    printf("\nPress a key (the top bar text goes when the program ends)\n");
    sys_chan_read_b(0);
    return 0;
}
