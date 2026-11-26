// error: holyc_device.HC:7:12: error: device 'NO_ADDR' needs an address: device T NAME @ ADDR;
// error: holyc_device.HC:8:25: error: device address 0xf0056002 is not aligned for its type
// error: holyc_device.HC:9:12: error: device 'Fn' cannot be a function
// error: holyc_device.HC:10:12: error: device 'INIT' cannot have an initializer
// error: holyc_device.HC:11:18: error: device address is not an integer constant
// Malformed device declarations. Positions: the name, or the address expression.
device U32 NO_ADDR;
device U32 MISALIGNED @ 0xF0056002;
device U32 Fn() @ 0xF0056000;
device U32 INIT = 3 @ 0xF0056000;
device U32 VAR @ NO_ADDR;
