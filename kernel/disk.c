#include "fs.h"

/* The block medium driver (spec/devices/mmio-v9.md#block-medium). Each call is one sector
 * command, polled to completion with interrupts held off, so a task switch never splits a
 * command. Before the command it waits out a transfer that is still busy and acknowledges a
 * complete or invalid status that an earlier command left, for example one whose task trapped
 * before it acknowledged. So a command always starts from the idle status. The sector buffer is
 * bus ERROR while busy, so it is touched only while the status is not busy. */

enum { DISK_IDLE, DISK_BUSY, DISK_COMPLETE, DISK_INVALID };
enum { COMMAND_ACKNOWLEDGE, COMMAND_READ, COMMAND_WRITE };

#define POLL_LIMIT 4096u /* a transfer completes on its 32nd edge */
#define SECTOR_WORDS 128u /* SECTOR_BYTES / 4, written out: cons32cc folds no constants */

static volatile uint32_t *const buffer = (volatile uint32_t *)CONS32_DISK_BUFFER;

/* Polls while the disk is busy and returns the status it ends with. */
static uint32_t settle(void)
{
    uint32_t status = *CONS32_DISK_STATUS;
    uint32_t polls;

    for (polls = 0; status == DISK_BUSY && polls < POLL_LIMIT; polls++) {
        status = *CONS32_DISK_STATUS;
    }
    return status;
}

/* Brings the disk to the idle status, acknowledging what an earlier command left. Each command
 * also ends with it, so a status is left behind only by a command that never finished. */
static int32_t make_idle(void)
{
    uint32_t status = settle();

    if (status == DISK_BUSY) {
        return KERR_IO;
    }
    if (status != DISK_IDLE) {
        *CONS32_DISK_COMMAND = COMMAND_ACKNOWLEDGE;
    }
    return 0;
}

/* Runs command on lba from the idle status and waits for it to complete. */
static int32_t transfer(uint32_t lba, uint32_t command)
{
    *CONS32_DISK_LBA = lba;
    *CONS32_DISK_COMMAND = command;
    return settle() == DISK_COMPLETE ? 0 : KERR_IO;
}

int32_t disk_read(uint32_t lba, Sector *sector)
{
    int32_t result;
    uint32_t i;

    kernel_lock();
    result = make_idle();
    if (result == 0) {
        result = transfer(lba, COMMAND_READ);
    }
    if (result == 0) {
        for (i = 0; i < SECTOR_WORDS; i++) {
            sector->words[i] = buffer[i];
        }
    }
    make_idle();
    kernel_unlock();
    return result;
}

int32_t disk_write(uint32_t lba, const Sector *sector)
{
    int32_t result;
    uint32_t i;

    kernel_lock();
    result = make_idle();
    if (result == 0) {
        for (i = 0; i < SECTOR_WORDS; i++) {
            buffer[i] = sector->words[i];
        }
        result = transfer(lba, COMMAND_WRITE);
    }
    make_idle();
    kernel_unlock();
    return result;
}

/* The medium's size in sectors, its read-only SECTORS register. */
uint32_t disk_sectors(void)
{
    return *CONS32_DISK_SECTORS;
}
