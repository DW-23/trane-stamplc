# Host tests

`test.cpp` tests the CAN JSON reassembler, the transmit encoder (against real 0x641 frames),
JSON helpers, saved state, the status probe logic, alarms and data freshness, and the HcStatus
mapping. The captured frames and messages are in `real_*.h` and `fixtures/`.

`esphome/core/hal.h` and `esphome/core/log.h` are small stubs so the component header compiles
on a PC.

## Run

Needs a C++17 compiler (developed with g++ 14).

```sh
cd tests
g++ -std=c++17 -I. -I../components/trane_zone -o test test.cpp   # or g++-14
./test
```

Expected last line: `all host tests passed`. Warning lines printed before it come from the
deliberately broken test frames.

Compared with the original `hosttest/` folder, the include path points to `components/` and the
test reads `fixtures/north_v8_6_649_msgs.log` (the two "649 msg ok" lines of the original log)
instead of a full device log, which is not included because device logs contain network details.
