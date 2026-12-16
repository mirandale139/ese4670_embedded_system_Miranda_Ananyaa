# CarDashboard_UI — Screen Setup & Code

Welcome to the `main/` sketch folder! This branch contains the complete touchscreen interface for the **Waveshare ESP32-S3 7-inch Touch LCD (800×480)** built with **LVGL (Light and Versatile Graphics Library)** and Arduino.

This guide is written to set up the screen from scratch and understand how all 7 `.ino` files and the board adapter files work together.

---

## 1. Folder Structure Overview

Everything needed to compile and upload the dashboard lives together inside the `main/` folder:

```text
main/
├── README.md                       <-- You are here
├── main.ino                        <-- Start here: Config, global variables, setup(), loop()
├── 01_Helpers_Nav.ino              <-- Page switching, JSON/weather helpers, PNG buffer helper
├── 02_UI_Callbacks.ino             <-- What happens when you tap a button or move a slider
├── 03_UI_Pages.ino                 <-- Draws the Home screen, dock, and all 8 app pages
├── 04_CAN_Telemetry.ino            <-- Parses car data & converts Metric/Imperial units
├── 05_Network_Services.ino         <-- Wi-Fi, Weather, Maps, News, Spotify, and 1s clock tick
├── 06_UART.ino                     <-- Reads raw text coming from the Raspberry Pi Pico 2W
├── esp_lv_adapter_arduino.cpp      <-- Connects LVGL to the Waveshare LCD & Touch hardware
├── esp_lv_adapter_arduino.h        <-- Header file for the LVGL adapter
└── esp_panel_board_custom_conf.h   <-- Pin & timing settings for the 7" RGB screen
```

Because all `.ino`, `.cpp`, and `.h` files are already inside `main/`, opening `main.ino` in Arduino IDE automatically loads the entire project as tabs and no extra file moving is required.

---

## 2. How to Set Up the Screen (Step-by-Step)

