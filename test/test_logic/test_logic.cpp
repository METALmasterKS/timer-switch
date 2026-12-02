#include <unity.h>
#include <logic.h>

void setUp() {}
void tearDown() {}

// Крайние положения ручки дают первый и последний шаг
void test_pot_step_extremes() {
  TEST_ASSERT_EQUAL_UINT8(0,  potStep(0,    36, 255));
  TEST_ASSERT_EQUAL_UINT8(35, potStep(1023, 36, 255));
  TEST_ASSERT_EQUAL_UINT8(0,  potStep(0,    37, 255));
  TEST_ASSERT_EQUAL_UINT8(36, potStep(1023, 37, 255));
}

// Около границы шагов 0|1 (≈28 при count=36) значение держится, за запасом — меняется
void test_pot_step_hysteresis() {
  TEST_ASSERT_EQUAL_UINT8(0, potStep(30, 36, 0));
  TEST_ASSERT_EQUAL_UINT8(1, potStep(40, 36, 0));
  TEST_ASSERT_EQUAL_UINT8(1, potStep(24, 36, 1));
  TEST_ASSERT_EQUAL_UINT8(0, potStep(15, 36, 1));
}

// Сумма ограничена сверху (6 ч в мс)
void test_capped_add() {
  TEST_ASSERT_EQUAL_UINT32(5400000,  cappedAdd(3600000,  1800000,  21600000));
  TEST_ASSERT_EQUAL_UINT32(21600000, cappedAdd(18000000, 7200000,  21600000));
  TEST_ASSERT_EQUAL_UINT32(21600000, cappedAdd(21600000, 21600000, 21600000));
  TEST_ASSERT_EQUAL_UINT32(0,        cappedAdd(0, 0, 21600000));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_pot_step_extremes);
  RUN_TEST(test_pot_step_hysteresis);
  RUN_TEST(test_capped_add);
  return UNITY_END();
}
