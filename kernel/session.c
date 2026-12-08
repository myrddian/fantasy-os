/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "kernel.h"

#include <string.h>

/* Session boot (spec/abi/kernel-v1.md#session). KernelMain reads /SYS/BOOT.CFG, a text file
 * whose first line that begins `SESSION=` names the session program, and supervises that program
 * (shell.c). When the file names none, or the program is missing, cannot start, finds the system
 * full 5 times in a row or keeps ending at once, one line says so and the shell runs instead. A
 * shell that cannot run says why and leaves the machine to the idle task. Only the kernel task
 * runs this, once, at boot. */

#define BOOT_CONFIG "/SYS/BOOT.CFG"
#define CONFIG_MAX 512u /* the bytes of the file that are read; a longer file is cut there */
#define SESSION_KEY "SESSION="
#define FALLBACK "; running " SHELL_PATH "\n"

static uint8_t config[CONFIG_MAX];
static char session[DIR_PATH_MAX]; /* empty until a SESSION line names a path */

/* What /SYS/BOOT.CFG named at boot, or the shell when it named nothing. */
const char *SessionPath(void)
{
    return session[0] != 0 ? session : SHELL_PATH;
}

/* The length of the line at config[at] of the first n bytes, without its newline, any carriage
 * return or spaces at its end. *next is where the next line starts. */
static uint32_t line_length(uint32_t at, uint32_t n, uint32_t *next)
{
    uint32_t end = at;

    while (end < n && config[end] != '\n') {
        end++;
    }
    *next = end + 1;
    while (end > at && (config[end - 1] == '\r' || config[end - 1] == ' ')) {
        end--;
    }
    return end - at;
}

/* Takes the path from the first SESSION line of the first n bytes. Returns whether it named
 * one that fits. */
static bool parse(uint32_t n)
{
    uint32_t key = sizeof SESSION_KEY - 1u;
    uint32_t at = 0;

    while (at < n) {
        uint32_t next;
        uint32_t length = line_length(at, n, &next);

        if (length >= key && memcmp(&config[at], SESSION_KEY, key) == 0) {
            length -= key;
            if (length == 0 || length >= DIR_PATH_MAX) {
                return false;
            }
            memcpy(session, &config[at + key], length);
            session[length] = 0;
            return true;
        }
        at = next;
    }
    return false;
}

/* Reads the session's path, or says why the shell runs instead. */
static void read_config(void)
{
    int32_t size = FileRead(BOOT_CONFIG, config, CONFIG_MAX);

    if (size == KERR_NOT_FOUND) {
        console_print("session: no %s" FALLBACK, BOOT_CONFIG);
    } else if (size < 0) {
        console_print("session: cannot read %s, error %d" FALLBACK, BOOT_CONFIG, size);
    } else if (!parse((uint32_t)size < CONFIG_MAX ? (uint32_t)size : CONFIG_MAX)) {
        console_print("session: %s names no session" FALLBACK, BOOT_CONFIG);
    }
}

/* Says why a session other than the shell stopped and the shell runs instead. */
static void say_fallback(const char *path, int32_t result)
{
    if (result == KERR_NOT_FOUND) {
        console_print("session: no %s" FALLBACK, path);
    } else if (result == SUPERVISE_GAVE_UP) {
        console_print("session: %s quit within a second %u times" FALLBACK, path,
                      SUPERVISE_QUICK_ENDS);
    } else {
        console_print("session: %s did not start, error %d" FALLBACK, path, result);
    }
}

/* Says why the shell stopped, which leaves the machine to the idle task. */
static void say_stopped(int32_t result)
{
    if (result == KERR_NOT_FOUND) {
        console_print("error: no %s\n", SHELL_PATH);
    } else if (result == SUPERVISE_GAVE_UP) {
        console_print("error: %s ended %u times in a row within a second; not restarting it\n",
                      SHELL_PATH, SUPERVISE_QUICK_ENDS);
    } else {
        console_print("error: %s did not start, error %d\n", SHELL_PATH, result);
    }
}

void kernel_run_session(void)
{
    bool workspace_available = workspace_init();

    console_print("boot: starting session\n");
    read_config();
    if (workspace_available) {
        console_print("boot: guest workspace interface ready\n");
    }
    console_print("boot: launching %s\n", SessionPath());
    if (strcmp(SessionPath(), SHELL_PATH) != 0) {
        say_fallback(SessionPath(), kernel_supervise(SessionPath(), SUPERVISE_QUICK_ENDS));
    }
    say_stopped(kernel_supervise(SHELL_PATH, 0));
    if (workspace_available) {
        task_serve_workspace();
    }
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
