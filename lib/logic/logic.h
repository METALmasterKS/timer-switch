#pragma once
// Чистая логика без Arduino — тестируется на компьютере: pio test -e native
#include <stdint.h>

const uint16_t POT_HYST = 8;  // запас гистерезиса ручки, отсчёты АЦП

// Шаг ручки 0…count-1 по значению АЦП 0…1023; current >= count — без гистерезиса
uint8_t potStep(uint16_t adc, uint8_t count, uint8_t current);

// min(a + b, cap) без переполнения, при a <= cap
uint32_t cappedAdd(uint32_t a, uint32_t b, uint32_t cap);
