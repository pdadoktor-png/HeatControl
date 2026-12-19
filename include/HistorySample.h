#pragma once
#include <Arduino.h>

// RAM record; persistent CSV keeps the original nine columns, new columns appended.
struct HistorySample {
  uint32_t epoch; uint32_t uptime;
  int16_t outside10,room10,boiler10;
  uint8_t flags;
  uint32_t starts, burnerSec, pumpSec;
  int16_t flow10, return10; // INT16_MIN = no valid reading (also used for legacy rows)
};
