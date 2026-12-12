/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_TEST_H
#define CONS32_KERNEL_TEST_H

/* The test kernel's unit tests. Each returns true when it passes and leaves the kernel as it
 * found it, so the tests can run in any order. */

#include "../kernel.h"

bool test_pages_lowest_run(void);
bool test_pages_exhaustion(void);
bool test_pages_free_realloc(void);
bool test_pages_free_middle(void);
bool test_pages_highest_run(void);
bool test_pages_largest_run(void);
bool test_pages_summary_words(void);

bool test_sym_shim_jumps(void);
bool test_sym_export_duplicate(void);
bool test_sym_withdraw(void);
bool test_sym_reexport(void);
bool test_sym_invalid(void);
bool test_sym_name(void);
bool test_sym_info_count(void);
bool test_sym_withdrawn_call(void);
bool test_info_layout(void);

bool test_sched_preemption(void);
bool test_sched_priority(void);
bool test_sched_sleep(void);
bool test_sched_stress(void);

bool test_task_table(void);
bool test_task_wait(void);
bool test_task_kill(void);
bool test_task_heap(void);
bool test_task_limits(void);
bool test_task_end_windows(void);
bool test_task_end_orphan_window(void);
bool test_window_spawn(void);
bool test_window_con_free(void);
bool test_window_hold_drop(void);
bool test_window_trap(void);
bool test_window_trap_later(void);
bool test_hold_worker_trap(void);
bool test_trap_line_trap(void);
bool test_trap_end_interrupts(void);
bool test_trap_line_killed(void);
/* task_end_window_test.c: runs op with kernel_window_hook checking each window. */
bool window_fx_run(bool (*op)(void), Task *task, uint32_t min);
bool test_graphics_exit(void);
bool test_graphics_kill(void);
bool test_graphics_trap(void);
bool test_blit_wait(void);
bool test_blit_wait_kill(void);
bool test_blit_queue_task_end(void);
bool test_gfx_device_detect(void);
bool test_gfx_device_release_v2(void);
bool test_gfx_device_settle_v2(void);
bool test_gfx_device_zero_set(void);
bool test_gfx_device_seq_scratch(void);
bool test_graphics_enable_mask(void);
bool test_graphics_wait_publication(void);
bool test_graphics_wait_no_lost_wake(void);
bool test_graphics_wait_v1(void);
bool test_graphics_wait_killed(void);
bool test_blit_wait_v2(void);
bool test_graphics_epoch_lend(void);
bool test_graphics_owner_end_mid_frame(void);
bool test_graphics_hold_v2(void);
bool test_graphics_hold_v2_killed(void);
bool test_graphics_resume_v2_killed(void);
bool test_seq_private_abi(void);
bool test_lend_borrow(void);
bool test_lend_lender_ends(void);
bool test_hold_resume(void);
bool test_hold_kill(void);
bool test_hold_lender_ends(void);
bool test_hold_no_space(void);
bool test_lend_settling(void);
bool test_hold_resume_race(void);
bool test_hold_lossy(void);
bool test_hold_kill_saving(void);
bool test_hold_kill_restoring(void);
bool test_hold_lender_ends_saving(void);
bool test_hold_kill_frame_wait(void);
bool test_hold_kill_blit_wait(void);
bool test_hold_after_lend_off(void);
bool test_hold_group(void);
bool test_hold_sound_wait(void);
bool test_lend_lender_ends_reserved(void);
bool test_console_switch_text(void);
bool test_console_switch_consoles(void);
bool test_console_switch_tall(void);
bool test_console_switch_borrower(void);
bool test_console_switch_borrow(void);
bool test_console_switch_pinned(void);
bool test_scene_lease_calls(void);
bool test_scene_lease_trap(void);
bool test_scene_lease_owner_moves(void);