### Step A: Install Required Libraries in Arduino IDE
Open **Arduino IDE 2.x** $\rightarrow$ **Library Manager** (left sidebar) and install:
1. **`lvgl`** (version **8.3.x** — do *not* install v9.x, as the API is different).
2. **`ESP32_Display_Panel`** (by Espressif / Waveshare).
3. **`ESP32_IO_Expander`** (required for the board's CH422G chip).
4. **`PNGdec`** (by Larry Bank — used to decode live static map images).

*(Built-in ESP32 libraries like `WiFi`, `HTTPClient`, `Preferences`, and `base64` come automatically with the ESP32 board package.)*

### Step B: Configure Arduino IDE Board Settings
In Arduino IDE, go to **Tools** and match these settings for the **Waveshare ESP32-S3-Touch-LCD-7**:
* **Board:** `ESP32S3 Dev Module`
* **USB CDC On Boot:** `Enabled` (so you can see Serial Monitor logs over USB)
* **Flash Size:** `8MB (64Mb)` or `16MB` (match your board)
* **PSRAM:** `OPI PSRAM` *(Critical! The 800×480 screen and Map images require PSRAM)*
* **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)`

### Step C: Flash and Run (UART DIP Switch)
On the back of the Waveshare 7" board, there is a tiny physical **UART DIP switch** (`UART1` / `UART2`):
1. Flip the switch to **`UART1`**.
2. Plug your USB-C cable into the board's **`USB`** port (right-most USB-C port).
3. Open `main/main.ino` in Arduino IDE and click **Upload**.
4. Once the dashboard appears on the screen, flip the switch to **`UART2`** so the screen can receive live car telemetry from the Raspberry Pi Pico 2W.

---

## 3. Dual-Core ESP32-S3 Multitasking (using Flags & Locks)
The ESP32-S3 is a dual-core chip running FreeRTOS. **Core 0 **handles the low-level Wi-Fi/TCP-IP stack. **Core 1** runs two separate programs at the same time:

1. Program 1: The UI thread (LVGL task) to draw the 800x480 screen, animate scrolling text, and detect finger taps.
2. Program 2: The Worker thread (Arduino loop()) to do the slow or heavy tasks such as fetching Wi-Fi APIs, decoding map PNGs, and reading UART bytes from the Pico 2W.
Because these two tasks run independently and share the same screen, we decided to follow two strict rules to prevent freezes and crashes

1. **Rule 1: Use Flags for slow tasks to prevent freezes.** Never make a Wi-Fi or HTTP request inside a button callback because if you do, the UI task pauses while waiting for the internet and freezes the screen. Instead, tapping a button simply sets a boolean flag (such as `req_weather_fetch = true;`) and exit immediately. Then the Worker task `loop()` seees the flag a few milliseconds later and safely downloads the data in the background.
2. **Rule 2: Use Locks before updating the screen to prevent crashes.** If `loop()` changes a label's text at the exact moment LVGL is reading it to draw pixels, a race condition occurs and causes visual crash. Instead, whenever `loop()` needs to update any text or image on the screen, wrap the update in a mutex lock:
   ```cpp
   esp_lv_adapter_lock(-1);   // Pause LVGL rendering for a moment, lock the UI
   lv_label_set_text(...);    // Safely change the text
   esp_lv_adapter_unlock();   // Release the lock so LVGL resumes rendering
   ```

---

## 4. Plain-English Walkthrough of Every File

### `main.ino` — The Control Center
* **What it does:** Starts the hardware and coordinates all the other files.
* **Key sections:**
  * **API Keys & Defaults:** Stores your Geoapify Map key, Spotify tokens, and default GPS location/timezone.
  * **App List (`APPS[]`):** A simple table listing all 8 apps, their icons, and their accent colors.
  * **Global State:** Stores current car data (`can_speed_kmh`, `can_rpm`, etc.), current page, and Metric/Imperial setting.
  * **UI Handles:** Pointers (`lv_obj_t *`) to labels and buttons so other files can update them.
  * **`setup()`:** Connects to saved Wi-Fi, starts the 7" RGB LCD + touch screen, starts LVGL, and calls `build_dashboard_ui()`.
  * **`loop()`:** Runs forever, calling one function from each module (`poll_can_uart()`, `handle_weather_fetch()`, etc.) every 20 ms.

### `01_Helpers_Nav.ino` — Tools & Page Switching
* **What it does:** Holds small utility functions used by multiple files.
* **Key functions:**
  * `switch_to_page(PageId target)`: Hides the old screen, shows the new app page, and highlights the active icon on the left dock.
  * `wmo_to_text(int code)`: Turns weather API numbers (like `0` or `61`) into words (`"Clear Sky"`, `"Rain"`).
  * `extract_json_num()` / `extract_json_str()`: Lightweight text search functions that pull values out of Weather and Spotify JSON responses without needing a heavy JSON library.
  * `PsramStream` & `png_draw_cb()`: Helpers that save downloaded map PNGs into external PSRAM memory and convert them into screen pixels (RGB565).

### `02_UI_Callbacks.ino` — Button Taps & Sliders
* **What it does:** Every time your finger taps a button, toggles a switch, or drags a slider, LVGL calls a function in this file.
* **Examples:**
  * `scan_btn_cb()` / `connect_btn_cb()`: Sets `req_wifi_scan = true` or `req_wifi_connect = true`.
  * `unit_switch_cb()`: Saves Metric vs. Imperial to flash memory (`Preferences`), immediately updates the Telemetry screen, and triggers a fresh weather download.
  * `bright_slider_cb()`: Adjusts the transparency of a black overlay (`dim_overlay`) on top of the screen to dim the display.
  * `map_zoom_cb()` / `spotify_btn_cb()`: Changes map zoom or toggles Spotify play/pause and sets the matching request flag.

### `03_UI_Pages.ino` — Drawing the Screen
* **What it does:** Runs **once** at boot to create every visual element on the 800×480 screen.
* **Key functions:**
  * `build_dashboard_ui()`: Creates the **Home Screen** (4×2 grid of app tiles), the **Left Navigation Dock** (80px wide), and the **Top Layer Overlays** (clock, Wi-Fi icon, bottom-right CPU/uptime HUD, and brightness dimmer).
  * `create_app_page()`: Builds the inside of each of the 8 app cards (Telemetry, Map, Spotify, Weather, Browser, News, Settings, and DashCam).

### `04_CAN_Telemetry.ino` — Car Data Parser & Formatter
* **What it does:** Turns raw text from the Pico 2W into readable car stats on the Telemetry page.
* **Key functions:**
  * `parse_can_telemetry_line()`: Uses `sscanf()` to read a line like `SPD:51,RPM:2075,COOL:77,BAT:14.1,LOAD:42,IAT:28,THR:35` and stores the numbers in the global variables.
  * `update_telemetry_text()`: Checks if a packet arrived in the last 2 seconds (`[LIVE (CAN 500 kbps)]` vs `[WAITING FOR PICO UART...]`), converts $\text{km/h} \rightarrow \text{mph}$ and $^{\circ}\text{C} \rightarrow {}^{\circ}\text{F}$ if Imperial is active, and updates `telem_body_lbl`.

### `05_Network_Services.ino` — Internet APIs & 1-Second Clock
* **What it does:** Checks the volatile request flags in `loop()` and performs all Wi-Fi/HTTPS work.
* **Key functions:**
  * `handle_wifi_tasks()`: Scans 2.4 GHz networks or connects and saves credentials to flash.
  * `handle_weather_fetch()`: Calls Open-Meteo for current temperature + 4-hour forecast.
  * `handle_map_fetch()`: Downloads a static dark-mode PNG from Geoapify into PSRAM, decodes it off-screen (double-buffered so the screen never flickers), and displays it.
  * `handle_news_fetch()`: Downloads BBC World RSS XML and extracts the top 4 headlines.
  * `handle_spotify_tasks()`: Sends Play/Pause/Next/Prev commands and syncs the current song title, artist, and progress bar (auto-refreshing the OAuth token if it expires).
  * `handle_1s_tick()`: Runs once per second to sync NTP time, detect location by IP, update the CPU/uptime HUD, and check if the Pico UART link timed out.

### `06_UART.ino` — Talking to the Pico 2W
* **What it does:** Manages the physical wire connection to the Raspberry Pi Pico 2W.
* **Key functions:**
  * `init_can_uart()`: Starts `Serial1` at `115200` baud on `GPIO 44` (RX) and `GPIO 43` (TX).
  * `poll_can_uart()`: Reads incoming characters one by one without waiting. As soon as it sees a newline (`\n`), it hands the finished line to `parse_can_telemetry_line()` in `04_CAN_Telemetry.ino`.

### Board Adapter Files (`esp_lv_adapter_arduino.*` & `esp_panel_board_custom_conf.h`)
* **What they do:** Low-level Waveshare/Espressif hardware glue that configures the 800×480 RGB LCD pins, GT911 touch controller, and LVGL frame buffers. You normally do **not** need to edit these files.

---

## 5. Trace Two Real Examples

### Example 1: What happens when you tap "Refresh" on the Weather page?
1. **`03_UI_Pages.ino`** created the Refresh button and linked it to `weather_refresh_cb`.
2. You tap the button $\rightarrow$ **`02_UI_Callbacks.ino`** runs `weather_refresh_cb()`, changes the text to `"Fetching live weather..."`, and sets `req_weather_fetch = true`.
3. On the next cycle, **`main.ino`**'s `loop()` calls `handle_weather_fetch()` in **`05_Network_Services.ino`**.
4. **`05_Network_Services.ino`** downloads the JSON, uses **`01_Helpers_Nav.ino`** to extract the numbers, locks LVGL, and updates the Weather labels.

### Example 2: What happens when the Pico 2W sends a car speed update?
1. **`06_UART.ino`** (`poll_can_uart()`) collects characters from `Serial1` until `\n`.
2. It passes the full string to **`04_CAN_Telemetry.ino`** (`parse_can_telemetry_line()`).
3. **`04_CAN_Telemetry.ino`** parses the numbers, locks LVGL, and calls `update_telemetry_text()` to refresh the Telemetry page.

---

## 6. Troubleshooting

* **Screen is black or crashes on boot / Map fails to load**
  * Check **Tools** $\rightarrow$ **PSRAM** in Arduino IDE and make sure **`OPI PSRAM`** is enabled.
* **Telemetry stays on `[WAITING FOR PICO UART...]`**
  * Check that the physical DIP switch on the back of the display is flipped to **`UART2`** (not `UART1`).
  * Verify **Pico `GP0`** $\rightarrow$ **ESP32 `UART2 RXD`** and **Pico `GND`** $\rightarrow$ **ESP32 `UART2 GND`**.
* **Wi-Fi won't find my network**
  * The ESP32-S3 only supports **2.4 GHz** Wi-Fi (5 GHz networks will not appear in the scan list).
