// A device declaration in a C file: the '@' is the HolyC32 construct, found by the preprocessor
// (which stops the compile), so this is the only error.
// error: dialect_leak_device.c:5:27: error: '@' is HolyC32 (device declarations); C has no fixed-address declarations, use a volatile pointer or compile with -HC
int a;
device unsigned TEXT_MODE @ 0xF0056000;
