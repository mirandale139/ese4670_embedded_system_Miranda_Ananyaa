// =========================================================================
// SECTION 1: INCLUDES & CONFIGURATION
// =========================================================================
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <time.h>
#include <esp_display_panel.hpp>
#include <esp_err.h>
#include <lvgl.h>
#include "esp_lv_adapter_arduino.h"
#include <PNGdec.h>
#include <base64.h>

using namespace esp_panel::drivers;
using namespace esp_panel::board;

// --- SUBSECTION 1.1: API KEYS ---
static const char *GEOAPIFY_API_KEY      = "9bc65dc5db614b44b356420b709d9081";
static const char *SPOTIFY_CLIENT_ID     = "60361173caed49f5b71999d877d0cb9b";
static const char *SPOTIFY_CLIENT_SECRET = "0178364e4c234532b30563a7f32a657f";
static const char *SPOTIFY_REFRESH_TOKEN = "AQC7lwdQkSn7fwDE_3IfBY0xOkTVm0ZYFCpksO8IR-vxtupM4T4kETx7IyEypQ_3TOt0qSB-1MaKU3V95twe_oeBIO1rR8tS4RExf4tjJEETPbVrfRb5tIBTKHCszw0XaOs";

static String spotify_access_token = "";

// --- SUBSECTION 1.2: LOCATION & TIMEZONE DEFAULTS ---
static const float DEFAULT_LAT = 38.6488f;
static const float DEFAULT_LON = -90.3050f;
static const char *TZ_INFO     = "CST6CDT,M3.2.0,M11.1.0";

static float cur_lat    = DEFAULT_LAT;
static float cur_lon    = DEFAULT_LON;
static bool  loc_synced = false;

// =========================================================================
// SECTION 2: DATA STRUCTURES, BUFFERS & GLOBAL STATE
// =========================================================================

// --- SUBSECTION 2.1: PAGE DEFINITIONS & APP METADATA ---
enum PageId {
    PAGE_HOME = 0,
    PAGE_TELEMETRY,
    PAGE_MAP,
    PAGE_SPOTIFY,
    PAGE_WEATHER,
    PAGE_BROWSER,
    PAGE_DASHCAM,
    PAGE_NEWS,
    PAGE_SETTINGS,
    PAGE_COUNT
};

struct AppMeta {
    PageId id;
    const char *name;
    const char *icon;
    uint32_t accent_hex;
};

static const AppMeta APPS[] = {
    { PAGE_TELEMETRY, "Telemetry", LV_SYMBOL_CHARGE,   0x3B82F6 },
    { PAGE_MAP,       "Map",       LV_SYMBOL_GPS,      0x22C55E },
    { PAGE_WEATHER,   "Weather",   LV_SYMBOL_TINT,     0x38BDF8 },
    { PAGE_NEWS,      "News",      LV_SYMBOL_LIST,     0xF59E0B },
    { PAGE_SPOTIFY,   "Spotify",   LV_SYMBOL_AUDIO,    0x1DB954 },
    { PAGE_BROWSER,   "Browser",   LV_SYMBOL_WIFI,     0xA855F7 },
    { PAGE_DASHCAM,   "DashCam",   LV_SYMBOL_VIDEO,    0xEF4444 },
    { PAGE_SETTINGS,  "Settings",  LV_SYMBOL_SETTINGS, 0x94A3B8 }
};

static const int APP_COUNT = sizeof(APPS) / sizeof(APPS[0]);

// --- SUBSECTION 2.2: GLOBAL STATE ---
static Preferences prefs;
static bool     use_metric      = false; // false = F/mph, true = C/kmh
static int      map_zoom        = 13;
static bool     spotify_playing = false;
static uint32_t uptime_sec      = 0;
static uint32_t last_weather_ms = 0;
static bool     ntp_synced      = false;
static PageId   current_page    = PAGE_HOME;

// --- Live CAN Telemetry State (from Pico 2W over UART2 JST) ---
#define CAN_UART_RX_PIN 44   // UART2 RXD (when UART switch = UART2)
#define CAN_UART_TX_PIN 43   // UART2 TXD (when UART switch = UART2)

static int      can_speed_kmh = 0;
static int      can_rpm       = 0;
static int      can_coolant_c = 0;
static float    can_batt_v    = 12.6f;
static uint32_t last_can_ms   = 0;
static String   can_rx_line   = "";

// --- SUBSECTION 2.3: MAP PSRAM BUFFERS & STREAM HELPER ---
static const int MAP_W = 320;
static const int MAP_H = 210; // was 140
static PNG       png;
static uint16_t *map_rgb565_buf    = nullptr;
static uint16_t *decode_target_buf = nullptr;
static lv_img_dsc_t map_img_dsc;

