#include <unity.h>

#include "hal/board.h"

void setUp() {
}
void tearDown() {
}

/// Das 2,8"-Board ist eine Raum-Bedieneinheit und darf nur einen Heizkreis bedienen.
static void test_small_board_is_single_zone() {
    TEST_ASSERT_EQUAL_UINT8(1, hal::ESP32_2432S028.maxHeatingCircuits());
    TEST_ASSERT_FALSE(hal::ESP32_2432S028.hasPsram);
}

static void test_large_boards_control_four_circuits() {
    TEST_ASSERT_EQUAL_UINT8(4, hal::ESP32_8048S050C.maxHeatingCircuits());
    TEST_ASSERT_EQUAL_UINT8(4, hal::ES3R50T.maxHeatingCircuits());
}

/// GPIO 34 bis 39 können am ESP32 nur lesen und taugen nicht für DHT, DS18B20 oder I2C.
static void test_small_board_sensor_pins_are_bidirectional() {
    TEST_ASSERT_LESS_THAN_INT8(34, hal::ESP32_2432S028.sensorDataPin);
    TEST_ASSERT_LESS_THAN_INT8(34, hal::ESP32_2432S028.sensorSclPin);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_small_board_is_single_zone);
    RUN_TEST(test_large_boards_control_four_circuits);
    RUN_TEST(test_small_board_sensor_pins_are_bidirectional);
    return UNITY_END();
}
