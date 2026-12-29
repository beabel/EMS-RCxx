#include <unity.h>

#include "app/display_model.h"

using app::DisplayModel;

namespace {

void expect(DisplayModel model, uint32_t id, uint32_t chipId) {
    TEST_ASSERT_EQUAL_STRING(displayModelName(model), displayModelName(app::detectDisplay(id, chipId)));
}

void test_display_model_from_id() {
    expect(DisplayModel::St7789, 0x858552, 0);
    expect(DisplayModel::St7789, 0x8181B3, 0); // an einem Board gemessen, 0xD3 bleibt ohne Antwort
    expect(DisplayModel::Ili9341, 0x000000, 0x00009341);
    expect(DisplayModel::Ili9341, 0x000000, 0);
    expect(DisplayModel::Ili9341, 0x123456, 0x00009341);
    expect(DisplayModel::St7789, 0x123456, 0); // unbekannt
}

void test_display_model_selection_by_hand() {
    bool         seen[app::kDisplayModels] = {};
    DisplayModel model                     = DisplayModel::St7789;
    for (uint8_t i = 0; i < app::kDisplayModels; i++) {
        seen[static_cast<uint8_t>(model)] = true;
        TEST_ASSERT_TRUE(displayModelName(model)[0]);
        model = nextDisplayModel(model);
    }
    TEST_ASSERT_TRUE(model == DisplayModel::St7789);
    for (const bool one : seen) {
        TEST_ASSERT_TRUE(one);
    }
    TEST_ASSERT_TRUE(isIli9341(DisplayModel::Ili9341Inverted) && isInverted(DisplayModel::Ili9341Inverted));
    TEST_ASSERT_FALSE(isIli9341(DisplayModel::St7789Inverted) || isInverted(DisplayModel::St7789));
}

} // namespace

void run_display_model_tests() {
    RUN_TEST(test_display_model_from_id);
    RUN_TEST(test_display_model_selection_by_hand);
}