static int png_draw_cb(PNGDRAW *pDraw)
{
    if (decode_target_buf && pDraw->y < MAP_H) {
        png.getLineAsRGB565(pDraw, &decode_target_buf[pDraw->y * MAP_W], PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
    }
    return 1;
}

class PsramStream : public Stream {
public:
    uint8_t *buf;
    size_t max_len;
    size_t pos = 0;
    PsramStream(uint8_t *b, size_t m) : buf(b), max_len(m) {}
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t write(uint8_t c) override {
        if (pos < max_len) { buf[pos++] = c; return 1; }
        return 0;
    }
    size_t write(const uint8_t *data, size_t len) override {
        size_t n = min(len, max_len - pos);
        if (n > 0) { memcpy(buf + pos, data, n); pos += n; }
        return n;
    }
};

// --- SUBSECTION 2.4: UI OBJECT HANDLES ---
static lv_obj_t *home_view             = nullptr;
static lv_obj_t *app_shell             = nullptr;
static lv_obj_t *dock_btns[PAGE_COUNT] = { nullptr };
static lv_obj_t *app_pages[PAGE_COUNT] = { nullptr };
static lv_obj_t *hud_label             = nullptr;
static lv_obj_t *top_time_lbl          = nullptr;
static lv_obj_t *top_wifi_lbl          = nullptr;
static lv_obj_t *dim_overlay           = nullptr;

static lv_obj_t *telem_body_lbl        = nullptr;

static lv_obj_t *map_img_obj           = nullptr;
static lv_obj_t *map_status_lbl        = nullptr;

static lv_obj_t *spot_track_lbl        = nullptr;
static lv_obj_t *spot_artist_lbl       = nullptr;
static lv_obj_t *spot_play_lbl         = nullptr;
static lv_obj_t *spot_bar              = nullptr;
static lv_obj_t *spot_status_lbl       = nullptr;

static lv_obj_t *weather_now_lbl       = nullptr;
static lv_obj_t *weather_hour_lbls[4]  = { nullptr };

static lv_obj_t *browser_body_lbl      = nullptr;
static lv_obj_t *news_body_lbl         = nullptr;

static lv_obj_t *wifi_dropdown         = nullptr;
static lv_obj_t *wifi_pass_ta          = nullptr;
static lv_obj_t *wifi_status_lbl       = nullptr;
static lv_obj_t *wifi_kb               = nullptr;
static lv_obj_t *unit_lbl              = nullptr;
static lv_obj_t *bright_lbl            = nullptr;

// --- SUBSECTION 2.5: ASYNC REQUEST FLAGS ---
static volatile bool req_wifi_scan     = false;
static volatile bool req_wifi_connect  = false;
static volatile bool req_weather_fetch = false;
static volatile bool req_browser_fetch = false;
static volatile bool req_news_fetch    = false;
static volatile bool req_map_fetch     = false;
static volatile int  req_spotify_cmd   = 0; // 1=prev, 2=play/pause, 3=next
static volatile bool req_spotify_sync  = false;

static String target_ssid = "";
static String target_pass = "";

// =========================================================================
// SECTION 3: HELPER FUNCTIONS & NAVIGATION
// =========================================================================
static const char *wmo_to_text(int code)
{
    if (code == 0) return "Clear Sky";
    if (code <= 3) return "Partly Cloudy";
    if (code == 45 || code == 48) return "Foggy";
    if (code >= 51 && code <= 57) return "Drizzle";
    if (code >= 61 && code <= 67) return "Rain";
    if (code >= 71 && code <= 77) return "Snow";
    if (code >= 80 && code <= 82) return "Rain Showers";
    if (code >= 95) return "Thunderstorm";
    return "Cloudy";
}

static void switch_to_page(PageId target)
{
    if (wifi_kb != nullptr) lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);

    PageId prev = current_page;
    current_page = target;
    

    if (target == PAGE_HOME) {
        lv_obj_add_flag(app_shell, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(home_view, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    for (int i = 1; i < PAGE_COUNT; i++) {
        if (app_pages[i] == nullptr) continue;
        if (i == target) lv_obj_clear_flag(app_pages[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(app_pages[i], LV_OBJ_FLAG_HIDDEN);
    }

    for (int i = 0; i < PAGE_COUNT; i++) {
        if (dock_btns[i] == nullptr) continue;
        if (i == target) {
            lv_obj_set_style_bg_color(dock_btns[i], lv_color_hex(0x1E293B), 0);
            lv_obj_set_style_border_width(dock_btns[i], 2, 0);
            lv_obj_set_style_border_color(dock_btns[i], lv_color_hex(0x3B82F6), 0);
        } else {
            lv_obj_set_style_bg_color(dock_btns[i], lv_color_hex(0x0B0F17), 0);
            lv_obj_set_style_border_width(dock_btns[i], 0, 0);
        }
    }
    if (target == PAGE_SPOTIFY) req_spotify_sync = true;
    if (prev == PAGE_HOME) {
        lv_obj_add_flag(home_view, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(app_shell, LV_OBJ_FLAG_HIDDEN);
    }
}

static void nav_btn_cb(lv_event_t *e)
{
    PageId target = (PageId)(intptr_t)lv_event_get_user_data(e);
    switch_to_page(target);
}

static void update_telemetry_text()
{
    if (telem_body_lbl == nullptr) return;

    bool link_active = (last_can_ms > 0) && ((millis() - last_can_ms) < 2000);
    const char *status_tag = link_active ? "LIVE (CAN 500 kbps)" : "WAITING FOR PICO UART...";

    char buf[220];
    if (use_metric) {
        snprintf(buf, sizeof(buf),
            "Live Vehicle Telemetry  [%s]\n\n"
            "Speed:    %d km/h\n"
            "RPM:      %d rpm\n"
            "Coolant:  %d C\n"
            "Battery:  %.1f V",
            status_tag, can_speed_kmh, can_rpm, can_coolant_c, can_batt_v);
    } else {
        int speed_mph = (int)(can_speed_kmh * 0.621371f + 0.5f);
        int coolant_f = (int)(can_coolant_c * 1.8f + 32.0f + 0.5f);
        snprintf(buf, sizeof(buf),
            "Live Vehicle Telemetry  [%s]\n\n"
            "Speed:    %d mph\n"
            "RPM:      %d rpm\n"
            "Coolant:  %d F\n"
            "Battery:  %.1f V",
            status_tag, speed_mph, can_rpm, coolant_f, can_batt_v);
    }
    lv_label_set_text(telem_body_lbl, buf);
}

// =========================================================================
// SECTION 4: UI EVENT CALLBACKS
// =========================================================================

// --- SUBSECTION 4.1: SETTINGS CALLBACKS ---
static void scan_btn_cb(lv_event_t *e)
{
    lv_label_set_text(wifi_status_lbl, "Status: Scanning 2.4 GHz...");
    req_wifi_scan = true;
}

static void connect_btn_cb(lv_event_t *e)
{
    char ssid_buf[64] = {0};
    lv_dropdown_get_selected_str(wifi_dropdown, ssid_buf, sizeof(ssid_buf));
    target_ssid = String(ssid_buf);
    target_pass = String(lv_textarea_get_text(wifi_pass_ta));

    if (wifi_kb != nullptr) lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text_fmt(wifi_status_lbl, "Status: Connecting to %s...", target_ssid.c_str());
    req_wifi_connect = true;
}

static void forget_btn_cb(lv_event_t *e)
{
    prefs.begin("dash_wifi", false);
    prefs.clear();
    prefs.end();
    WiFi.disconnect(true);
    lv_textarea_set_text(wifi_pass_ta, "");
    lv_label_set_text(wifi_status_lbl, "Status: Saved Wi-Fi forgotten & disconnected.");
}

static void toggle_pass_cb(lv_event_t *e)
{
    bool hidden = lv_textarea_get_password_mode(wifi_pass_ta);
    lv_textarea_set_password_mode(wifi_pass_ta, !hidden);
}

static void pass_ta_cb(lv_event_t *e)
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

static void unit_switch_cb(lv_event_t *e)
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

static void bright_slider_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    int val = lv_slider_get_value(sl);
    lv_label_set_text_fmt(bright_lbl, "Brightness: %d%%", val);
    if (val >= 100) {
        lv_obj_add_flag(dim_overlay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(dim_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_opa_t opa = (lv_opa_t)map(val, 100, 20, 0, 200);
        lv_obj_set_style_bg_opa(dim_overlay, opa, 0);
    }
}

// --- SUBSECTION 4.2: APP ACTION CALLBACKS ---
static void map_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(map_status_lbl, "Fetching live map image...");
    req_map_fetch = true;
}

static void map_zoom_cb(lv_event_t *e)
{
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    map_zoom = constrain(map_zoom + delta, 5, 18);
    lv_label_set_text_fmt(map_status_lbl, "Zoom %d - Fetching...", map_zoom);
    req_map_fetch = true;
}

static void spotify_btn_cb(lv_event_t *e)
{
    int cmd = (int)(intptr_t)lv_event_get_user_data(e);
    if (cmd == 2) {
        spotify_playing = !spotify_playing;
        lv_label_set_text(spot_play_lbl, spotify_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    }
    req_spotify_cmd = cmd;
}

static void weather_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(weather_now_lbl, "Fetching live weather...");
    req_weather_fetch = true;
}

static void browser_test_cb(lv_event_t *e)
{
    lv_label_set_text(browser_body_lbl, "Sending HTTP GET to api.ipify.org...");
    req_browser_fetch = true;
}

static void news_refresh_cb(lv_event_t *e)
{
    lv_label_set_text(news_body_lbl, "Fetching latest headlines...");
    req_news_fetch = true;
}

// =========================================================================
// SECTION 5: APP PAGE BUILDER
// =========================================================================
static lv_obj_t *create_app_page(lv_obj_t *parent, const AppMeta &app)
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

    // Page Header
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

    // --- SUBSECTION 5.1: TELEMETRY PAGE ---
    if (app.id == PAGE_TELEMETRY) {
        telem_body_lbl = lv_label_create(card);
        lv_obj_set_style_text_color(telem_body_lbl, lv_color_hex(0xCBD5E1), 0);
        lv_obj_set_style_text_font(telem_body_lbl, &lv_font_montserrat_24, 0);
        lv_obj_align(telem_body_lbl, LV_ALIGN_TOP_LEFT, 12, 12);
        update_telemetry_text();
        return page;
    }

    // --- SUBSECTION 5.2: MAP PAGE ---
    if (app.id == PAGE_MAP) {
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        
        // Clipped 640x280 map viewport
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

        // Google Maps-style current location pointer (dead-center in viewport)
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

        // Optional: small, unobtrusive attribution in the corner (keeps OSM/Geoapify terms happy)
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

    // --- SUBSECTION 5.3: SPOTIFY PAGE ---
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

    // --- SUBSECTION 5.4: WEATHER PAGE ---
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

    // --- SUBSECTION 5.5: BROWSER PAGE ---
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

    // --- SUBSECTION 5.6: NEWS PAGE ---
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

    // --- SUBSECTION 5.7: SETTINGS PAGE ---
    if (app.id == PAGE_SETTINGS) {
        lv_obj_set_scroll_dir(card, LV_DIR_VER);

        // SETTING 1: WI-FI CONNECTION & AUTO-SAVE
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

        // SETTING 2: METRIC / IMPERIAL UNITS TOGGLE
        unit_lbl = lv_label_create(card);
        lv_label_set_text(unit_lbl, use_metric ? "Units: Metric (C, km/h)" : "Units: Imperial (F, mph)");
        lv_obj_set_style_text_color(unit_lbl, lv_color_hex(0xF8FAFC), 0);
        lv_obj_set_style_text_font(unit_lbl, &lv_font_montserrat_18, 0);
        lv_obj_set_pos(unit_lbl, 8, 180);

        lv_obj_t *unit_sw = lv_switch_create(card);
        lv_obj_set_pos(unit_sw, 300, 178);
        if (use_metric) lv_obj_add_state(unit_sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(unit_sw, unit_switch_cb, LV_EVENT_VALUE_CHANGED, nullptr);

        // SETTING 3: DISPLAY BRIGHTNESS SLIDER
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

        // On-Screen Keyboard
        wifi_kb = lv_keyboard_create(lv_layer_top());
        lv_obj_set_size(wifi_kb, 720, 210);
        lv_obj_align(wifi_kb, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);
        return page;
    }

    // --- SUBSECTION 5.8: DASHCAM PAGE ---
    lv_obj_t *body = lv_label_create(card);
    lv_label_set_text(body, "DashCam Feed\n\nStatus: No camera stream connected");
    lv_obj_set_style_text_color(body, lv_color_hex(0xCBD5E1), 0);
    lv_obj_set_style_text_font(body, &lv_font_montserrat_18, 0);
    lv_obj_align(body, LV_ALIGN_TOP_LEFT, 12, 12);
    return page;
}

// =========================================================================
// SECTION 6: MAIN DASHBOARD UI (HOME, DOCK, STATUS BAR, HUD)
// =========================================================================
static void build_dashboard_ui()
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

   // --- SUBSECTION 6.1: HOME VIEW (4x2 FIXED GRID) ---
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

    // Fixed 4x2 App Grid Container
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

    // --- SUBSECTION 6.2: APP SHELL & LEFT DOCK ---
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

    // --- SUBSECTION 6.3: PERSISTENT STATUS BAR, HUD & BRIGHTNESS OVERLAY ---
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

// =========================================================================
// SECTION 7: JSON PARSING HELPERS
// =========================================================================
static String extract_json_num(const String &json, const char *key)
{
    int idx = json.indexOf(key);
    if (idx < 0) return "--";
    int colon = json.indexOf(':', idx);
    if (colon < 0) return "--";
    int start = colon + 1;
    while (start < (int)json.length() && (json[start] == ' ' || json[start] == '\"')) start++;
    int end = start;
    while (end < (int)json.length() && json[end] != ',' && json[end] != '}' && json[end] != '\"') end++;
    return json.substring(start, end);
}

static void extract_json_array_4(const String &json, const char *key, String out[4])
{
    int idx = json.indexOf(key);
    if (idx < 0) return;
    int lb = json.indexOf('[', idx);
    if (lb < 0) return;
    int pos = lb + 1;
    for (int i = 0; i < 4; i++) {
        int comma = json.indexOf(',', pos);
        int rb = json.indexOf(']', pos);
        int end = (comma > 0 && comma < rb) ? comma : rb;
        if (end < 0) break;
        out[i] = json.substring(pos, end);
        out[i].replace("\"", "");
        out[i].trim();
        pos = end + 1;
    }
}

static String extract_json_str(const String &json, const char *key, int from_idx = 0)
{
    int idx = json.indexOf(key, from_idx);
    if (idx < 0) return "";
    int colon = json.indexOf(':', idx);
    if (colon < 0) return "";
    int q1 = json.indexOf('\"', colon + 1);
    if (q1 < 0) return "";
    int q2 = json.indexOf('\"', q1 + 1);
    if (q2 < 0) return "";
    return json.substring(q1 + 1, q2);
}

static bool spotify_refresh_access_token()
{
    if (strlen(SPOTIFY_REFRESH_TOKEN) == 0) return false;

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient http;
    http.setTimeout(10000);
    http.begin(client, "https://accounts.spotify.com/api/token");

    String auth = base64::encode(String(SPOTIFY_CLIENT_ID) + ":" + String(SPOTIFY_CLIENT_SECRET));
    auth.replace("\n", "");
    http.addHeader("Authorization", "Basic " + auth);
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");

    String body = "grant_type=refresh_token&refresh_token=" + String(SPOTIFY_REFRESH_TOKEN);
    int code = http.POST(body);
    bool ok = false;

    if (code == 200) {
        String p = http.getString();
        String tok = extract_json_str(p, "\"access_token\"");
        if (tok.length() > 20) {
            spotify_access_token = tok;
            ok = true;
        }
    }
    http.end();
    return ok;
}

// =========================================================================
// SECTION 8: ARDUINO SETUP (HARDWARE, DISPLAY, LVGL)
// =========================================================================
void setup()
{
    Serial.begin(115200);
    Serial1.begin(115200, SERIAL_8N1, CAN_UART_RX_PIN, CAN_UART_TX_PIN);
    WiFi.mode(WIFI_STA);

    prefs.begin("dash_cfg", true);
    use_metric = prefs.getBool("metric", false);
    prefs.end();

    prefs.begin("dash_wifi", true);
    String saved_ssid = prefs.getString("ssid", "");
    String saved_pass = prefs.getString("pass", "");
    prefs.end();
    if (saved_ssid.length() > 0) {
        WiFi.begin(saved_ssid.c_str(), saved_pass.c_str());
    }

    Board *board = new Board();
    if ((board == nullptr) || !board->init()) {
        while (true) delay(1000);
    }

    const esp_lv_adapter_rotation_t rotation = ESP_LV_ADAPTER_ROTATE_0;
    const esp_lv_adapter_tear_avoid_mode_t tear_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_DEFAULT_RGB;
    const uint8_t frame_buffer_count = esp_lv_adapter_get_required_frame_buffer_count(tear_mode, rotation);

    LCD *lcd = board->getLCD();
    auto *lcd_bus = lcd->getBus();
    if (lcd_bus->getBasicAttributes().type == ESP_PANEL_BUS_TYPE_RGB) {
        lcd->configFrameBufferNumber(frame_buffer_count);
        static_cast<BusRGB *>(lcd_bus)->configRGB_BounceBufferSize(lcd->getFrameWidth() * 20);
    }

    assert(board->begin());

    esp_lv_adapter_config_t adapter_config = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_config.task_stack_size = 12 * 1024;
    adapter_config.task_priority = 2;
    adapter_config.task_core_id = ARDUINO_RUNNING_CORE;
    ESP_ERROR_CHECK(esp_lv_adapter_init(&adapter_config));

    esp_lv_adapter_display_config_t disp_config = ESP_LV_ADAPTER_DISPLAY_RGB_DEFAULT_CONFIG(
        lcd, lcd->getFrameWidth(), lcd->getFrameHeight(), rotation
    );
    disp_config.profile.use_psram = true;

    lv_display_t *disp = esp_lv_adapter_register_display(&disp_config);
    assert(disp != nullptr);

    if (board->getTouch() != nullptr) {
        esp_lv_adapter_touch_config_t touch_config = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, board->getTouch());
        lv_indev_t *touch = esp_lv_adapter_register_touch(&touch_config);
        assert(touch != nullptr);
    }

    ESP_ERROR_CHECK(esp_lv_adapter_start());

    ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
    build_dashboard_ui();
    esp_lv_adapter_unlock();
}

// =========================================================================
// SECTION 9: MAIN LOOP (ASYNC NETWORK TASKS & 1-SECOND TICK)
// =========================================================================
void loop()
{
    static uint32_t last_1s_ms = 0;

    // --- SUBSECTION 9.0: LIVE CAN TELEMETRY OVER UART ---
    while (Serial1.available() > 0) {
        char c = (char)Serial1.read();
        Serial.write(c); // Mirror raw Pico UART bytes to Arduino Serial Monitor
        if (c == '\n') {
            can_rx_line.trim();
            int spd = 0, rpm = 0, cool = 0;
            float bat = 0.0f;
            if (sscanf(can_rx_line.c_str(), "SPD:%d,RPM:%d,COOL:%d,BAT:%f",
                       &spd, &rpm, &cool, &bat) == 4) {
                can_speed_kmh = spd;
                can_rpm       = rpm;
                can_coolant_c = cool;
                can_batt_v    = bat;
                last_can_ms   = millis();

                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                update_telemetry_text();
                esp_lv_adapter_unlock();
            }
            can_rx_line = "";
        } else if (c != '\r' && can_rx_line.length() < 80) {
            can_rx_line += c;
        }
    }
    
    // --- SUBSECTION 9.1: WI-FI SCAN ---
    if (req_wifi_scan) {
        req_wifi_scan = false;

        WiFi.mode(WIFI_STA);
        WiFi.disconnect();
        delay(100);

        int n = WiFi.scanNetworks();
        String list = "";
        if (n > 0) {
            for (int i = 0; i < n && i < 15; i++) {
                if (i > 0) list += "\n";
                list += WiFi.SSID(i);
            }
        }
        if (list.length() == 0) list = "No 2.4 GHz networks found";

        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_dropdown_set_options(wifi_dropdown, list.c_str());
        if (n < 0) {
            lv_label_set_text_fmt(wifi_status_lbl, "Status: Scan error (%d)", n);
        } else {
            lv_label_set_text_fmt(wifi_status_lbl, "Status: Found %d networks.", n);
        }
        esp_lv_adapter_unlock();
        WiFi.scanDelete();
    }

    // --- SUBSECTION 9.2: WI-FI CONNECT & AUTO-SAVE ---
    if (req_wifi_connect) {
        req_wifi_connect = false;
        WiFi.disconnect();
        WiFi.begin(target_ssid.c_str(), target_pass.c_str());
        uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(250);

        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        if (WiFi.status() == WL_CONNECTED) {
            prefs.begin("dash_wifi", false);
            prefs.putString("ssid", target_ssid);
            prefs.putString("pass", target_pass);
            prefs.end();
            lv_label_set_text_fmt(wifi_status_lbl, "Status: Connected & Saved (%s)", WiFi.localIP().toString().c_str());
            req_weather_fetch = true;
        } else {
            lv_label_set_text(wifi_status_lbl, "Status: Failed. Check password & 2.4 GHz.");
        }
        esp_lv_adapter_unlock();
    }

    // --- SUBSECTION 9.3: WEATHER FETCH ---
    if (req_weather_fetch) {
        req_weather_fetch = false;
        last_weather_ms = millis();
        if (WiFi.status() == WL_CONNECTED) {
            HTTPClient http;
            String url = "http://api.open-meteo.com/v1/forecast?latitude=" + String(cur_lat, 4) +
                         "&longitude=" + String(cur_lon, 4) +
                         "&current=temperature_2m,wind_speed_10m,weather_code"
                         "&hourly=temperature_2m,weather_code&forecast_hours=4" +
                         String(use_metric ? "&temperature_unit=celsius&wind_speed_unit=kmh"
                                           : "&temperature_unit=fahrenheit&wind_speed_unit=mph");
            http.begin(url);
            if (http.GET() == 200) {
                String p = http.getString();
                int curIdx = p.indexOf("\"current\"");
                String curSub = (curIdx > 0) ? p.substring(curIdx) : p;
                String temp = extract_json_num(curSub, "\"temperature_2m\"");
                String wind = extract_json_num(curSub, "\"wind_speed_10m\"");
                int wcode   = extract_json_num(curSub, "\"weather_code\"").toInt();

                int hrIdx = p.indexOf("\"hourly\"");
                String hrSub = (hrIdx > 0) ? p.substring(hrIdx) : p;
                String hTemps[4], hCodes[4];
                extract_json_array_4(hrSub, "\"temperature_2m\"", hTemps);
                extract_json_array_4(hrSub, "\"weather_code\"", hCodes);

                String uT = use_metric ? "C" : "F";
                String uW = use_metric ? "km/h" : "mph";
                String nowStr = temp + " " + uT + "  -  " + wmo_to_text(wcode) + "\nWind: " + wind + " " + uW;

                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text(weather_now_lbl, nowStr.c_str());
                for (int i = 0; i < 4; i++) {
                    String hStr = "+" + String(i + 1) + "h\n" + hTemps[i] + " " + uT + "\n" + wmo_to_text(hCodes[i].toInt());
                    lv_label_set_text(weather_hour_lbls[i], hStr.c_str());
                }
                esp_lv_adapter_unlock();
            }
            http.end();
        }
    }

    // --- SUBSECTION 9.4: STATIC MAP FETCH (DOUBLE-BUFFERED) ---
    if (req_map_fetch) {
        req_map_fetch = false;
        if (WiFi.status() != WL_CONNECTED) {
            ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
            lv_label_set_text(map_status_lbl, "Connect to Wi-Fi in Settings first.");
            esp_lv_adapter_unlock();
        } else if (strlen(GEOAPIFY_API_KEY) == 0) {
            ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
            lv_label_set_text(map_status_lbl, "Add GEOAPIFY_API_KEY in code.");
            esp_lv_adapter_unlock();
        } else {
            WiFiClientSecure client;
            client.setInsecure();
            HTTPClient http;
            http.setTimeout(15000);

            String url = "https://maps.geoapify.com/v1/staticmap?style=dark-matter-purple-roads"
                         "&width=" + String(MAP_W) + "&height=" + String(MAP_H) +
                         "&center=lonlat:" + String(cur_lon, 4) + "," + String(cur_lat, 4) +
                         "&zoom=" + String(map_zoom) + "&format=png&apiKey=" + String(GEOAPIFY_API_KEY);

            http.begin(client, url);
            int code = http.GET();

            if (code == 200) {
                const size_t MAX_MAP_BYTES = 180000;
                uint8_t *new_buf = (uint8_t *)ps_malloc(MAX_MAP_BYTES);
                if (!new_buf) {
                    ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                    lv_label_set_text(map_status_lbl, "Error: PSRAM alloc failed.");
                    esp_lv_adapter_unlock();
                } else {
                    PsramStream ps(new_buf, MAX_MAP_BYTES);
                    http.writeToStream(&ps);
                    size_t readBytes = ps.pos;

                    if (readBytes > 8 && new_buf[0] == 0x89 && new_buf[1] == 0x50) {
                        uint16_t *tmp_buf = (uint16_t *)ps_malloc(MAP_W * MAP_H * sizeof(uint16_t));
                        decode_target_buf = tmp_buf;

                        int rc = tmp_buf ? png.openRAM(new_buf, readBytes, png_draw_cb) : -1;
                        if (rc == PNG_SUCCESS) {
                            memset(tmp_buf, 0, MAP_W * MAP_H * sizeof(uint16_t));
                            int dec_rc = png.decode(nullptr, 0);
                            png.close();

                            if (dec_rc == PNG_SUCCESS) {
                                uint16_t *old_buf = map_rgb565_buf;

                                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                                map_rgb565_buf = tmp_buf;
                                map_img_dsc.header.always_zero = 0;
                                map_img_dsc.header.w = MAP_W;
                                map_img_dsc.header.h = MAP_H;
                                map_img_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
                                map_img_dsc.data_size = MAP_W * MAP_H * sizeof(uint16_t);
                                map_img_dsc.data = (const uint8_t *)map_rgb565_buf;

                                lv_img_set_src(map_img_obj, &map_img_dsc);
                                lv_img_set_pivot(map_img_obj, MAP_W / 2, MAP_H / 2);
                                lv_img_set_zoom(map_img_obj, 512);
                                lv_obj_invalidate(map_img_obj);
                                lv_label_set_text(map_status_lbl, "");
                                esp_lv_adapter_unlock();

                                if (old_buf) free(old_buf);
                            } else {
                                free(tmp_buf);
                                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                                lv_label_set_text_fmt(map_status_lbl, "Decode err: %d", dec_rc);
                                esp_lv_adapter_unlock();
                            }
                        } else {
                            if (tmp_buf) free(tmp_buf);
                            ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                            lv_label_set_text_fmt(map_status_lbl, "PNG open err: %d", rc);
                            esp_lv_adapter_unlock();
                        }
                        decode_target_buf = nullptr;
                    } else {
                        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                        lv_label_set_text_fmt(map_status_lbl, "Bad PNG (%u B)", (unsigned)readBytes);
                        esp_lv_adapter_unlock();
                    }
                    free(new_buf);
                }
            } else {
                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text_fmt(map_status_lbl, "Map HTTP Error: %d", code);
                esp_lv_adapter_unlock();
            }
            http.end();
        }
    }

    // --- SUBSECTION 9.5: NEWS FETCH ---
    if (req_news_fetch) {
        req_news_fetch = false;
        String out = "Connect to Wi-Fi in Settings first.";
        if (WiFi.status() == WL_CONNECTED) {
            WiFiClientSecure client;
            client.setInsecure();
            HTTPClient http;
            http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
            http.begin(client, "https://feeds.bbci.co.uk/news/world/rss.xml");
            int code = http.GET();
            if (code == 200) {
                String xml = http.getString();
                out = "Top World Headlines:\n\n";
                int pos = xml.indexOf("<item>");
                for (int i = 0; i < 4 && pos > 0; i++) {
                    int t1 = xml.indexOf("<title>", pos);
                    int t2 = xml.indexOf("</title>", t1);
                    if (t1 > 0 && t2 > t1) {
                        String title = xml.substring(t1 + 7, t2);
                        title.replace("<![CDATA[", "");
                        title.replace("]]>", "");
                        out += "- " + title + "\n\n";
                    }
                    pos = xml.indexOf("<item>", t2);
                }
            } else {
                out = "News HTTP Error: " + String(code);
            }
            http.end();
        }
        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_label_set_text(news_body_lbl, out.c_str());
        esp_lv_adapter_unlock();
    }

    // --- SUBSECTION 9.6: SPOTIFY WEB API (AUTO-REFRESH + LIVE SYNC) ---
    if (req_spotify_cmd != 0) {
        int cmd = req_spotify_cmd;
        req_spotify_cmd = 0;
        if (WiFi.status() == WL_CONNECTED && strlen(SPOTIFY_REFRESH_TOKEN) > 0) {
            if (spotify_access_token.length() == 0) spotify_refresh_access_token();

            WiFiClientSecure client;
            client.setInsecure();
            HTTPClient http;
            String ep = (cmd == 1) ? "previous" : (cmd == 3) ? "next" : (spotify_playing ? "play" : "pause");
            http.begin(client, "https://api.spotify.com/v1/me/player/" + ep);
            http.addHeader("Authorization", "Bearer " + spotify_access_token);
            http.addHeader("Content-Length", "0");
            int code = (cmd == 2) ? http.PUT("") : http.POST("");
            http.end();

            if (code == 401) {
                spotify_access_token = "";
                if (spotify_refresh_access_token()) req_spotify_cmd = cmd; // Retry once
            } else {
                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text_fmt(spot_status_lbl, "Spotify (%s): HTTP %d", ep.c_str(), code);
                esp_lv_adapter_unlock();
                if (code == 200 || code == 204) {
                    delay(250);
                    req_spotify_sync = true;
                }
            }
        }
    }

    if (req_spotify_sync) {
        req_spotify_sync = false;
        if (WiFi.status() == WL_CONNECTED && strlen(SPOTIFY_REFRESH_TOKEN) > 0) {
            if (spotify_access_token.length() == 0) spotify_refresh_access_token();

            WiFiClientSecure client;
            client.setInsecure();
            HTTPClient http;
            http.setTimeout(8000);
            http.begin(client, "https://api.spotify.com/v1/me/player/currently-playing");
            http.addHeader("Authorization", "Bearer " + spotify_access_token);
            int code = http.GET();

            if (code == 200) {
                String p = http.getString();
                bool is_playing = (p.indexOf("\"is_playing\" : true") > 0 || p.indexOf("\"is_playing\":true") > 0);
                long prog_ms    = extract_json_num(p, "\"progress_ms\"").toInt();
                long dur_ms     = extract_json_num(p, "\"duration_ms\"").toInt();
                int  pct        = (dur_ms > 0) ? constrain((int)((prog_ms * 100LL) / dur_ms), 0, 100) : 0;

                int item_idx  = p.indexOf("\"item\"");
                int art_idx   = (item_idx > 0) ? p.indexOf("\"artists\"", item_idx) : -1;
                String artist = (art_idx > 0) ? extract_json_str(p, "\"name\"", art_idx) : "Unknown Artist";

                int dur_idx   = (item_idx > 0) ? p.indexOf("\"duration_ms\"", item_idx) : -1;
                String track  = (dur_idx > 0) ? extract_json_str(p, "\"name\"", dur_idx) : "";
                if (track.length() == 0 && item_idx > 0) track = extract_json_str(p, "\"name\"", item_idx);

                spotify_playing = is_playing;

                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text(spot_track_lbl, track.length() ? track.c_str() : "Unknown Track");
                lv_label_set_text(spot_artist_lbl, artist.c_str());
                lv_label_set_text(spot_play_lbl, spotify_playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
                lv_bar_set_value(spot_bar, pct, LV_ANIM_OFF);
                lv_label_set_text(spot_status_lbl, "Synced with Spotify");
                esp_lv_adapter_unlock();
            } else if (code == 204) {
                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text(spot_status_lbl, "Nothing currently playing on Spotify");
                esp_lv_adapter_unlock();
            } else if (code == 401) {
                spotify_access_token = "";
                if (spotify_refresh_access_token()) req_spotify_sync = true;
            } else {
                ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
                lv_label_set_text_fmt(spot_status_lbl, "Spotify Sync Error: HTTP %d", code);
                esp_lv_adapter_unlock();
            }
            http.end();
        }
    }

    // --- SUBSECTION 9.7: BROWSER HTTP TEST ---
    if (req_browser_fetch) {
        req_browser_fetch = false;
        String msg = "Wi-Fi not connected.";
        if (WiFi.status() == WL_CONNECTED) {
            HTTPClient http;
            http.begin("http://api.ipify.org");
            int code = http.GET();
            msg = (code == 200) ? ("HTTP 200 OK\nPublic IP: " + http.getString() + "\nLocal IP: " + WiFi.localIP().toString())
                                : ("HTTP Error: " + String(code));
            http.end();
        }
        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_label_set_text(browser_body_lbl, msg.c_str());
        esp_lv_adapter_unlock();
    }

    // --- SUBSECTION 9.8: 1-SECOND TICK (CLOCK, GEOLOCATION, HUD) ---
    if (millis() - last_1s_ms >= 1000) {
        last_1s_ms = millis();
        uptime_sec++;

        bool wifi_ok = (WiFi.status() == WL_CONNECTED);
        if (wifi_ok && !ntp_synced) {
            configTzTime(TZ_INFO, "pool.ntp.org", "time.nist.gov");
            ntp_synced = true;
            if (!loc_synced) {
                loc_synced = true;
                HTTPClient http;
                http.setTimeout(4000);
                http.begin("http://ip-api.com/json/?fields=status,lat,lon");
                if (http.GET() == 200) {
                    String p = http.getString();
                    float lat = extract_json_num(p, "\"lat\"").toFloat();
                    float lon = extract_json_num(p, "\"lon\"").toFloat();
                    if (lat != 0.0f && lon != 0.0f) {
                        cur_lat = lat;
                        cur_lon = lon;
                    }
                }
                http.end();
            }
            req_weather_fetch = true;
        }
        if (wifi_ok && (millis() - last_weather_ms > 900000UL)) {
            req_weather_fetch = true;
        }
        if (wifi_ok && current_page == PAGE_SPOTIFY && (uptime_sec % 5 == 0)) {
            req_spotify_sync = true;
        }

        char time_str[32] = "--:--  |  --- --";
        struct tm timeinfo;
        if (getLocalTime(&timeinfo, 10)) {
            strftime(time_str, sizeof(time_str), "%I:%M %p  |  %b %d", &timeinfo);
        }

        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_label_set_text(top_time_lbl, time_str);
        lv_obj_set_style_text_color(top_wifi_lbl, lv_color_hex(wifi_ok ? 0x22C55E : 0x475569), 0);
        uint32_t cpu_pct = 100 - lv_timer_get_idle();
        lv_label_set_text_fmt(hud_label, "CPU: %u%% | UP: %02u:%02u",
                              (unsigned)cpu_pct, (unsigned)(uptime_sec / 60), (unsigned)(uptime_sec % 60));
        if (current_page == PAGE_TELEMETRY) update_telemetry_text();
        esp_lv_adapter_unlock();
    }

    delay(20);
}