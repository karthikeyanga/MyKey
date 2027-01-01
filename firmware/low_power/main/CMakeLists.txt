set(sketch "../../stage3_mouse")
idf_component_register(
    SRCS "controller.cpp" "${sketch}/hid.cpp" "${sketch}/sleep_check.cpp"
         "${sketch}/power_settings.cpp" "${sketch}/connected_power.cpp"
         "${sketch}/control_settings.cpp" "${sketch}/settings_service.cpp"
         "${sketch}/feedback_settings.cpp" "${sketch}/status_led.cpp" "${sketch}/keyboard_profiles.cpp"
         "${sketch}/battery_sense.cpp"
    INCLUDE_DIRS "${sketch}"
    REQUIRES esp_driver_gpio esp_hw_support esp_pm
)
