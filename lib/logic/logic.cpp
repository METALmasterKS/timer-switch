#include "logic.h"

uint8_t potStep(uint16_t adc, uint8_t count, uint8_t current) {
  uint8_t raw = (uint32_t)adc * count / 1024;
  if (current >= count || raw == current) return raw;
  // Новый шаг принимается, только если ручка ушла за границы текущего с запасом
  int32_t lo = (int32_t)current * 1024 / count - POT_HYST;
  int32_t hi = (int32_t)(current + 1) * 1024 / count + POT_HYST;
  return (adc < lo || adc >= hi) ? raw : current;
}

uint32_t cappedAdd(uint32_t a, uint32_t b, uint32_t cap) {
  return (b >= cap - a) ? cap : a + b;
}
