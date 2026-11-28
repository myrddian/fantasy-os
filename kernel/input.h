#ifndef CONS32_KERNEL_INPUT_H
#define CONS32_KERNEL_INPUT_H

/* Console input inside the kernel (spec/abi/kernel-v5.md#console-input). Each console has a
 * queue of 256 event words, a foreground task, which alone reads the queue, and a home task,
 * which gets the foreground back when the foreground task ends. input_queue.c keeps them;
 * input.c routes the input FIFO to the shown console and has the reading calls. A console is
 * named by its id, 1 to VCON_CAPACITY. Every routine here is called with the kernel lock held. */

#include "vcon.h"

#define INPUT_NO_TASK (-1)
#define INPUT_EVENT_TYPE_SHIFT 24
#define INPUT_EVENT_KEY 1u
#define INPUT_EVENT_POINTER_MOVE 2u
#define INPUT_EVENT_POINTER_BUTTON 3u
#define INPUT_EVENT_CHARACTER 7u

/* input_queue.c: the queues. */
bool input_console_put(int32_t console, uint32_t event);
void input_set_foreground(int32_t console, int32_t task);
void input_adopt(int32_t console, int32_t task);
void input_set_pointer(int32_t console, bool on);
void input_console_reset(int32_t console);
uint32_t input_pending(int32_t console);
bool input_ready(int32_t console, int32_t task, bool characters);
uint32_t input_take(int32_t console);
void input_wait(int32_t task);
void input_wake(int32_t task);

#endif
