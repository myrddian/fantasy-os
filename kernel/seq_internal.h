/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#ifndef CONS32_KERNEL_SEQ_INTERNAL_H
#define CONS32_KERNEL_SEQ_INTERNAL_H

#include "kernel.h"
#include "seq_abi.h"

#if __CONS32_PROFILE__
#define IRQ_SEQ (1u << 8)
#define SEQ_CHANNELS 4u
#define SEQ_BANK(i) ((__device uint32_t *)(0xf005e100u + 0x80u * (i)))
#define SEQ_HANDLE_MASK 0x1fffffffu
#define SEQ_VOICE_MASK 0xff00u
#define SEQ_EVENT_MASK 0xffffffu
#define SEQ_AUTH_DISK 4u
#define SEQ_AUTH_CONSOLE 8u

enum {
    SQ_LIST_BASE, SQ_LIST_COUNT, SQ_DESC_BASE, SQ_DESC_COUNT, SQ_DATA_BASE, SQ_DATA_BYTES,
    SQ_AUTHORITY, SQ_SCRATCH_BASE, SQ_SCRATCH_BYTES, SQ_CONTROL, SQ_STATUS, SQ_GENERATION,
    SQ_EVENTS, SQ_ACK, SQ_PC, SQ_PROGRESS, SQ_ERROR_ADDRESS, SQ_HEAD, SQ_TAIL, SQ_CAPACITY,
    SQ_SYSTEM_TARGET
};

enum { SQ_START = 1, SQ_STOP, SQ_FINISH, SQ_START_SYSTEM_COPY };

/* Only the registry attaches an allocation to a channel. It controls the lifetime even after
 * its task has been revoked or a hardware command has entered a terminal state. */
typedef struct SeqJob {
    Task *owner;
    uint32_t handle_generation, generation, events;
    uint32_t allocation, pages, data, bytes, authority, scratch, scratch_bytes;
    uint32_t list_count, descriptor_count;
    bool immutable_data;
    uint32_t wait_mask, wait_start, wait_ms;
} SeqJob;

extern SeqJob seq_jobs[SEQ_CHANNELS];

/* Scheduler and display ownership hooks, called under the scheduler lock. */
void seq_init(void);
void seq_interrupt(void);
void seq_tick(uint32_t now);
void seq_task_end(const Task *task);
void seq_task_hold(Task *task, uint32_t authority);
bool seq_graphics_draining(void);
bool seq_prepared_graphics_active(void);
bool graphics_owned(const Task *task);
bool graphics_claimed(void);
bool seq_available(void);
bool graphics_v2(void);
bool seq_system_available(uint32_t authority);
bool seq_sample_available(void);
int32_t seq_system_open(uint32_t authority, uint32_t target, uint32_t data, uint32_t bytes);

bool seq_ram(const void *pointer, uint32_t bytes);
bool seq_terminal(uint32_t hardware_state);
SeqJob *seq_find(uint32_t handle);
SeqJob *seq_find_prepared(uint32_t handle);
int32_t seq_new_handle(SeqJob *job);
volatile uint32_t *seq_job_bank(const SeqJob *job);
uint32_t seq_status_read(const SeqJob *job, SeqStatusInfo *status);
void seq_reap(void);
void seq_free_job(SeqJob *job);
#endif

#endif

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
