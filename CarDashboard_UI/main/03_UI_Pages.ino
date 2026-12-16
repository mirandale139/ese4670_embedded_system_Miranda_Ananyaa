// =========================================================================
// FILE: 03_UI_Pages.ino
// PURPOSE: Builds the 800x480 LVGL dashboard UI (Home 4x2 grid, left dock,
//          all 8 app pages, persistent status bar, HUD, and dimmer).
// =========================================================================

lv_obj_t *create_app_page(lv_obj_t *parent, const AppMeta &app)
{
    lv_obj_t *page = lv_obj_create(parent);
    lv_obj_set_size(page, 720, 480);
    lv_obj_set_pos(page, 80, 0);
    lv_obj_set_style_bg_color(page, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(page, 0, 0);
    lv_obj_set_style_radius(page, 0, 0);
    lv_obj_set_style_pad_all(page, 20, 0);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(page, LV_OBJ_FLAG_HIDDEN);

    // Page Title
    lv_obj_t *header = lv_label_create(page);
    lv_label_set_text_fmt(header, "%s  %s", app.icon, app.name);
    lv_obj_set_style_text_color(header, lv_color_hex(app.accent_hex), 0);
    lv_obj_set_style_text_font(header, &lv_font_montserrat_28, 0);
    lv_obj_align(header, LV_ALIGN_TOP_LEFT, 0, 0);

    // Main Card Container
    lv_obj_t *card = lv_obj_create(page);
    lv_obj_set_size(card, 680, 375);
    lv_obj_align(card, LV_ALIGN_TOP_LEFT, 0, 48);
    lv_obj_set_style_bg_color(card, lv_color_hex(0x0F141E), 0);
    lv_obj_set_style_border_color(card, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 16, 0);

    // --- TELEMETRY PAGE ---
    if (app.id == PAGE_TELEMETRY) {
        telem_body_lbl = lv_label_create(card);
        lv_obj_set_style_text_color(telem_body_lbl, lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(telem_body_lbl, &lv_font_montserrat_24, 0);
        lv_obj_align(telem_body_lbl, LV_ALIGN_TOP_LEFT, 12, 12);
        update_telemetry_text();
        return page;
    }

    // --- MAP PAGE ---
    if (app.id == PAGE_MAP) {
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *map_clip = lv_obj_create(card);
        lv_obj_set_size(map_clip, 640, 280);
        lv_obj_align(map_clip, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_pad_all(map_clip, 0, 0);
        lv_obj_set_style_border_width(map_clip, 0, 0);
        lv_obj_set_style_radius(map_clip, 8, 0);
        lv_obj_set_style_bg_color(map_clip, lv_color_hex(0x0B0F17), 0);
        lv_obj_clear_flag(map_clip, LV_OBJ_FLAG_SCROLLABLE);

        map_img_obj = lv_img_create(map_clip);
        lv_obj_center(map_img_obj);

        // Center blue location marker + halo
        lv_obj_t *loc_halo = lv_obj_create(map_clip);
        lv_obj_set_size(loc_halo, 32, 32);
        lv_obj_center(loc_halo);
        lv_obj_set_style_radius(loc_halo, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(loc_halo, lv_color_hex(0x3B82F6), 0);
        lv_obj_set_style_bg_opa(loc_halo, LV_OPA_30, 0);
        lv_obj_set_style_border_width(loc_halo, 0, 0);
        lv_obj_clear_flag(loc_halo, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *loc_dot = lv_obj_create(loc_halo);
        lv_obj_set_size(loc_dot, 14, 14);
        lv_obj_center(loc_dot);
        lv_obj_set_style_radius(loc_dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(loc_dot, lv_color_hex(0x2563EB), 0);
        lv_obj_set_style_border_color(loc_dot, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_width(loc_dot, 2, 0);
        lv_obj_clear_flag(loc_dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t *attr_lbl = lv_label_create(map_clip);
        lv_label_set_text(attr_lbl, "Geoapify | OSM");
        lv_obj_set_style_text_color(attr_lbl, lv_color_hex(0x94A3B8), 0);
        lv_obj_set_style_text_font(attr_lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_bg_color(attr_lbl, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(attr_lbl, LV_OPA_50, 0);
        lv_obj_set_style_pad_hor(attr_lbl, 4, 0);
        lv_obj_align(attr_lbl, LV_ALIGN_BOTTOM_RIGHT, -4, -2);

        map_status_lbl = lv_label_create(card);
        lv_label_set_text(map_status_lbl, "Tap Refresh to load static map over Wi-Fi.");
        lv_obj_set_style_text_color(map_status_lbl, lv_color_hex(0xE2E8F0), 0);
        lv_obj_set_style_text_font(map_status_lbl, &lv_font_montserrat_18, 0);
        lv_obj_align(map_status_lbl, LV_ALIGN_CENTER, 0, -20);

        lv_obj_t *btn_ref = lv_btn_create(card);
        lv_obj_set_size(btn_ref, 140, 42);
        lv_obj_align(btn_ref, LV_ALIGN_BOTTOM_LEFT, 6, -4);
        lv_obj_set_style_bg_color(btn_ref, lv_color_hex(0x16A34A), 0);
        lv_obj_add_event_cb(btn_ref, map_refresh_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *lr = lv_label_create(btn_ref);
        lv_label_set_text(lr, LV_SYMBOL_REFRESH " Refresh");
        lv_obj_center(lr);

        lv_obj_t *btn_zin = lv_btn_create(card);
        lv_obj_set_size(btn_zin, 56, 42);
        lv_obj_align(btn_zin, LV_ALIGN_BOTTOM_RIGHT, -70, -4);
        lv_obj_add_event_cb(btn_zin, map_zoom_cb, LV_EVENT_CLICKED, (void *)1);
        lv_obj_t *lzi = lv_label_create(btn_zin);
        lv_label_set_text(lzi, LV_SYMBOL_PLUS);
        lv_obj_center(lzi);

        lv_obj_t *btn_zout = lv_btn_create(card);
        lv_obj_set_size(btn_zout, 56, 42);
        lv_obj_align(btn_zout, LV_ALIGN_BOTTOM_RIGHT, -6, -4);
        lv_obj_add_event_cb(btn_zout, map_zoom_cb, LV_EVENT_CLICKED, (void *)-1);
        lv_obj_t *lzo = lv_label_create(btn_zout);
        lv_label_set_text(lzo, LV_SYMBOL_MINUS);
        lv_obj_center(lzo);
        return page;
    }

    // --- SPOTIFY PAGE ---
    if (app.id == PAGE_SPOTIFY) {
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        spot_track_lbl = lv_label_create(card);
        lv_label_set_text(spot_track_lbl, "Midnight Drive");
        lv_obj_set_style_text_color(spot_track_lbl, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_text_font(spot_track_lbl, &lv_font_montserrat_28, 0);
        lv_obj_align(spot_track_lbl, LV_ALIGN_TOP_MID, 0, 20);
        lv_obj_set_width(spot_track_lbl, 600);
        lv_label_set_long_mode(spot_track_lbl, LV_LABEL_LONG_SCROLL_CIRCULAR);
        lv_obj_set_style_text_align(spot_track_lbl, LV_TEXT_ALIGN_CENTER, 0);

        spot_artist_lbl = lv_label_create(card);
        lv_label_set_text(spot_artist_lbl, "Spotify Remote Ready");
        lv_obj_set_style_text_color(spot_artist_lbl, lv_color_hex(0x94A3B8), 0);
        lv_obj_set_style_text_font(spot_artist_lbl, &lv_font_montserrat_18, 0);
        lv_obj_align(spot_artist_lbl, LV_ALIGN_TOP_MID, 0, 62);

        spot_bar = lv_bar_create(card);
        lv_obj_set_size(spot_bar, 540, 12);
        lv_obj_align(spot_bar, LV_ALIGN_CENTER, 0, -10);
        lv_bar_set_value(spot_bar, 35, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(spot_bar, lv_color_hex(0x1DB954), LV_PART_INDICATOR);

        const char *syms[3] = { LV_SYMBOL_PREV, LV_SYMBOL_PLAY, LV_SYMBOL_NEXT };
        int x_offs[3] = { -110, 0, 110 };
        for (int i = 0; i < 3; i++) {
            lv_obj_t *b = lv_btn_create(card);
            lv_obj_set_size(b, (i == 1) ? 84 : 68, (i == 1) ? 84 : 68);
            lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(b, lv_color_hex((i == 1) ? 0x1DB954 : 0x1E293B), 0);
            lv_obj_align(b, LV_ALIGN_CENTER, x_offs[i], 70);
            lv_obj_add_event_cb(b, spotify_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i + 1));
            lv_obj_t *l = lv_label_create(b);
            lv_label_set_text(l, syms[i]);
            lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
            lv_obj_center(l);
            if (i == 1) spot_play_lbl = l;
        }

        spot_status_lbl = lv_label_create(card);
        lv_label_set_text(spot_status_lbl, "Tip: Add SPOTIFY_TOKEN in code for live API control");
        lv_obj_set_style_text_color(spot_status_lbl, lv_color_hex(0x64748B), 0);
        lv_obj_set_style_text_font(spot_status_lbl, &lv_font_montserrat_14, 0);
        lv_obj_align(spot_status_lbl, LV_ALIGN_BOTTOM_MID, 0, -6);
        return page;
    }

    // --- WEATHER PAGE ---
    if (app.id == PAGE_WEATHER) {
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

        weather_now_lbl = lv_label_create(card);
        lv_label_set_text(weather_now_lbl, "Connect to Wi-Fi in Settings.\nWeather auto-refreshes every 15 min.");
        lv_obj_set_style_text_color(weather_now_lbl, lv_color_hex(0xF8FAFC), 0);
        lv_obj_set_style_text_font(weather_now_lbl, &lv_font_montserrat_24, 0);
        lv_obj_align(weather_now_lbl, LV_ALIGN_TOP_LEFT, 10, 6);

        for (int i = 0; i < 4; i++) {
            lv_obj_t *hc = lv_obj_create(card);
            lv_obj_set_size(hc, 148, 125);
            lv_obj_set_pos(hc, 8 + i * 158, 145);
            lv_obj_set_style_bg_color(hc, lv_color_hex(0x162032), 0);
            lv_obj_set_style_border_color(hc, lv_color_hex(0x38BDF8), 0);
            lv_obj_set_style_border_width(hc, 1, 0);
            lv_obj_set_style_radius(hc, 12, 0);
            lv_obj_clear_flag(hc, LV_OBJ_FLAG_SCROLLABLE);

            weather_hour_lbls[i] = lv_label_create(hc);
            lv_label_set_text_fmt(weather_hour_lbls[i], "+%dh\n--\n--", i + 1);
            lv_obj_set_style_text_color(weather_hour_lbls[i], lv_color_hex(0xE2E8F0), 0);
            lv_obj_set_style_text_font(weather_hour_lbls[i], &lv_font_montserrat_18, 0);
            lv_obj_center(weather_hour_lbls[i]);
        }

        lv_obj_t *btn = lv_btn_create(card);
        lv_obj_set_size(btn, 180, 44);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 8, -4);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x0284C7), 0);
        lv_obj_add_event_cb(btn, weather_refresh_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *bl = lv_label_create(btn);
        lv_label_set_text(bl, LV_SYMBOL_REFRESH " Refresh");
        lv_obj_center(bl);
        return page;
    }

    // --- BROWSER PAGE ---
    if (app.id == PAGE_BROWSER) {
        browser_body_lbl = lv_label_create(card);
        lv_label_set_text(browser_body_lbl, "HTTP Connectivity Test\n\nTap below to verify live internet access.");
        lv_obj_set_style_text_color(browser_body_lbl, lv_color_hex(0xE2E8F0), 0);
        lv_obj_set_style_text_font(browser_body_lbl, &lv_font_montserrat_18, 0);
        lv_obj_align(browser_body_lbl, LV_ALIGN_TOP_LEFT, 10, 10);

        lv_obj_t *btn = lv_btn_create(card);
        lv_obj_set_size(btn, 200, 46);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 10, -8);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x7E22CE), 0);
        lv_obj_add_event_cb(btn, browser_test_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *bl = lv_label_create(btn);
        lv_label_set_text(bl, LV_SYMBOL_WIFI " Test HTTP GET");
        lv_obj_center(bl);
        return page;
    }

    // --- NEWS PAGE ---
    if (app.id == PAGE_NEWS) {
        news_body_lbl = lv_label_create(card);
        lv_label_set_long_mode(news_body_lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(news_body_lbl, 620);
        lv_label_set_text(news_body_lbl, "Tap Refresh to load top world headlines over Wi-Fi.");
        lv_obj_set_style_text_color(news_body_lbl, lv_color_hex(0xE2E8F0), 0);
        lv_obj_set_style_text_font(news_body_lbl, &lv_font_montserrat_18, 0);
        lv_obj_align(news_body_lbl, LV_ALIGN_TOP_LEFT, 8, 8);

        lv_obj_t *btn = lv_btn_create(card);
        lv_obj_set_size(btn, 180, 44);
        lv_obj_align(btn, LV_ALIGN_BOTTOM_LEFT, 8, -4);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0xD97706), 0);
        lv_obj_add_event_cb(btn, news_refresh_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *bl = lv_label_create(btn);
        lv_label_set_text(bl, LV_SYMBOL_REFRESH " Fetch News");
        lv_obj_center(bl);
        return page;
    }

    // --- SETTINGS PAGE ---
    if (app.id == PAGE_SETTINGS) {
        lv_obj_set_scroll_dir(card, LV_DIR_VER);

        lv_obj_t *w_title = lv_label_create(card);
        lv_label_set_text(w_title, "Wi-Fi (Auto-Saves to Flash)");
        lv_obj_set_style_text_color(w_title, lv_color_hex(0x38BDF8), 0);
        lv_obj_set_style_text_font(w_title, &lv_font_montserrat_18, 0);
        lv_obj_set_pos(w_title, 8, 4);

        wifi_dropdown = lv_dropdown_create(card);
        lv_dropdown_set_options(wifi_dropdown, "Tap Scan to find 2.4 GHz Wi-Fi");
        lv_obj_set_width(wifi_dropdown, 380);
        lv_obj_set_pos(wifi_dropdown, 8, 34);

        lv_obj_t *scan_btn = lv_btn_create(card);
        lv_obj_set_size(scan_btn, 110, 40);
        lv_obj_set_pos(scan_btn, 400, 34);
        lv_obj_set_style_bg_color(scan_btn, lv_color_hex(0x2563EB), 0);
        lv_obj_add_event_cb(scan_btn, scan_btn_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *sl = lv_label_create(scan_btn);
        lv_label_set_text(sl, "Scan");
        lv_obj_center(sl);

        lv_obj_t *fgt_btn = lv_btn_create(card);
        lv_obj_set_size(fgt_btn, 110, 40);
        lv_obj_set_pos(fgt_btn, 520, 34);
        lv_obj_set_style_bg_color(fgt_btn, lv_color_hex(0xDC2626), 0);
        lv_obj_add_event_cb(fgt_btn, forget_btn_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *fl = lv_label_create(fgt_btn);
        lv_label_set_text(fl, "Forget");
        lv_obj_center(fl);

        wifi_pass_ta = lv_textarea_create(card);
        lv_textarea_set_one_line(wifi_pass_ta, true);
        lv_textarea_set_password_mode(wifi_pass_ta, true);
        lv_textarea_set_placeholder_text(wifi_pass_ta, "Wi-Fi Password...");
        lv_obj_set_width(wifi_pass_ta, 320);
        lv_obj_set_pos(wifi_pass_ta, 8, 86);
        lv_obj_add_event_cb(wifi_pass_ta, pass_ta_cb, LV_EVENT_ALL, nullptr);

        lv_obj_t *eye_btn = lv_btn_create(card);
        lv_obj_set_size(eye_btn, 52, 40);
        lv_obj_set_pos(eye_btn, 336, 86);
        lv_obj_set_style_bg_color(eye_btn, lv_color_hex(0x334155), 0);
        lv_obj_add_event_cb(eye_btn, toggle_pass_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *el = lv_label_create(eye_btn);
        lv_label_set_text(el, LV_SYMBOL_EYE_OPEN);
        lv_obj_center(el);

        lv_obj_t *conn_btn = lv_btn_create(card);
        lv_obj_set_size(conn_btn, 230, 40);
        lv_obj_set_pos(conn_btn, 400, 86);
        lv_obj_set_style_bg_color(conn_btn, lv_color_hex(0x10B981), 0);
        lv_obj_add_event_cb(conn_btn, connect_btn_cb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t *cl = lv_label_create(conn_btn);
        lv_label_set_text(cl, LV_SYMBOL_WIFI " Connect & Save");
        lv_obj_center(cl);

        wifi_status_lbl = lv_label_create(card);
        lv_label_set_text(wifi_status_lbl, "Status: Disconnected");
        lv_obj_set_style_text_color(wifi_status_lbl, lv_color_hex(0x94A3B8), 0);
        lv_obj_set_style_text_font(wifi_status_lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_pos(wifi_status_lbl, 8, 136);

        unit_lbl = lv_label_create(card);
        lv_label_set_text(unit_lbl, use_metric ? "Units: Metric (C, km/h)" : "Units: Imperial (F, mph)");
        lv_obj_set_style_text_color(unit_lbl, lv_color_hex(0xF8FAFC), 0);
        lv_obj_set_style_text_font(unit_lbl, &lv_font_montserrat_18, 0);
        lv_obj_set_pos(unit_lbl, 8, 180);

        lv_obj_t *unit_sw = lv_switch_create(card);
        lv_obj_set_pos(unit_sw, 300, 178);
        if (use_metric) lv_obj_add_state(unit_sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(unit_sw, unit_switch_cb, LV_EVENT_VALUE_CHANGED, nullptr);

        bright_lbl = lv_label_create(card);
        lv_label_set_text(bright_lbl, "Brightness: 100%");
        lv_obj_set_style_text_color(bright_lbl, lv_color_hex(0xF8FAFC), 0);
        lv_obj_set_style_text_font(bright_lbl, &lv_font_montserrat_18, 0);
        lv_obj_set_pos(bright_lbl, 8, 236);

        lv_obj_t *b_slider = lv_slider_create(card);
        lv_slider_set_range(b_slider, 20, 100);
        lv_slider_set_value(b_slider, 100, LV_ANIM_OFF);
        lv_obj_set_width(b_slider, 360);
        lv_obj_set_pos(b_slider, 220, 242);
        lv_obj_add_event_cb(b_slider, bright_slider_cb, LV_EVENT_VALUE_CHANGED, nullptr);

        wifi_kb = lv_keyboard_create(lv_layer_top());
        lv_obj_set_size(wifi_kb, 720, 210);
        lv_obj_align(wifi_kb, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
        return page;
    }

    // --- DASHCAM PAGE ---
    lv_obj_t *body = lv_label_create(card);
    lv_label_set_text(body, "DashCam Feed\n\nStatus: No camera stream connected");
    lv_obj_set_style_text_color(body, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_18, 0);
    lv_obj_align(body, LV_ALIGN_TOP_LEFT, 12, 12);
    return page;
}

void build_dashboard_ui()
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    // --- HOME VIEW (SYSTEM INFO + 4x2 APP GRID) ---
    home_view = lv_obj_create(scr);
    lv_obj_set_size(home_view, 800, 480);
    lv_obj_set_pos(home_view, 0, 0);
    lv_obj_set_style_bg_color(home_view, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(home_view, 0, 0);
    lv_obj_set_style_pad_all(home_view, 0, 0);
    lv_obj_clear_flag(home_view, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *sys_card = lv_obj_create(home_view);
    lv_obj_set_size(sys_card, 740, 100);
    lv_obj_align(sys_card, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_set_style_bg_color(sys_card, lv_color_hex(0x0F141E), 0);
    lv_obj_set_style_border_color(sys_card, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(sys_card, 2, 0);
    lv_obj_set_style_radius(sys_card, 16, 0);
    lv_obj_clear_flag(sys_card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *sys_title = lv_label_create(sys_card);
    lv_label_set_text(sys_title, "CAR DASHBOARD  |  SYSTEM INFO");
    lv_obj_set_style_text_color(sys_title, lv_color_hex(0x3B82F6), 0);
    lv_obj_set_style_text_font(sys_title, &lv_font_montserrat_18, 0);
    lv_obj_align(sys_title, LV_ALIGN_TOP_LEFT, 4, -4);

    lv_obj_t *sys_details = lv_label_create(sys_card);
    lv_label_set_text(sys_details,
        "Board: Waveshare ESP32-S3 7\" (800x480)\n"
        "Tap an app below to launch.");
    lv_obj_set_style_text_color(sys_details, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_text_font(sys_details, &lv_font_montserrat_18, 0);
    lv_obj_align(sys_details, LV_ALIGN_TOP_LEFT, 4, 24);

    lv_obj_t *app_grid = lv_obj_create(home_view);
    lv_obj_set_size(app_grid, 740, 290);
    lv_obj_align(app_grid, LV_ALIGN_TOP_MID, 0, 152);
    lv_obj_set_style_bg_opa(app_grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(app_grid, 0, 0);
    lv_obj_set_style_pad_all(app_grid, 0, 0);
    lv_obj_set_style_pad_column(app_grid, 16, 0);
    lv_obj_set_style_pad_row(app_grid, 16, 0);
    lv_obj_set_flex_flow(app_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(app_grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(app_grid, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < APP_COUNT; i++) {
        lv_obj_t *tile = lv_btn_create(app_grid);
        lv_obj_set_size(tile, 172, 130);
        lv_obj_set_style_bg_color(tile, lv_color_hex(0x111827), 0);
        lv_obj_set_style_bg_color(tile, lv_color_hex(0x1E293B), LV_STATE_PRESSED);
        lv_obj_set_style_border_color(tile, lv_color_hex(APPS[i].accent_hex), 0);
        lv_obj_set_style_border_width(tile, 2, 0);
        lv_obj_set_style_radius(tile, 18, 0);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(tile, 10, 0);
        lv_obj_add_event_cb(tile, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)APPS[i].id);

        lv_obj_t *ico = lv_label_create(tile);
        lv_label_set_text(ico, APPS[i].icon);
        lv_obj_set_style_text_color(ico, lv_color_hex(APPS[i].accent_hex), 0);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_28, 0);

        lv_obj_t *lbl = lv_label_create(tile);
        lv_label_set_text(lbl, APPS[i].name);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0xF8FAFC), 0);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_18, 0);
    }

    // --- APP SHELL & LEFT DOCK ---
    app_shell = lv_obj_create(scr);
    lv_obj_set_size(app_shell, 800, 480);
    lv_obj_set_pos(app_shell, 0, 0);
    lv_obj_set_style_bg_color(app_shell, lv_color_hex(0x000000), 0);
    lv_obj_set_style_border_width(app_shell, 0, 0);
    lv_obj_set_style_pad_all(app_shell, 0, 0);
    lv_obj_clear_flag(app_shell, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(app_shell, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *dock = lv_obj_create(app_shell);
    lv_obj_set_size(dock, 80, 480);
    lv_obj_set_pos(dock, 0, 0);
    lv_obj_set_style_bg_color(dock, lv_color_hex(0x090D14), 0);
    lv_obj_set_style_border_side(dock, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(dock, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(dock, 2, 0);
    lv_obj_set_style_radius(dock, 0, 0);
    lv_obj_set_style_pad_ver(dock, 8, 0);
    lv_obj_set_style_pad_hor(dock, 10, 0);
    lv_obj_set_style_pad_row(dock, 6, 0);
    lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(dock, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(dock, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(dock, LV_SCROLLBAR_MODE_OFF);

    lv_obj_t *home_btn = lv_btn_create(dock);
    lv_obj_set_size(home_btn, 56, 46);
    lv_obj_set_style_bg_color(home_btn, lv_color_hex(0x111827), 0);
    lv_obj_set_style_radius(home_btn, 10, 0);
    lv_obj_add_event_cb(home_btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)PAGE_HOME);
    lv_obj_t *home_ico = lv_label_create(home_btn);
    lv_label_set_text(home_ico, LV_SYMBOL_HOME);
    lv_obj_set_style_text_color(home_ico, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_font(home_ico, &lv_font_montserrat_24, 0);
    lv_obj_center(home_ico);
    dock_btns[PAGE_HOME] = home_btn;

    for (int i = 0; i < APP_COUNT; i++) {
        PageId pid = APPS[i].id;
        lv_obj_t *btn = lv_btn_create(dock);
        lv_obj_set_size(btn, 56, 46);
        lv_obj_set_style_bg_color(btn, lv_color_hex(0x0B0F17), 0);
        lv_obj_set_style_radius(btn, 10, 0);
        lv_obj_add_event_cb(btn, nav_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)pid);

        lv_obj_t *ico = lv_label_create(btn);
        lv_label_set_text(ico, APPS[i].icon);
        lv_obj_set_style_text_color(ico, lv_color_hex(APPS[i].accent_hex), 0);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_24, 0);
        lv_obj_center(ico);

        dock_btns[pid] = btn;
        app_pages[pid] = create_app_page(app_shell, APPS[i]);
    }

    // --- PERSISTENT TOP-LAYER STATUS BAR, HUD & BRIGHTNESS DIMMER ---
    top_wifi_lbl = lv_label_create(lv_layer_top());
    lv_label_set_text(top_wifi_lbl, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_color(top_wifi_lbl, lv_color_hex(0x475569), 0);
    lv_obj_set_style_text_font(top_wifi_lbl, &lv_font_montserrat_18, 0);
    lv_obj_align(top_wifi_lbl, LV_ALIGN_TOP_RIGHT, -14, 10);

    top_time_lbl = lv_label_create(lv_layer_top());
    lv_label_set_text(top_time_lbl, "--:--  |  --- --");
    lv_obj_set_style_text_color(top_time_lbl, lv_color_hex(0xE2E8F0), 0);
    lv_obj_set_style_text_font(top_time_lbl, &lv_font_montserrat_18, 0);
    lv_obj_align(top_time_lbl, LV_ALIGN_TOP_RIGHT, -46, 10);

    hud_label = lv_label_create(lv_layer_top());
    lv_label_set_text(hud_label, "CPU: 0% | UP: 00:00");
    lv_obj_set_style_text_color(hud_label, lv_color_hex(0x64748B), 0);
    lv_obj_set_style_text_font(hud_label, &lv_font_montserrat_14, 0);
    lv_obj_set_style_bg_color(hud_label, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(hud_label, LV_OPA_70, 0);
    lv_obj_set_style_pad_hor(hud_label, 8, 0);
    lv_obj_set_style_pad_ver(hud_label, 4, 0);
    lv_obj_set_style_radius(hud_label, 6, 0);
    lv_obj_align(hud_label, LV_ALIGN_BOTTOM_RIGHT, -10, -8);

    dim_overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(dim_overlay, 800, 480);
    lv_obj_set_pos(dim_overlay, 0, 0);
    lv_obj_set_style_bg_color(dim_overlay, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(dim_overlay, LV_OPA_0, 0);
    lv_obj_set_style_border_width(dim_overlay, 0, 0);
    lv_obj_clear_flag(dim_overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(dim_overlay, LV_OBJ_FLAG_HIDDEN);
}