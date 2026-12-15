// =========================================================================
// FILE: 02_UI_Callbacks.ino
// PURPOSE: LVGL event callbacks for Settings and App action buttons.
//          Callbacks only update local UI or set async flags so the LVGL
//          render thread is never blocked by network calls.
// =========================================================================

// --- SETTINGS CALLBACKS ---

void scan_btn_cb(lv_event_t *e)
{
    lv_label_set_text(wifi_status_lbl, "Status: Scanning 2.4 GHz...");
    req_wifi_scan = true;
}

void connect_btn_cb(lv_event_t *e)
{
    char ssid_buf[64] = {0};
    lv_dropdown_get_selected_str(wifi_dropdown, ssid_buf, sizeof(ssid_buf));
    target_ssid = String(ssid_buf);
    target_pass = String(lv_textarea_get_text(wifi_pass_ta));

    if (wifi_kb != nullptr) lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text_fmt(wifi_status_lbl, "Status: Connecting to %s...", target_ssid.c_str());
    req_wifi_connect = true;
}

void forget_btn_cb(lv_event_t *e)
{
    prefs.begin("dash_wifi", false);
    prefs.clear();
    prefs.end();
    WiFi.disconnect(true);
    lv_textarea_set_text(wifi_pass_ta, "");
    lv_label_set_text(wifi_status_lbl, "Status: Saved Wi-Fi forgotten & disconnected.");
}

void toggle_pass_cb(lv_event_t *e)
{
    bool hidden = lv_textarea_get_password_mode(wifi_pass_ta);
    lv_textarea_set_password_mode(wifi_pass_ta, !hidden);
}

void pass_ta_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) {
        lv_keyboard_set_textarea(wifi_kb, wifi_pass_ta);
        lv_obj_clear_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(wifi_kb);
    } else if (code == LV_EVENT_READY || code == LV_EVENT_CANCEL) {
        lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
    }
}

void unit_switch_cb(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    use_metric = lv_obj_has_state(sw, LV_STATE_CHECKED);

    prefs.begin("dash_cfg", false);
    prefs.putBool("metric", use_metric);
    prefs.end();

    lv_label_set_text(unit_lbl, use_metric ? "Units: Metric (C, km/h)" : "Units: Imperial (F, mph)");
    update_telemetry_text();
    if (WiFi.status() == WL_CONNECTED) req_weather_fetch = true;
}

void bright_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    int val = lv_slider_get_value(sl);
    lv_label_set_text_fmt(bright_lbl, "Brightness: %d%%", val);

    // Software dimmer via translucent black overlay on top layer
    if (val >= 100) {
        lv_obj_add_flag(dim_overlay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(dim_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_opa_t opa = (lv_opa_t)map(val, 100, 20, 0, 200);
        lv_obj_set_style_bg_opa(dim_overlay, opa, 0);
    }
}

// --- APP ACTION CALLBACKS ---

void map_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(map_status_lbl, "Fetching live map image...");
    req_map_fetch = true;
}

void map_zoom_cb(lv_event_t *e)
{
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    map_zoom = constrain(map_zoom + delta, 5, 18);
    lv_label_set_text_fmt(map_status_lbl, "Zoom %d - Fetching...", map_zoom);
    req_map_fetch = true;
}

void spotify_btn_cb(lv_event_t *e)
{
    int cmd = (int)(intptr_t)lv_event_get_user_data(e);
    if (cmd == 2) {
        spotify_playing = !spotify_playing;
        lv_label_set_text(spot_play_lbl, spotify_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    }
    req_spotify_cmd = cmd;
}

void weather_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(weather_now_lbl, "Fetching live weather...");
    req_weather_fetch = true;
}

void browser_test_cb(lv_event_t *e)
{
    lv_label_set_text(browser_body_lbl, "Sending HTTP GET to api.ipify.org...");
    req_browser_fetch = true;
}

void news_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(news_body_lbl, "Fetching latest headlines...");
    req_news_fetch = true;
}