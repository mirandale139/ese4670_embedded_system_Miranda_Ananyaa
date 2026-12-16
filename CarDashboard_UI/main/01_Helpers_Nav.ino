// =========================================================================
// FILE: 01_Helpers_Nav.ino
// PURPOSE: Navigation logic, weather code lookup, lightweight JSON parsers,
//          and PSRAM stream/PNG decoding helpers.
// =========================================================================

// Converts Open-Meteo WMO weather codes into human-readable descriptions
const char *wmo_to_text(int code)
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

// Switches between the 4x2 Home Grid and any App Page in the dock shell
void switch_to_page(PageId target)
{
    if (wifi_kb != nullptr) lv_obj_add_flag(wifi_kb, LV_OBJ_FLAG_HIDDEN);

    PageId prev = current_page;
    current_page = target;

    if (target == PAGE_HOME) {
        lv_obj_add_flag(app_shell, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(home_view, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    // Show only the requested page; hide all other pages
    for (int i = 1; i < PAGE_COUNT; i++) {
        if (app_pages[i] == nullptr) continue;
        if (i == target) lv_obj_clear_flag(app_pages[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(app_pages[i], LV_OBJ_FLAG_HIDDEN);
    }

    // Highlight the active icon in the left navigation dock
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

void nav_btn_cb(lv_event_t *e)
{
    PageId target = (PageId)(intptr_t)lv_event_get_user_data(e);
    switch_to_page(target);
}

// PNGdec callback: writes each decoded scanline into the off-screen PSRAM buffer
int png_draw_cb(PNGDRAW *pDraw)
{
    if (decode_target_buf && pDraw->y < MAP_H) {
        png.getLineAsRGB565(pDraw, &decode_target_buf[pDraw->y * MAP_W], PNG_RGB565_LITTLE_ENDIAN, 0xffffffff);
    }
    return 1;
}

// Stream adapter that writes HTTP response bytes directly into a PSRAM buffer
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

// --- LIGHTWEIGHT JSON PARSING HELPERS ---
String extract_json_num(const String &json, const char *key)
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

void extract_json_array_4(const String &json, const char *key, String out[4])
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

String extract_json_str(const String &json, const char *key, int from_idx = 0)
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