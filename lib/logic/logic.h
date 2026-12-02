#pragma once
// Чистая логика без Arduino — тестируется на компьютере: pio test -e native
#include <stdint.h>

const uint16_t POT_HYST = 8;  // запас гистерезиса ручки, отсчёты АЦП

// Шаг ручки 0…count-1 по значению АЦП 0…1023; current >= count — без гистерезиса
uint8_t potStep(uint16_t adc, uint8_t count, uint8_t current);

// min(a + b, cap) без переполнения, при a <= cap
uint32_t cappedAdd(uint32_t a, uint32_t b, uint32_t cap);

const uint32_t DEBOUNCE_MS   = 30;    // антидребезг
const uint32_t LONG_PRESS_MS = 1000;  // удержание

enum ButtonEvent : uint8_t { BTN_NONE, BTN_SHORT, BTN_LONG };

// Состояние кнопки; {} — отпущена
struct ButtonState {
  bool lastReading;       // сырое чтение, true — нажата
  bool pressed;           // устоявшееся состояние
  bool longFired;         // удержание уже сработало в этом нажатии
  uint32_t lastChangeMs;  // когда менялось сырое чтение
  uint32_t pressedAtMs;   // когда нажатие устоялось
};

// Начальное состояние; кнопка, нажатая при включении, не даёт событий до отпускания
ButtonState buttonInit(bool down, uint32_t now);

// Одно событие на нажатие: BTN_LONG через 1 с удержания, иначе BTN_SHORT при отпускании
ButtonEvent buttonUpdate(ButtonState &b, bool down, uint32_t now);

enum State : uint8_t { IDLE, CHARGING, ADDING, DONE };
enum Action : uint8_t { ACT_NONE, ACT_START, ACT_STOP, ACT_ENTER_ADD, ACT_APPLY_ADD, ACT_TO_IDLE };

// Что делать по событию кнопки: нажатие запускает и открывает меню добавления, удержание останавливает
Action buttonAction(State s, ButtonEvent e);

// Прошло timeoutMs с последнего действия, и кнопка не нажата и не отпускается
bool addTimedOut(const ButtonState &b, uint32_t now, uint32_t lastActivityMs, uint32_t timeoutMs);
