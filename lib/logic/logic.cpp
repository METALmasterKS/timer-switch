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

ButtonState buttonInit(bool down, uint32_t now) {
  return {down, down, down, now, now};  // longFired = down: удержание и отпускание уже «использованы»
}

ButtonEvent buttonUpdate(ButtonState &b, bool down, uint32_t now) {
  if (down != b.lastReading) {
    b.lastReading = down;
    b.lastChangeMs = now;
  }
  if (now - b.lastChangeMs < DEBOUNCE_MS) return BTN_NONE;

  if (down != b.pressed) {
    b.pressed = down;
    if (down) {
      b.pressedAtMs = now;
      b.longFired = false;
      return BTN_NONE;
    }
    return b.longFired ? BTN_NONE : BTN_SHORT;
  }

  if (b.pressed && !b.longFired && now - b.pressedAtMs >= LONG_PRESS_MS) {
    b.longFired = true;
    return BTN_LONG;
  }
  return BTN_NONE;
}

Action buttonAction(State s, ButtonEvent e) {
  if (e == BTN_NONE) return ACT_NONE;
  switch (s) {
    case IDLE:     return ACT_START;
    case CHARGING: return e == BTN_LONG ? ACT_STOP : ACT_ENTER_ADD;
    case ADDING:   return e == BTN_LONG ? ACT_STOP : ACT_APPLY_ADD;
    case DONE:     return ACT_TO_IDLE;
  }
  return ACT_NONE;
}

bool addTimedOut(const ButtonState &b, uint32_t now, uint32_t lastActivityMs, uint32_t timeoutMs) {
  return !b.lastReading && !b.pressed && now - lastActivityMs >= timeoutMs;
}
