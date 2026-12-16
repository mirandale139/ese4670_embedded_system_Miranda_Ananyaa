// =========================================================================
// FILE: CarDashboard_UI.ino (Main Entry Point & Global State)
// BOARD: Waveshare ESP32-S3-Touch-LCD-7 (800x480 RGB LCD + GT911 Touch)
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

// =========================================================================
// CONFIGURATION: API KEYS, LOCATION & UART PINS
// =========================================================================
static const char *GEOAPIFY_API_KEY      = "9bc65dc5db614b44b356420b709d9081";
static const char *SPOTIFY_CLIENT_ID     = "60361173caed49f5b71999d877d0cb9b";
static const char *SPOTIFY_CLIENT_SECRET = "0178364e4c234532b30563a7f32a657f";
static const char *SPOTIFY_REFRESH_TOKEN = "AQC7lwdQkSn7fwDE_3IfBY0xOkTVm0ZYFCpksO8IR-vxtupM4T4kETx7IyEypQ_3TOt0qSB-1MaKU3V95twe_oeBIO1rR8tS4RExf4tjJEETPbVrfRb5tIBTKHCszw0XaOs";

// Cached short-lived Spotify OAuth access token (auto-refreshed on HTTP 401)
String spotify_access_token = "";

// Default coordinates (St. Louis, MO) used until IP geolocation succeeds
static const float DEFAULT_LAT = 38.6488f;
static const float DEFAULT_LON = -90.3050f;
static const char *TZ_INFO     = "CST6CDT,M3.2.0,M11.1.0"; // US Central Time with DST

float cur_lat    = DEFAULT_LAT;
float cur_lon    = DEFAULT_LON;
bool  loc_synced = false;

// Hardware UART2 JST pins (shared with UART1 USB-C via physical DIP switch)
// Keep DIP switch on UART1 to flash, then flip to UART2 to receive Pico data.
#define CAN_UART_RX_PIN 44
#define CAN_UART_TX_PIN 43

// =========================================================================
// DATA STRUCTURES: PAGE IDS & APP LAUNCHER METADATA
// =========================================================================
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

// =========================================================================
// GLOBAL STATE & TELEMETRY VARIABLES
// =========================================================================
Preferences prefs;              // Non-volatile flash storage (Wi-Fi & units)
bool     use_metric      = false; // false = Imperial (F, mph), true = Metric (C, km/h)
int      map_zoom        = 13;
bool     spotify_playing = false;
uint32_t uptime_sec      = 0;
uint32_t last_weather_ms = 0;
bool     ntp_synced      = false;
PageId   current_page    = PAGE_HOME;

// Live CAN telemetry values updated from Raspberry Pi Pico 2W over UART
int      can_speed_kmh   = 0;
int      can_rpm         = 0;
int      can_coolant_c   = 0;
float    can_batt_v      = 12.6f;
int      can_engine_load = 0;           // % (0..100)
int      can_intake_c    = 0;           // Intake Air Temp in C
int      can_throttle    = 0;           // % (0..100)
uint32_t last_can_ms   = 0;             // Timestamp of last valid packet (for 2s timeout)
String   can_rx_line   = "";            // Line buffer for incoming UART characters

// =========================================================================
// MAP PSRAM BUFFERS & STREAM HELPER
// =========================================================================
static const int MAP_W = 320;
static const int MAP_H = 210;
PNG       png;
uint16_t *map_rgb565_buf    = nullptr; // Active RGB565 image buffer in PSRAM
uint16_t *decode_target_buf = nullptr; // Staging buffer used during PNG decode
lv_img_dsc_t map_img_dsc;


// =========================================================================
// LVGL UI OBJECT HANDLES (SHARED ACROSS TABS)
// =========================================================================
lv_obj_t *home_view             = nullptr;
lv_obj_t *app_shell             = nullptr;
lv_obj_t *dock_btns[PAGE_COUNT] = { nullptr };
lv_obj_t *app_pages[PAGE_COUNT] = { nullptr };
lv_obj_t *hud_label             = nullptr;
lv_obj_t *top_time_lbl          = nullptr;
lv_obj_t *top_wifi_lbl          = nullptr;
lv_obj_t *dim_overlay           = nullptr;

lv_obj_t *telem_body_lbl        = nullptr;
lv_obj_t *map_img_obj           = nullptr;
lv_obj_t *map_status_lbl        = nullptr;

lv_obj_t *spot_track_lbl        = nullptr;
lv_obj_t *spot_artist_lbl       = nullptr;
lv_obj_t *spot_play_lbl         = nullptr;
lv_obj_t *spot_bar              = nullptr;
lv_obj_t *spot_status_lbl       = nullptr;

