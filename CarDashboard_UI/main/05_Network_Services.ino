// =========================================================================
// FILE: 05_Network_Services.ino
// PURPOSE: Executes all async Wi-Fi/HTTPS requests (Open-Meteo, Geoapify,
//          BBC News, Spotify Web API, IP test) and the 1-second system tick.
// =========================================================================

// Exchanges Spotify Refresh Token for a new Bearer Access Token
bool spotify_refresh_access_token()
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

void handle_wifi_tasks()
{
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
        if (n < 0) lv_label_set_text_fmt(wifi_status_lbl, "Status: Scan error (%d)", n);
        else       lv_label_set_text_fmt(wifi_status_lbl, "Status: Found %d networks.", n);
        esp_lv_adapter_unlock();
        WiFi.scanDelete();
    }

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
}

void handle_weather_fetch()
{
    if (!req_weather_fetch) return;
    req_weather_fetch = false;
    last_weather_ms = millis();
    if (WiFi.status() != WL_CONNECTED) return;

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

void handle_map_fetch()
{
    if (!req_map_fetch) return;
    req_map_fetch = false;

    if (WiFi.status() != WL_CONNECTED) {
        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_label_set_text(map_status_lbl, "Connect to Wi-Fi in Settings first.");
        esp_lv_adapter_unlock();
        return;
    }
    if (strlen(GEOAPIFY_API_KEY) == 0) {
        ESP_ERROR_CHECK(esp_lv_adapter_lock(-1));
        lv_label_set_text(map_status_lbl, "Add GEOAPIFY_API_KEY in code.");
        esp_lv_adapter_unlock();
        return;
    }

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

void handle_news_fetch()
{
    if (!req_news_fetch) return;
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

void handle_spotify_tasks()
{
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
                if (spotify_refresh_access_token()) req_spotify_cmd = cmd;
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
}

void handle_browser_test()
{
    if (!req_browser_fetch) return;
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

// 1-second periodic tick: NTP clock, IP geolocation, auto-refresh, HUD, and CAN timeout check
void handle_1s_tick()
{
    static uint32_t last_1s_ms = 0;
    if (millis() - last_1s_ms < 1000) return;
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