bool test_input_calls(void);
bool test_input_queue(void);
bool test_input_console_wake(void);
bool test_input_console_foreground(void);
bool test_input_shown_console(void);
bool test_input_rescue_key(void);
bool test_vcon_output(void);
bool test_vcon_where(void);
bool test_vcon_scroll(void);
bool test_vcon_odd_scroll(void);
bool test_vcon_fallback(void);
bool test_vcon_puts_runs(void);
bool test_vcon_ring_shown(void);
bool test_vcon_idle_repaint(void);
bool test_vcon_block_refused(void);
bool test_kernel_memory_block(void);
bool vcon_test_screen_now(const struct VConsole *c);
bool vcon_test_on_screen(const struct VConsole *c);
bool test_vcon_calls_pointer(void);
bool test_vcon_calls_creator_end(void);
bool test_vcon_calls_exhaust(void);
bool test_vcon_resize_shrink(void);
bool test_vcon_resize_grow(void);
bool test_vcon_resize_wrapped(void);
bool test_vcon_resize_errors(void);
bool test_vcon_resize_events(void);
bool test_vcon_resize_race(void);
bool test_vcon_resize_reshape(void);
bool test_vcon_resize_retry(void);
bool test_vcon_resize_pause(void);
bool test_vcon_resize_busy(void);
bool test_vcon_resize_input_burst(void);
bool test_vcon_clear_resized(void);
bool test_vcon_cursor(void);
bool test_vcon_rows(void);
bool test_vcon_pixels_create(void);
bool test_vcon_pixels_surface(void);
bool test_vcon_pixels_damage(void);
bool test_vcon_pixels_orphan(void);
bool test_vcon_pixels_maker_end(void);
bool test_palette_set(void);
bool test_con_record_entries(void);
bool test_con_record_request(void);
bool test_con_record_swap(void);
bool test_con_record_request_ticks(void);
bool test_con_record_request_freed(void);
bool test_mem_queries(void);

bool test_pages_take(void);
bool test_pages_run_limit(void);
bool test_pages_give_bad(void);
bool test_pages_kill(void);
bool test_code_runs(void);
bool test_pair_context(void);
bool test_pair_trap(void);
bool test_pair_pins(void);
bool test_pair_foreign(void);

bool test_fat_files(void);
bool test_fat_dirs(void);
bool test_fat_paths(void);
bool test_fat_errors(void);
bool test_fat_names(void);
bool test_fat_stat(void);
bool test_fat_rename(void);
bool test_fat_limits(void);
bool test_fat_corrupt(void);
bool test_fat_trap(void);
bool test_fat_kill(void);
bool test_disk_free(void);
bool test_fat_disk_sequencer(void);
bool test_fat_full(void);

/* fat_test.c: pattern(seed, n), the calls that store and check it, and the check that prints
 * where a fat test failed. */
void fat_pattern(uint8_t *buf, uint32_t seed, uint32_t n);
int32_t fat_write_pattern(const char *path, uint32_t seed, uint32_t n);
int32_t fat_append_pattern(const char *path, uint32_t seed, uint32_t n);
bool fat_holds(const char *path, uint32_t seed, uint32_t n);
bool fat_lists(const char *path, const char *want, int32_t count);
bool fat_check(bool ok, const char *file, int line);
#define CHECK(cond)                                                                            \
    do {                                                                                       \
        if (!fat_check((cond), __FILE__, __LINE__)) {                                          \
            return false;                                                                      \
        }                                                                                      \
    } while (0)

bool test_trap_schedule(void);
bool test_trap_divide(void);
bool test_trap_frameless(void);
bool test_trap_console(void);
bool test_guard_recovery(void);
bool test_guard_mismatch(void);
bool test_guard_slot_reuse(void);
bool test_guard_kernel_context(void);
bool test_trap_null_call(void);

bool test_load_hello(void);
bool test_load_args(void);
bool test_load_export(void);
bool test_load_missing(void);
bool test_load_libc(void);
bool test_load_badptr(void);
bool test_load_errors(void);
bool test_elf_parse_checks(void);
bool test_load_exhaustion(void);
bool test_load_threads(void);

/* load_test.c: what a program run must leave as it found it. */
typedef struct LoadSnapshot {
    uint32_t pages;
    uint32_t code; /* code pages, as MemInfo counts them */
    uint32_t tasks;
    uint32_t symbols;
} LoadSnapshot;

void load_snapshot(LoadSnapshot *s);
bool load_unchanged(const LoadSnapshot *before);

bool test_load_argv(void);
bool test_load_argv_edges(void);
bool test_load_argv_pointers(void);
bool test_load_heap_sizes(void);
bool test_load_heap_request(void);

bool test_grow_program(void);
bool test_grow_kill(void);
bool test_grow_power_of_two(void);
bool test_grow_thread(void);
bool test_grow_shared(void);
bool test_grow_export(void);
bool test_grow_file_call(void);
bool test_pair_file_call(void);

bool test_lock_nesting(void);
bool test_lock_unheld(void);
bool test_lock_heap_threads(void);
bool test_lock_overflow(void);
bool test_lock_kernel_level(void);
bool test_lock_clear_outside(void);

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
