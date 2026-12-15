// =========================================================================
// FILE: 04_CAN_Telemetry.ino
// PURPOSE: Parses decoded CAN telemetry strings from the Pico 2W and
//          formats them onto the LVGL Telemetry page.
// =========================================================================

// Updates the Telemetry page label. Must be called while holding esp_lv_adapter_lock().
void update_telemetry_text()
{
    if (telem_body_lbl == nullptr) return;

    bool link_active = (last_can_ms > 0) && ((millis() - last_can_ms) < 2000);
    const char *status_tag = link_active ? "LIVE (CAN 500 kbps)" : "WAITING FOR PICO UART...";

    char buf[320];
    if (use_metric) {
        snprintf(buf, sizeof(buf),
            "Live Vehicle Telemetry  [%s]\n\n"
            "Speed:     %d km/h\n"
            "RPM:       %d rpm\n"
            "Coolant:   %d C\n"
            "Intake:    %d C\n"
            "Load:      %d %%\n"
            "Throttle:  %d %%\n"
            "Battery:   %.1f V",
            status_tag, can_speed_kmh, can_rpm, can_coolant_c,
            can_intake_c, can_engine_load, can_throttle, can_batt_v);
    } else {
        int speed_mph = (int)(can_speed_kmh * 0.621371f + 0.5f);
        int coolant_f = (int)(can_coolant_c * 1.8f + 32.0f + 0.5f);
        int intake_f  = (int)(can_intake_c  * 1.8f + 32.0f + 0.5f);
        snprintf(buf, sizeof(buf),
            "Live Vehicle Telemetry  [%s]\n\n"
            "Speed:     %d mph\n"
            "RPM:       %d rpm\n"
            "Coolant:   %d F\n"
            "Intake:    %d F\n"
            "Load:      %d %%\n"
            "Throttle:  %d %%\n"
            "Battery:   %.1f V",
            status_tag, speed_mph, can_rpm, coolant_f,
            intake_f, can_engine_load, can_throttle, can_batt_v);
    }
    lv_label_set_text(telem_body_lbl, buf);
}

// Expected packet: "SPD:51,RPM:2075,COOL:77,BAT:14.1,LOAD:42,IAT:28,THR:35"
void parse_can_telemetry_line(const String &line)
{
    int spd = 0, rpm = 0, cool = 0, load = 0, iat = 0, thr = 0;
    float bat = 0.0f;

    if (sscanf(line.c_str(), "SPD:%d,RPM:%d,COOL:%d,BAT:%f,LOAD:%d,IAT:%d,THR:%d",
               &spd, &rpm, &cool, &bat, &load, &iat, &thr) == 7) {
        can_speed_kmh   = spd;
        can_rpm         = rpm;
        can_coolant_c   = cool;
        can_batt_v      = bat;
        can_engine_load = load;
        can_intake_c    = iat;
        can_throttle    = thr;
        last_can_ms     = millis();

        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        update_telemetry_text();
        esp_lv_adapter_unlock();
    }
}