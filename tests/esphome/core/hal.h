#pragma once
#include <cstdint>
inline uint32_t millis() { static uint32_t t = 1000; return t += 10; }
namespace esphome { using ::millis; }
