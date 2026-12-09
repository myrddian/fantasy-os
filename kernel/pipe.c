/* Copyright (c) 2026 Enzo Reyes.
 * Licensed under the GNU General Public License, version 3 or any later version.
 * Distributed without warranty, including implied warranties of merchantability or fitness for a particular purpose.
 * See LICENSE for the terms governing use, modification, and redistribution.
 */

#include "pipe.h"

#include <string.h>

#define PIPE_COUNT 16
#define PIPE_BYTES 1024u
#define PIPE_WRITE_RUN 32u

typedef struct PipeEnd {
    Task *task;
    int32_t result;
    bool closed;
    bool waiting;
    bool joining;
} PipeEnd;

typedef struct TaskPipe {
    Task *owner;
    PipeEnd reader, writer;
    uint32_t head, length;
    PipeFileState file;
    uint8_t bytes[PIPE_BYTES];
} TaskPipe;

static TaskPipe pipes[PIPE_COUNT];

static TaskPipe *owned_pipe(Task *owner, int32_t id)
{
    if (id <= 0 || id > PIPE_COUNT || pipes[id - 1].owner != owner) {
        return NULL;
    }
    return &pipes[id - 1];
}

int32_t PipeCreate(void)
{
    kernel_lock();
    for (int32_t i = 0; i < PIPE_COUNT; i++) {
        TaskPipe *pipe = &pipes[i];
        if (pipe->owner == NULL && pipe->reader.task == NULL && pipe->writer.task == NULL) {
            memset(pipe, 0, sizeof(*pipe));
            pipe->owner = sched_current();
            kernel_unlock();
            return i + 1;
        }
    }
    kernel_unlock();
    return KERR_NO_SPACE;
}

static void wake(PipeEnd *end)
{
    if (end->waiting) {
        end->waiting = false;
        sched_ready(end->task);
    }
}

static void wait(PipeEnd *end)
{
    end->waiting = true;
    end->task->entry->state = TASK_BLOCKED;
    Schedule();
}

/* A launch may still owe either endpoint. Releasing the reservation closes only endpoints
 * that were never assigned. A bound endpoint belongs to its task until that task exits. */
static void cancel_end(PipeEnd *end, bool owner_ended)
{
    Task *task = end->task;

    if (task != NULL && (task->pipe_suspended || owner_ended) && !fs_defer_kill(task)) {
        task_release(task, KERR_NOT_FOUND);
    }
}

static void release(TaskPipe *pipe, bool owner_ended)
{
    pipe->reader.joining = false;
    pipe->writer.joining = false;
    pipe->owner = NULL;
    cancel_end(&pipe->reader, owner_ended);
    cancel_end(&pipe->writer, owner_ended);
    if (pipe->reader.task == NULL) {
        pipe->reader.closed = true;
        wake(&pipe->writer);
    }
    if (pipe->writer.task == NULL) {
        pipe->writer.closed = true;
        wake(&pipe->reader);
    }
}

int32_t PipeClose(int32_t id)
{
    kernel_lock();
    TaskPipe *pipe = owned_pipe(sched_current(), id);
    if (pipe != NULL) {
        release(pipe, false);
    }
    kernel_unlock();
    return pipe != NULL ? 0 : KERR_INVALID;
}

bool pipe_bindable(Task *owner, int32_t input, int32_t output)
{
    TaskPipe *in = owned_pipe(owner, input);
    TaskPipe *out = owned_pipe(owner, output);

    return (input == 0 || (in != NULL && in->reader.task == NULL && !in->reader.closed)) &&
           (output == 0 || (out != NULL && out->writer.task == NULL && !out->writer.closed)) &&
           (input == 0 || input != output);
}

void pipe_bind(Task *task, int32_t input, int32_t output)
{
    task->pipe_suspended = input != 0 || output != 0;
    if (input != 0) {
        task->pipe_input = &pipes[input - 1];
        task->pipe_input->reader.task = task;
    }
    if (output != 0) {
        task->pipe_output = &pipes[output - 1];
        task->pipe_output->writer.task = task;
    }
}

int32_t pipe_prepare_file(int32_t input, const TaskArgs *args, PipeFileState **file)
{
    Task *task;
    int32_t result = KERR_INVALID;

    kernel_lock();
    if (input != 0 && pipe_bindable(sched_running, input, 0)) {
        result = task_prepare(&pipe_file_worker, (uint32_t)&pipe_file_worker, "PIPE-FILE",
                              TASK_INTERACTIVE, 0, args, &task);
        if (result >= 0) {
            pipe_bind(task, input, 0);
            task->entry->state = TASK_BLOCKED;
            *file = &task->pipe_input->file;
            result = 0;
        }
    }
    kernel_unlock();
    return result;
}

PipeFileState *pipe_input_file(void)
{
    return &sched_running->pipe_input->file;
}

