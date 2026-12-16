# Embedded Digital Car Dashboard

## 1. Project Overview
This project is a two-board digital car dashboard prototype built to display live vehicle telemetry alongside everyday infotainment apps (Map, Weather, News, Spotify, Browser, and Settings).

We split the system across two microcontrollers so that real-time vehicle data and heavy graphics/networking do not interfere with each other:
1. **Display & UI Subsystem (Waveshare ESP32-S3 7" Touch LCD):** Runs an $800 \times 480$ LVGL touchscreen interface, connects to 2.4 GHz Wi-Fi for live APIs, and listens for vehicle telemetry over UART. *(Completed)*
2. **CAN Bus Telemetry Subsystem (Raspberry Pi Pico 2W + Waveshare Pico-CAN-B):** Runs MCP2515 hardware loopback mode to simulate OBD-II Mode `0x01` ECU queries/responses, decodes all 7 PIDs, and streams live ASCII telemetry over UART0 to the display. *(Completed)*
---

## 2. System Architecture & Hardware Connections

The two boards are powered independently via USB from a PC (or 5V supply) and share **only** a 3.3V UART signal line and a common ground (`GND`). Do **not** connect 5V between the two boards.

```mermaid
flowchart LR
    PC["PC / Laptop<br/>(5V USB Power & Debug)"]
    CAN["Waveshare Pico-CAN-B<br/>MCP2515 (Loopback Mode)<br/>OBD-II 0x7DF <-> 0x7E8"]
    PICO["Raspberry Pi Pico 2W<br/>: Query, Decode,<br/>& UART0 Bridge"]
    ESP["Waveshare ESP32-S3<br/>7-inch Touch LCD<br/>LVGL 800x480 GUI"]
    CLOUD(("Wi-Fi / HTTPS APIs<br/>Open-Meteo, Geoapify,<br/>Spotify, BBC News, NTP"))

    PC -- "5V Micro-USB<br/>(USB Debug Prints)" --> PICO
    PC -- "5V USB-C (UART Port)<br/>(Flash on UART1)" --> ESP
    CAN <-- "SPI<br/>+ 3.3V Power" --> PICO
    PICO -- "3.3V UART0 (115200 baud)<br/>GP0 TX -> GPIO 44 RXD<br/>+ Common GND" --> ESP
    ESP <--> CLOUD
```

### Physical Wiring Table and Diagram
| From | To | Signal / Purpose |
| :--- | :--- | :--- |
| Pico 2W `GP0` (`UART0 TX`) | ESP32-S3 `UART2` JST `RXD` (`GPIO 44`) | Live ASCII telemetry stream (3.3V logic) |
| Pico 2W `GND` | ESP32-S3 `UART2` JST `GND` | Common ground reference (required) |
| PC USB-C | ESP32-S3 **`UART`** port | 5V power, flashing (`UART1`), and Serial Monitor |

The connections are illustrated below in the following diagram.
![Pico 2 W and Pico-CAN-B wired to the ESP32-S3 display](docs/pico_esp32_wiring.svg)

> **Important Hardware Note (UART DIP Switch):** On the back of the Waveshare ESP32-S3-Touch-LCD-7, hardware `UART0` (`GPIO 43` TX / `GPIO 44` RX) is routed between `UART1` (USB-C) and `UART2` (JST header) via a physical DIP switch.
> * Set the switch to **`UART1`** when uploading new Arduino code.
> * Flip the switch to **`UART2`** and press **RESET** after flashing so `Serial` receives live data from the Pico 2W.

---

## 3. How the Two Subsystems Fit Together (Input / Output Contract)

Even though the two boards run separate codebases, they communicate through one simple UART text protocol. As long as the Pico 2W sends packets in this exact format, the ESP32-S3 dashboard will display them automatically.

### Expected UART Input (Pico 2W $\rightarrow$ ESP32-S3)
- **Settings:** `115200` baud, `8N1`, 3.3V TTL logic.
- **Update Rate:** 4 Hz (one line every `250 ms`).
- **Packet Format:** One newline-terminated (`\n`) ASCII string containing 7 comma-separated fields in **Metric** units:
  ```text
  SPD:51,RPM:2075,COOL:77,BAT:14.1,LOAD:42,IAT:28,THR:35\n
  ```

| Field | OBD-II PID | Meaning | Expected Unit |
| :--- | :--- | :--- | :--- |
| `SPD` | `0x0D` (`PID_VEHICLE_SPEED`) | Vehicle Speed | $\text{km/h}$ (integer) |
| `RPM` | `0x0C` (`PID_ENGINE_RPM`) | Engine Speed | $\text{rpm}$ (integer) |
| `COOL` | `0x05` (`PID_COOLANT_TEMP`) | Coolant Temperature | $^{\circ}\text{C}$ (integer) |
| `BAT` | `0x42` (`PID_MODULE_VOLT`) | Control Module / Battery Voltage | $\text{V}$ (float, 1 decimal) |
| `LOAD` | `0x04` (`PID_ENGINE_LOAD`) | Calculated Engine Load | $\%$ (integer, 0–100) |
| `IAT` | `0x0F` (`PID_INTAKE_TEMP`) | Intake Air Temperature | $^{\circ}\text{C}$ (integer) |
| `THR` | `0x11` (`PID_THROTTLE`) | Throttle Position | $\%$ (integer, 0–100) |

### Expected Dashboard Output (ESP32-S3)
- **Live State:** When valid packets arrive, the Telemetry page header shows `[LIVE (CAN 500 kbps)]` and updates all 7 values in real time.
- **Unit Conversion:** The ESP32-S3 automatically converts $\text{km/h} \rightarrow \text{mph}$ and $^{\circ}\text{C} \rightarrow {}^{\circ}\text{F}$ when the user toggles Imperial/Metric in the **Settings** app.
- **Timeout Behavior:** If no valid packet arrives for **2 seconds**, the Telemetry header automatically switches to `[WAITING FOR PICO UART...]`.

---

## 4. Display Software Architecture (ESP32-S3)

The Arduino sketch is split into 7 `.ino` files inside the `main/` folder. Arduino IDE compiles `main.ino` first and then appends `01_` through `06_` in alphabetical order, so all modules share the global state declared in `main.ino`.

```mermaid
flowchart TD
    MAIN["main.ino<br/>Config, Globals, setup(), loop()"]
    UART["06_UART.ino<br/>Serial (UART0) Non-Blocking Reader"]
    TELEM["04_CAN_Telemetry.ino<br/>Packet Parser & Unit Conversion"]
    NET["05_Network_Services.ino<br/>Wi-Fi, Weather, Map, News, Spotify, 1s Tick"]
    HELP["01_Helpers_Nav.ino<br/>Page Switching, JSON & PSRAM PNG Helpers"]
    CB["02_UI_Callbacks.ino<br/>Touch Events -> Set Async Flags"]
    UI["03_UI_Pages.ino<br/>LVGL 800x480 Screens, Dock & HUD"]

    MAIN --> UART
    UART -- "Complete ASCII Line" --> TELEM
    MAIN --> NET
    MAIN --> UI
    UI --> CB
    CB -- "Volatile Request Flags" --> NET
    CB --> HELP
    NET --> HELP
    TELEM -- "LVGL Mutex Lock" --> UI
    NET -- "LVGL Mutex Lock" --> UI
```

### File Directory & Responsibilities (`main/` folder)
| File | Purpose |
| :--- | :--- |
| **`main.ino`** | Entry point. Holds includes, API keys, global state, LVGL widget handles, `setup()` (initializes RGB LCD before Wi-Fi), and `loop()` (calls all UART and network handlers). |
| **`01_Helpers_Nav.ino`** | Page switching (`switch_to_page`), WMO weather text lookup, JSON extractors, and PSRAM PNG stream helpers. |
| **`02_UI_Callbacks.ino`** | Touch event handlers for Settings and app buttons. Sets non-blocking flags instead of running HTTP calls on the UI thread. |
| **`03_UI_Pages.ino`** | Builds the $4 \times 2$ Home grid, left dock, all 8 app pages, top clock/Wi-Fi bar, bottom-right CPU/uptime HUD, and brightness dimmer. |
| **`04_CAN_Telemetry.ino`** | Parses the 7-field UART packet (`sscanf`) and formats the Telemetry page text (Metric or Imperial). |
| **`05_Network_Services.ino`** | Runs async Wi-Fi scan/connect, Open-Meteo weather, Geoapify static map (decoded in PSRAM), BBC News RSS, Spotify API, and the 1-second tick. |
| **`06_UART.ino`** | Polls incoming bytes from `Serial` (hardware `UART0` on `GPIO 44` RX at `115200` baud) without blocking LVGL. |
| **`esp_lv_adapter_arduino.*` / `esp_panel_board_custom_conf.h`** | Board-specific Waveshare RGB display, touch, and LVGL adapter configuration files (keep in `main/`). |

---

## 5. Quick Guide
- **Change API keys (Geoapify / Spotify) or default GPS/timezone:** Top of `main.ino`.
- **Add or remove a CAN telemetry signal (PID):**
  1. Add the PID query/decode in the Pico `obd_sim` source and append it to the `snprintf` packet.
  2. Add the global variable in `main.ino`.
  3. Update `sscanf()` and `update_telemetry_text()` in `04_CAN_Telemetry.ino`.
  4. Check the line-length limit (`120` chars) in `06_UART.ino`.
- **Edit UI layout, colors, or fonts:** `03_UI_Pages.ino`.
- **Change what happens when a button is tapped:** `02_UI_Callbacks.ino`.
- **Change weather/map/news/Spotify API URLs or refresh timers:** `05_Network_Services.ino`.

---

## 6. CAN Transceiver & Pico 2W Subsystem (`obd_sim`)

The Pico 2W + Waveshare Pico-CAN-B firmware implements an end-to-end OBD-II CAN simulator and UART bridge:
- **MCP2515 Hardware Loopback:** Configures the MCP2515 over SPI into loopback mode (`CANCTRL = 0x40`, verified via `CANSTAT >> 5 == 2`) with receive filters disabled (`RXB0CTRL = 0x60`).
- **Simulated ECU & OBD-II Decoder:** Sends standard Mode `0x01` functional requests (`0x7DF`) for all 7 PIDs (`0x0D`, `0x0C`, `0x05`, `0x42`, `0x04`, `0x0F`, `0x11`), generates smooth sine-wave simulated ECU replies (`0x7E8`, Mode `0x41`), and decodes the raw CAN bytes back into physical units (`VehicleTelemetry`).
- **UART0 Bridge:** Streams the formatted 7-field ASCII packet over `uart0` (`GP0` TX at `115200` baud) every `250 ms` while printing `[CAN->DEC]` debug copies over USB.
- **Transitioning to a Real Vehicle:** Switch `enter_loopback()` to Normal mode (`CANCTRL = 0x00`), remove the local `ecu_handle()` call inside `query()`, and connect the Pico-CAN-B `CANH`/`CANL` terminals to the vehicle OBD-II port (pins 6 and 14).

---

## 7. How to Build, Flash, and Run

### 7.1 Display Side (ESP32-S3)
1. **Open the Project:** Open `main/main.ino` in Arduino IDE 2.x. All 7 `.ino` tabs load automatically.
2. **Board Settings (`Tools` menu):**
   - **Board:** `ESP32S3 Dev Module`
   - **USB CDC On Boot:** `Disabled`
   - **Flash Mode:** `QIO 80MHz`
   - **Flash Size:** `8MB (64Mb)` (or `16MB` to match your board)
   - **PSRAM:** `OPI PSRAM` *(Required — without OPI PSRAM, the 800×480 frame buffers fail with `ESP_ERR_NO_MEM`)*
   - **Partition Scheme:** `Huge APP (3MB No OTA/1MB SPIFFS)`
3. **Flash Firmware:**
   - Flip the physical DIP switch on the back of the display to **`UART1`**.
   - Connect USB-C to the board's **`UART`** port, select the active port under **Tools > Port**, and click **Upload**.
4. **Run with Telemetry:**
   - Connect the Pico 2W (`GP0` $\rightarrow$ `UART2 RXD`, `GND` $\rightarrow$ `UART2 GND`).
   - Flip the physical DIP switch on the back of the display to **`UART2`** and press **RESET**.
   - Open the **Telemetry** app on the touchscreen to verify `[LIVE (CAN 500 kbps)]` data.
5. **Connect Wi-Fi (Optional Apps):**
   - Open **Settings**, tap **Scan**, pick a **2.4 GHz** network (ESP32-S3 does not support 5 GHz), enter the password, and tap **Connect & Save**. Credentials persist in flash across reboots.

### 7.2 CAN Transceiver & Pico 2W Side (`obd_sim`)

1. **Install the toolchain (one time):**
   - Install **Visual Studio Code** (tested on 1.101.0).
   - Open the **Extensions** panel, search for **Raspberry Pi Pico** (publisher: Raspberry Pi), and click **Install**.
   - The extension downloads and manages the Pico SDK, ARM compiler, CMake, Ninja and `picotool`, so none of these need to be installed separately.
   - This project was built with **Pico SDK `2.3.1`**, **toolchain `15_2_Rel1`** and **picotool `2.3.1`** (these match the header of `CMakeLists.txt`).
2. **Open / import the project:**
   - Make sure the Waveshare **Pico-CAN-B** example `lib/` folder (containing `MCP2515/` and `Config/`) sits next to `obd_sim.c`.
   - In VS Code choose **File > Open Folder** and open the `spi_check/` folder. When the extension asks to configure the project, accept. (If it doesn't, press `Ctrl+Shift+P` and run **Raspberry Pi Pico: Import Project**.)
3. **Extension settings for the Pico 2 W:**
   - **Board:** `pico2_w` (Raspberry Pi Pico 2 W). This must match the line `set(PICO_BOARD pico2_w ...)` in `CMakeLists.txt`.
   - **Architecture:** Arm (Cortex-M33, the default for the Pico 2 W). Do not select RISC-V.
   - **SDK version:** `2.3.1`  |  **Toolchain:** `15_2_Rel1`  |  **picotool:** `2.3.1`
   - **Build type:** `Release` (use `Debug` only if you plan to attach a debugger).
   - **Stdio:** USB output is **enabled** and hardware UART output is **disabled** for both targets in `CMakeLists.txt`.
4. **Build:**
   - Click **Compile** in the Raspberry Pi Pico sidebar (or the status-bar build button).
   - If the build fails with `cannot find MCP2515.h`, the `lib/` folder is missing or in the wrong place. If it fails with `undefined reference to MCP2515_Init` or `DEV_Module_Init`, the Waveshare `lib/` source files need to be added to `add_executable(obd_sim ...)` in `CMakeLists.txt`.
5. **Flash the Pico 2 W:**
   - Hold the **BOOTSEL** button on the Pico, plug in the USB cable, then release the button. A drive named **`RP2350`** appears.
   - Drag `build/spi_check.uf2` onto the drive first to verify the CAN chip, then do the same with `build/obd_sim.uf2` for the real program. (Alternatively, use **Run Project (USB)** in the extension sidebar.) The Pico reboots automatically after the copy.
6. **Check the output on USB (serial monitor):**
   - Open any serial monitor on the Pico's USB port.
   - `spi_check` should print `Loopback Mode Active` and then `--> PASS` every second.
   - `obd_sim` waits 5 seconds (`boot 0` … `boot 4`), prints `CAN mode = 2 (loopback)`, then prints a `[CAN->DEC] SPD:...,RPM:...` line about every 250 ms.
7. **Run with telemetry:**
   - Connect the Pico 2W (`GP0` $\rightarrow$ `UART2 RXD`, `GND` $\rightarrow$ `UART2 GND`) and power both boards from USB. Do not connect 5V between them.
   - Flip the physical DIP switch on the back of the display to **`UART2`** and press **RESET**.
   - Open the **Telemetry** app on the touchscreen to verify `[LIVE (CAN 500 kbps)]` data. If it stays on `[WAITING FOR PICO UART...]`, recheck the DIP switch and the `GP0` wire.


---

## 8. Reference Links & Resources
- **Display Hardware & Pinout Datasheet:** [Waveshare ESP32-S3-Touch-LCD-7 Docs](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7)
- **CAN Transceiver Hardware Wiki:** [Waveshare Pico-CAN-B Wiki](https://www.waveshare.com/wiki/Pico-CAN-B)
- **Spotify Developer Dashboard (Token Management):** [Spotify App Dashboard](https://developer.spotify.com/dashboard/60361173caed49f5b71999d877d0cb9b)
- **Geoapify Map API Keys:** [Geoapify Project Keys](https://myprojects.geoapify.com/api/CY6tuMZS12SEfjmqXoZa/keys)
