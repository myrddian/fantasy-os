# Sourced by the tests whose hosts export a disk that cons32-disk then reads (plan D1, task 1).
# Hosts export the 32 MiB medium of peripherals v7, while cons32-disk and the kernel still use
# the 8 MiB FAT v2 geometry. shrink_export checks that an export is 32 MiB with nothing past
# its first 8 MiB and cuts it to 8 MiB in place. Task 2 (FAT v3) removes this file.

shrink_export() {
    if [ "$(wc -c < "$1" | tr -d '[:space:]')" != 33554432 ]; then
        echo "$1: the export is not 32 MiB" >&2
        return 1
    fi
    if [ "$(dd if="$1" bs=1048576 skip=8 2>/dev/null | tr -d '\000' | wc -c | tr -d '[:space:]')" != 0 ]; then
        echo "$1: the export holds data past 8 MiB" >&2
        return 1
    fi
    dd if="$1" of="$1.short" bs=1048576 count=8 2>/dev/null || return 1
    mv "$1.short" "$1"
}