static void start_end(PipeEnd *end)
{
    if (end->task != NULL && end->task->pipe_suspended) {
        end->task->pipe_suspended = false;
        sched_ready(end->task);
    }
}

void PipeStart(void)
{
    Task *self = sched_current();

    kernel_lock();
    for (int32_t i = 0; i < PIPE_COUNT; i++) {
        if (pipes[i].owner == self) {
            start_end(&pipes[i].reader);
            start_end(&pipes[i].writer);
        }
    }
    kernel_unlock();
}

int32_t PipeWait(int32_t id, bool reader)
{
    Task *self = sched_current();

    kernel_lock();
    TaskPipe *pipe = owned_pipe(self, id);
    if (pipe == NULL) {
        kernel_unlock();
        return KERR_INVALID;
    }
    PipeEnd *end = reader ? &pipe->reader : &pipe->writer;
    if (!end->closed && (end->task == NULL || end->task->pipe_suspended)) {
        kernel_unlock();
        return KERR_INVALID;
    }
    while (!end->closed) {
        end->joining = true;
        self->entry->state = TASK_BLOCKED;
        Schedule();
    }
    int32_t result = end->result;
    kernel_unlock();
    return result;
}

static void end_pipe(TaskPipe *pipe, bool reader, int32_t code)
{
    PipeEnd *end = reader ? &pipe->reader : &pipe->writer;
    PipeEnd *peer = reader ? &pipe->writer : &pipe->reader;
    end->task = NULL;
    end->waiting = false;
    end->closed = true;
    end->result = code;
    wake(peer);
    if (end->joining) {
        end->joining = false;
        sched_ready(pipe->owner);
    }
}

/* A built-in can write one of its own pipes without leaving its shell task. */
int32_t PipeOutput(int32_t id)
{
    Task *self = sched_current();
    int32_t result = KERR_INVALID;

    kernel_lock();
    if (id == 0) {
        TaskPipe *pipe = self->pipe_output;
        if (pipe != NULL && pipe->owner == self) {
            end_pipe(pipe, false, 0);
            self->pipe_output = NULL;
            result = 0;
        }
    } else if (self->pipe_output == NULL && pipe_bindable(self, 0, id)) {
        self->pipe_output = &pipes[id - 1];
        self->pipe_output->writer.task = self;
        result = 0;
    }
    kernel_unlock();
    return result;
}

void pipe_task_end(Task *task, int32_t code)
{
    TaskPipe *in = task->pipe_input;
    TaskPipe *out = task->pipe_output;

    if (in != NULL) {
        end_pipe(in, true, code);
        task->pipe_input = NULL;
    }
    if (out != NULL) {
        end_pipe(out, false, code);
        task->pipe_output = NULL;
    }
    task->pipe_suspended = false;
    for (int32_t i = 0; i < PIPE_COUNT; i++) {
        if (pipes[i].owner == task) {
            release(&pipes[i], true);
        }
    }
}

bool PipeInput(void)
{
    return sched_running != NULL && sched_running->pipe_input != NULL;
}

bool PipeOutputAttached(void)
{
    return sched_running != NULL && sched_running->pipe_output != NULL;
}

bool pipe_ready(void)
{
    kernel_lock();
    TaskPipe *pipe = sched_current()->pipe_input;
    bool ready = pipe->length != 0 || pipe->writer.closed;
    kernel_unlock();
    return ready;
}

int32_t pipe_read(void)
{
    int32_t value = KERR_NOT_FOUND;

    kernel_lock();
    TaskPipe *pipe = sched_current()->pipe_input;
    while (pipe->length == 0 && !pipe->writer.closed) {
        wait(&pipe->reader);
    }
    if (pipe->length != 0) {
        value = pipe->bytes[pipe->head];
        pipe->head = (pipe->head + 1u) % PIPE_BYTES;
        pipe->length--;
        wake(&pipe->writer);
    }
    kernel_unlock();
    return value;
}

void pipe_write(const uint8_t *bytes, uint32_t count, bool string)
{
    uint32_t run = 0;

    kernel_lock();
    TaskPipe *pipe = sched_running->pipe_output;
    while (count != 0 && !pipe->reader.closed) {
        if (string && *bytes == 0) {
            break;
        }
        if (pipe->length == PIPE_BYTES) {
            wait(&pipe->writer);
        } else {
            pipe->bytes[(pipe->head + pipe->length) % PIPE_BYTES] = *bytes++;
            pipe->length++;
            count--;
            wake(&pipe->reader);
            if (++run == PIPE_WRITE_RUN && count != 0) {
                kernel_unlock();
                kernel_lock();
                run = 0;
            }
        }
    }
    kernel_unlock();
}

// SPDX-FileCopyrightText: 2026 Enzo Reyes
// SPDX-License-Identifier: GPL-3.0-or-later
