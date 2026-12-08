/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "test.h"

#include "cons32.h"

/* The test kernel's KernelMain, which runs as the kernel task: it runs every unit test, prints
 * PASS or FAIL with the test's name, then the summary line `TESTS n FAILED m`, and halts with
 * TOS 600D when all passed, BAD otherwise. The screen has 30 lines, so the first PASS lines
 * scroll away: kernel.sh decides on the TOS and the summary, and checks by name only the lines
 * of the trap and load tests, which run last so their lines stay on the final screen. One entry
 * per line: kernel.sh counts the lines that open with `{ "` to check n. */

#define ALL_PASSED 0x600Du
#define SOME_FAILED 0xBADu

typedef struct KTest {
    const char *name;
    bool (*run)(void);
} KTest;

static const KTest tests[] = {
    { "pages_lowest_run", &test_pages_lowest_run },
    { "pages_exhaustion", &test_pages_exhaustion },
    { "pages_free_realloc", &test_pages_free_realloc },
    { "pages_free_middle", &test_pages_free_middle },
    { "pages_highest_run", &test_pages_highest_run },
    { "pages_largest_run", &test_pages_largest_run },
    { "pages_summary_words", &test_pages_summary_words },
    { "info_layout", &test_info_layout },
    { "sym_info_count", &test_sym_info_count },
    { "sym_shim_jumps", &test_sym_shim_jumps },
    { "sym_export_duplicate", &test_sym_export_duplicate },
    { "sym_withdraw", &test_sym_withdraw },
    { "sym_reexport", &test_sym_reexport },
    { "sym_invalid", &test_sym_invalid },
    { "sym_name", &test_sym_name },
    { "sym_withdrawn_call", &test_sym_withdrawn_call },
    { "sched_preemption", &test_sched_preemption },
    { "sched_priority", &test_sched_priority },
    { "sched_sleep", &test_sched_sleep },
    { "sched_stress", &test_sched_stress },
    { "task_table", &test_task_table },
    { "task_wait", &test_task_wait },
    { "task_kill", &test_task_kill },
    { "task_heap", &test_task_heap },
    { "task_limits", &test_task_limits },
    { "graphics_exit", &test_graphics_exit },
    { "graphics_kill", &test_graphics_kill },
    { "graphics_trap", &test_graphics_trap },
    { "blit_wait", &test_blit_wait },
    { "blit_wait_kill", &test_blit_wait_kill },
    { "blit_queue_task_end", &test_blit_queue_task_end },
    { "seq_private_abi", &test_seq_private_abi },
    { "lend_borrow", &test_lend_borrow },
    { "lend_lender_ends", &test_lend_lender_ends },
    { "hold_resume", &test_hold_resume },
    { "hold_kill", &test_hold_kill },
    { "window_hold_drop", &test_window_hold_drop },
    { "hold_lender_ends", &test_hold_lender_ends },
    { "hold_no_space", &test_hold_no_space },
    { "lend_settling", &test_lend_settling },
    { "hold_resume_race", &test_hold_resume_race },
    { "hold_lossy", &test_hold_lossy },
    { "hold_kill_saving", &test_hold_kill_saving },
    { "hold_kill_restoring", &test_hold_kill_restoring },
    { "hold_lender_ends_saving", &test_hold_lender_ends_saving },
    { "hold_kill_frame_wait", &test_hold_kill_frame_wait },
    { "hold_kill_blit_wait", &test_hold_kill_blit_wait },
    { "hold_after_lend_off", &test_hold_after_lend_off },
    { "hold_group", &test_hold_group },
    { "hold_sound_wait", &test_hold_sound_wait },
    { "lend_lender_ends_reserved", &test_lend_lender_ends_reserved },
    { "console_switch_text", &test_console_switch_text },
    { "console_switch_consoles", &test_console_switch_consoles },
    { "console_switch_tall", &test_console_switch_tall },
    { "console_switch_borrower", &test_console_switch_borrower },
    { "console_switch_borrow", &test_console_switch_borrow },
    { "console_switch_pinned", &test_console_switch_pinned },
    { "scene_lease_calls", &test_scene_lease_calls },
    { "scene_lease_trap", &test_scene_lease_trap },
    { "scene_lease_owner_moves", &test_scene_lease_owner_moves },
    { "input_calls", &test_input_calls },
    { "input_queue", &test_input_queue },
    { "input_console_wake", &test_input_console_wake },
    { "input_console_foreground", &test_input_console_foreground },
    { "input_shown_console", &test_input_shown_console },
    { "input_rescue_key", &test_input_rescue_key },
    { "vcon_output", &test_vcon_output },
    { "vcon_where", &test_vcon_where },
    { "vcon_scroll", &test_vcon_scroll },
    { "vcon_odd_scroll", &test_vcon_odd_scroll },
    { "vcon_fallback", &test_vcon_fallback },
    { "vcon_puts_runs", &test_vcon_puts_runs },
    { "vcon_ring_shown", &test_vcon_ring_shown },
    { "vcon_idle_repaint", &test_vcon_idle_repaint },
    { "vcon_block_refused", &test_vcon_block_refused },
    { "kernel_memory_block", &test_kernel_memory_block },
    { "vcon_calls_pointer", &test_vcon_calls_pointer },
    { "vcon_calls_creator_end", &test_vcon_calls_creator_end },
    { "vcon_calls_exhaust", &test_vcon_calls_exhaust },
    { "vcon_resize_shrink", &test_vcon_resize_shrink },
    { "vcon_resize_grow", &test_vcon_resize_grow },
    { "vcon_resize_wrapped", &test_vcon_resize_wrapped },
    { "vcon_resize_errors", &test_vcon_resize_errors },
    { "vcon_resize_events", &test_vcon_resize_events },
    { "vcon_resize_race", &test_vcon_resize_race },
    { "vcon_resize_reshape", &test_vcon_resize_reshape },
    { "vcon_resize_retry", &test_vcon_resize_retry },
    { "vcon_resize_pause", &test_vcon_resize_pause },
    { "vcon_resize_busy", &test_vcon_resize_busy },
    { "vcon_resize_input_burst", &test_vcon_resize_input_burst },
    { "vcon_clear_resized", &test_vcon_clear_resized },
    { "vcon_cursor", &test_vcon_cursor },
    { "vcon_rows", &test_vcon_rows },
    { "vcon_pixels_create", &test_vcon_pixels_create },
    { "vcon_pixels_surface", &test_vcon_pixels_surface },
    { "vcon_pixels_damage", &test_vcon_pixels_damage },
    { "vcon_pixels_orphan", &test_vcon_pixels_orphan },
    { "vcon_pixels_maker_end", &test_vcon_pixels_maker_end },
    { "task_end_windows", &test_task_end_windows },
    { "task_end_orphan_window", &test_task_end_orphan_window },
    { "window_spawn", &test_window_spawn },
    { "window_con_free", &test_window_con_free },
    { "window_trap", &test_window_trap },
    { "window_trap_later", &test_window_trap_later },
    { "hold_worker_trap", &test_hold_worker_trap },
    { "trap_line_trap", &test_trap_line_trap },
    { "trap_end_interrupts", &test_trap_end_interrupts },
    { "trap_line_killed", &test_trap_line_killed },
    { "palette_set", &test_palette_set },
    { "con_record_entries", &test_con_record_entries },
    { "con_record_request", &test_con_record_request },
    { "con_record_swap", &test_con_record_swap },
    { "con_record_request_ticks", &test_con_record_request_ticks },
    { "con_record_request_freed", &test_con_record_request_freed },
    { "mem_queries", &test_mem_queries },
    { "pages_take", &test_pages_take },
    { "pages_run_limit", &test_pages_run_limit },
    { "pages_give_bad", &test_pages_give_bad },
    { "pages_kill", &test_pages_kill },
    { "code_runs", &test_code_runs },
    { "pair_context", &test_pair_context },
    { "pair_trap", &test_pair_trap },
    { "pair_pins", &test_pair_pins },
    { "pair_foreign", &test_pair_foreign },
    { "load_libc", &test_load_libc },
    { "fat_files", &test_fat_files },
    { "fat_dirs", &test_fat_dirs },
    { "fat_paths", &test_fat_paths },
    { "fat_errors", &test_fat_errors },
    { "fat_names", &test_fat_names },
    { "fat_stat", &test_fat_stat },
    { "fat_rename", &test_fat_rename },
    { "fat_limits", &test_fat_limits },
    { "fat_trap", &test_fat_trap },
    { "fat_kill", &test_fat_kill },
    { "disk_free", &test_disk_free },
    { "fat_disk_sequencer", &test_fat_disk_sequencer },
    { "fat_corrupt", &test_fat_corrupt },
    { "fat_full", &test_fat_full },
    { "grow_program", &test_grow_program },
    { "grow_kill", &test_grow_kill },
    { "grow_power_of_two", &test_grow_power_of_two },
    { "grow_thread", &test_grow_thread },
    { "grow_shared", &test_grow_shared },
    { "grow_export", &test_grow_export },
    { "grow_file_call", &test_grow_file_call },
    { "lock_nesting", &test_lock_nesting },
    { "lock_unheld", &test_lock_unheld },
    { "lock_heap_threads", &test_lock_heap_threads },
    { "lock_overflow", &test_lock_overflow },
    { "lock_kernel_level", &test_lock_kernel_level },
    { "lock_clear_outside", &test_lock_clear_outside },
    { "pair_file_call", &test_pair_file_call },
    { "guard_recovery", &test_guard_recovery },
    { "guard_mismatch", &test_guard_mismatch },
    { "guard_slot_reuse", &test_guard_slot_reuse },
    { "guard_kernel_context", &test_guard_kernel_context },
    { "trap_null_call", &test_trap_null_call },
    { "trap_schedule", &test_trap_schedule },
    { "trap_frameless", &test_trap_frameless }, /* before trap_divide, whose line kernel.sh reads */
    { "trap_divide", &test_trap_divide },
    { "trap_console", &test_trap_console },
    { "load_hello", &test_load_hello },
    { "load_args", &test_load_args },
    { "load_export", &test_load_export },
    { "load_missing", &test_load_missing },
    { "load_badptr", &test_load_badptr },
    { "load_errors", &test_load_errors },
    { "elf_parse_checks", &test_elf_parse_checks },
    { "load_exhaustion", &test_load_exhaustion },
    { "load_threads", &test_load_threads },
    { "load_argv_edges", &test_load_argv_edges },
    { "load_argv_pointers", &test_load_argv_pointers },
    { "load_heap_sizes", &test_load_heap_sizes },
    { "load_heap_request", &test_load_heap_request },
    { "load_argv", &test_load_argv },
};

void KernelMain(void)
{
    uint32_t count = sizeof tests / sizeof tests[0];
    uint32_t failed = 0;
    uint32_t i;

    for (i = 0; i < count; i++) {
        bool ok = tests[i].run();

        console_print("%s %s\n", ok ? "PASS" : "FAIL", tests[i].name);
        if (!ok) {
            failed++;
        }
    }
    console_print("TESTS %u FAILED %u\n", count, failed);
    kernel_halt(failed == 0 ? ALL_PASSED : SOME_FAILED);
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