lv_obj_t *weather_now_lbl       = nullptr;
lv_obj_t *weather_hour_lbls[4]  = { nullptr };

lv_obj_t *browser_body_lbl      = nullptr;
lv_obj_t *news_body_lbl         = nullptr;

lv_obj_t *wifi_dropdown         = nullptr;
lv_obj_t *wifi_pass_ta          = nullptr;
lv_obj_t *wifi_status_lbl       = nullptr;
lv_obj_t *wifi_kb               = nullptr;
lv_obj_t *unit_lbl              = nullptr;
lv_obj_t *bright_lbl            = nullptr;

// =========================================================================
// ASYNC REQUEST FLAGS (SET BY LVGL CALLBACKS, CONSUMED IN loop())
// Using flags keeps slow HTTP/Wi-Fi calls out of the LVGL render thread.
// =========================================================================
volatile bool req_wifi_scan     = false;
volatile bool req_wifi_connect  = false;
volatile bool req_weather_fetch = false;
volatile bool req_browser_fetch = false;
volatile bool req_news_fetch    = false;
volatile bool req_map_fetch     = false;
volatile int  req_spotify_cmd   = 0; // 1=prev, 2=play/pause, 3=next
volatile bool req_spotify_sync  = false;

String target_ssid = "";
String target_pass = "";

// =========================================================================
// ARDUINO SETUP: HARDWARE, DISPLAY, LVGL & INITIAL UI
// =========================================================================
void setup()
{
    Serial.begin(115200);
    delay(1000); // Give Serial Monitor time to attach
    Serial.println("\n[1] Booting main.ino...");
    Serial.printf("PSRAM found: %s | Free PSRAM: %u bytes\n",
              psramFound() ? "YES" : "NO", ESP.getFreePsram());

    // Temporarily disabled while debugging so GPIO 43/44 stay free for Serial logs
    //Serial1.begin(115200, SERIAL_8N1, CAN_UART_RX_PIN, CAN_UART_TX_PIN);

    // 1. Initialize Waveshare ESP32-S3 RGB LCD panel BEFORE Wi-Fi
    Serial.println("[2] Calling board->init()...");
    Board *board = new Board();
    if ((board == nullptr) || !board->init()) {
        Serial.println("ERROR: board->init() failed!");
        while (true) delay(1000);
    }

    const esp_lv_adapter_rotation_t rotation = ESP_LV_ADAPTER_ROTATE_0;
    const esp_lv_adapter_tear_avoid_mode_t tear_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_DEFAULT_RGB;
    const uint8_t frame_buffer_count = esp_lv_adapter_get_required_frame_buffer_count(tear_mode, rotation);

    LCD *lcd = board->getLCD();
    auto *lcd_bus = lcd->getBus();
    if (lcd_bus->getBasicAttributes().type == ESP_PANEL_BUS_TYPE_RGB) {
        lcd->configFrameBufferNumber(frame_buffer_count);
        static_cast<BusRGB *>(lcd_bus)->configRGB_BounceBufferSize(lcd->getFrameWidth() * 10);
    }

    Serial.println("[3] Calling board->begin()...");
    if (!board->begin()) {
        Serial.println("ERROR: board->begin() failed!");
        while (true) delay(1000);
    }

    if (board->getBacklight() != nullptr) {
        board->getBacklight()->on();
        Serial.println("[4] Backlight turned ON.");
    }

    // 2. Start LVGL adapter task with PSRAM-backed frame buffers
    Serial.println("[5] Starting LVGL adapter...");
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

    // 3. Build all LVGL screens
    Serial.println("[6] Building dashboard UI...");
    ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
    build_dashboard_ui();
    esp_lv_adapter_unlock();
    Serial.println("[7] UI built successfully!");

    // 4. Restore preferences & start Wi-Fi last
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
    Serial.println("[8] Setup complete.");
}

// =========================================================================
// ARDUINO MAIN LOOP: NON-BLOCKING TELEMETRY, NETWORK & 1-SECOND TICK
// =========================================================================
void loop()
{
    poll_can_uart();        // Defined in 06_UART.ino
    handle_wifi_tasks();    // Defined in 05_Network_Services.ino
    handle_weather_fetch(); // Defined in 05_Network_Services.ino
    handle_map_fetch();     // Defined in 05_Network_Services.ino
    handle_news_fetch();    // Defined in 05_Network_Services.ino
    handle_spotify_tasks(); // Defined in 05_Network_Services.ino
    handle_browser_test();  // Defined in 05_Network_Services.ino
    handle_1s_tick();       // Defined in 05_Network_Services.ino

    delay(20);              // Yield to FreeRTOS / LVGL render task
}