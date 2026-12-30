#include <unity.h>

void run_safety_guard_tests();
void run_core_logic_tests();
void run_heat_curve_tests();
void run_connection_tests();
void run_web_tests();
void run_display_model_tests();
void run_demo_tests();
void run_heat_plan_tests();
void run_program_job_tests();

void setUp() {
}
void tearDown() {
}

int main() {
    UNITY_BEGIN();
    run_safety_guard_tests();
    run_core_logic_tests();
    run_heat_curve_tests();
    run_connection_tests();
    run_web_tests();
    run_display_model_tests();
    run_demo_tests();
    run_heat_plan_tests();
    run_program_job_tests();
    return UNITY_END();
}
