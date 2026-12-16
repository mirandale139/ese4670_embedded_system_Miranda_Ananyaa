# CarDashboard_CAN — Pico 2W OBD-II Simulator & UART Bridge

Welcome to the Pico project folder! This code runs on a **Raspberry Pi Pico 2 W** with a **Waveshare Pico-CAN-B Module** (MCP2515 CAN controller). It is used to simluate a car's engine computer and obtains real-time data just as an OBD-II tool device would. After simulating values, the set-up then forwards the decoded numbers over UART to the **Waveshare ESP32-S3 7" touchscreen** dashboard.

This guide is written to set up the Pico from scratch and understand how all of the `.c` / `.h` files and the CMake build files work together.

---

## 1. Folder structure overview

Everything needed to build both firmware images lives together in one project folder:

```text
pico_obd/
├── README.md                <-- You are here
├── CMakeLists.txt           <-- Build recipe: defines the 2 firmware targets below
├── pico_sdk_import.cmake    <-- Standard Pico SDK locator (do not edit)
├── spi_check.c              <-- TARGET 1: Step-by-step MCP2515 loopback self-test (USB output only)
├── obd_sim.c                <-- TARGET 2: Start here: OBD-II simulator + UART bridge to the dashboard
├── mcp2515.c                <-- Small hand-written MCP2515 driver (SPI register read/write, send/receive)
├── mcp2515.h                <-- Header for the driver above
└── lib/                     <-- Waveshare Pico-CAN-B example library (used by obd_sim.c)
    ├── MCP2515/MCP2515.h        (MCP2515_Init, CAN_READ / CAN_WRITE commands)
    └── Config/DEV_Config.h      (DEV_Module_Init, DEV_SPI_WriteByte, DEV_Digital_Write, ...)
```

The build produces two separate `.uf2` files:

| Target | Output file | Purpose |
|---|---|---|
| `spi_check` | `build/spi_check.uf2` | Proves the MCP2515 chip is wired correctly (loopback TX/RX test) |
| `obd_sim` | `build/obd_sim.uf2` | The real program: simulated car + UART feed to the dashboard |

> **Note:** `obd_sim.c` includes the libraries `./lib/MCP2515/MCP2515.h` and `./lib/Config/DEV_Config.h`, which both were sourced from Waveshare's Pico-CAN-B demo code. Copy that `lib/` folder next to `obd_sim.c` (see Troubleshooting if the build can't find it).

---

## 2. Setting up the Raspberry Pi Pico 2 W

### Step A: Install the toolchain
1. Install **VS Code** and the **Raspberry Pi Pico** extension to handle installing the SDK, compiler, CMake and `picotool`.
2. This project relied on:
   * **Pico SDK:** `2.3.1`
   * **Toolchain:** `15_2_Rel1`
   * **picotool:** `2.3.1`
3. Open the project folder in VS Code. Prompt the extension to import/configure the project.

### Step B: Modify board settings
Confirm the values set in the `CMakeLists.txt`:
* **Board:** `pico2_w` (`set(PICO_BOARD pico2_w ...)`)
* **USB serial output:** `Enabled` (`pico_enable_stdio_usb(... 1)`) to allow for display in serial monitor
* **Hardware UART output (stdio):** `Disabled` (`pico_enable_stdio_uart(... 0)`) so `uart0` is free to talk to the dashboard instead of printing logs
* **Libraries linked:** `pico_stdlib`, `hardware_spi`, and `hardware_uart` for `obd_sim`

### Step C: Wire everything up
1. Use the pin headers to connect the **Pico-CAN-B** board onto the Pico 2 W.
2. Connect the Pico to the dashboard screen with just **two wires**:

| Pico 2 W | → | ESP32-S3 7" board |
|---|---|---|
| `GP0` (UART0 **TX**) | → | `UART2 RXD` |
| `GND` | → | `UART2 GND` |

   *(Since data only flows one way from Pico → ESP32, wire only the `RX` of the touch board and the `TX` of the Pico along with the grounds.

### Step D: Flashing and running the program
1. Hold the **BOOTSEL** button on the Pico, plug in USB, and release. This should upload the code onto the device.
2. Open a serial monitor on the Pico's USB port. You should see `Loopback Mode Active` followed by a `--> PASS` line every second.
4. The Pico waits **5 seconds** (`boot 0` … `boot 4`) so you can open the serial monitor, then starts streaming. On the dashboard (UART DIP switch set to `UART2`), the Telemetry page on the dashboard should change from `[WAITING FOR PICO UART...]` to `[LIVE (CAN 500 kbps)]`.

---

## 3. CAN Loopback mode to simulate ECU data

The Pico plays **both** sides of UART communication with the MCP2515 **loopback mode**. In loopback mode, any frame the chip transmits is delivered straight back into its own receive buffer and never touches the CAN bus wires.

4-step cycle per query:

1. **Scan tool role:** the Pico sends an OBD-II request on ID `0x7DF` such as *"Mode 01, PID 0x0C"* (engine RPM).
2. **Loopback:** the chip hands the request right back to the Pico's receive buffer.
3. **ECU role:** the Pico reads that request, calculates a realistic value, and sends a reply on ID `0x7E8` (the first ECU's reply ID).
4. **Scan tool role again:** the reply loops back too, and the Pico decodes it with the standard OBD-II formulas.

Because the numbers go through the *real* OBD-II encode → decode formulas, this code can later be pointed at a real car (switch the chip from loopback to normal mode) with the decoding half already working.

### What values can be expected?
All values follow a smooth sine wave `s` so the metrics all sweep up and down:

| Telemetry key | OBD-II PID | Simulated range |
|---|---|---|
| `SPD` (km/h) | `0x0D` | 0 – 105 |
| `RPM` | `0x0C` | 800 – 3300 |
| `COOL` (°C) | `0x05` | 65 – 90 |
| `BAT` (V) | `0x42` | 13.8 – 14.3 |
| `LOAD` (%) | `0x04` | 20 – 70 |
| `IAT` (°C) | `0x0F` | fixed 25 |
| `THR` (%) | `0x11` | 10 – 50 |

---

## 4. Code walkthrough

### `obd_sim.c`
* **Purpose:** Includes the simulation, request/decode logic, and the UART output to the dashboard.
* **Key sections:**
  * **UART settings:** `uart0` at `115200` baud, `GP0` = TX, `GP1` = RX (unused).
  * **OBD-II constants:** the request ID `0x7DF`, reply ID `0x7E8`, Mode 01 (`0x01`) / positive response (`0x41`), and the PID numbers for each value.
  * **`VehicleTelemetry` struct:** holds the latest decoded numbers that get sent to the dashboard.
  * **MCP2515 register names:** the handful of chip registers this file touches directly.
  * **`TEST_UNSUPPORTED_PID`:** set to `1` to also ask for a fake PID (`0x99`) each cycle and confirm the code prints `no response`.
* **Key functions:**
  * `wr()` / `rd()` functions: Write or read one MCP2515 register over SPI (using Waveshare's `DEV_*` helpers).
  * `enter_loopback()`: Puts the chip in configuration mode, turns off message filters (`RXB0CTRL = 0x60`) so every frame is accepted, switches to loopback mode, and checks `CANSTAT` to confirm it worked (mode `2` = loopback).
  * `can_send()`: Loads an ID + up to 8 data bytes into transmit buffer 0, sets `TXREQ`, then polls (up to 100 ms) until the chip says the frame was sent. Returns `-1` on timeout.
  * `can_recv()`: Checks the `RX0IF` flag; if a frame is waiting, reads its ID and data, clears the flag, and returns the data length (or `-1` if nothing is waiting).
  * `support_mask()` / `put_mask()` / `SUPPORTED[]`: Build PID-specific bit masks (PIDs `0x00`, `0x20`, `0x40`).
  * `pid_data()`: Given a parameter ID (PID), returns the encoded raw bytes for the current point on the sine wave (for example RPM is encoded as `rpm × 4` in two bytes, and temperatures are encoded as `°C + 40`).
  * `ecu_handle()`: Takes a request frame, calls `pid_data()`, and sends back a reply on `0x7E8`. If the PID is unsupported it sends nothing.
  * `decode_obd2_frame()`: The reverse of `pid_data()`. Applies the standard formulas to turn raw bytes back into real numbers and stores them in the `VehicleTelemetry` struct.
  * `query()`: Runs the full 4-step cycle from Section 3 for one PID. Prints `TX timeout` or `PID xx: no response` if something fails.
  * `main()`: Starts USB + UART, waits 5 s, initializes the CAN chip, enters loopback (stops with an error message if it can't), then loops forever: query all 7 PIDs, build one text line, print it over USB, send it over UART, sleep 250 ms.

### `mcp2515.c` / `mcp2515.h` — Hand-written MCP2515 driver
* **Purpose:** A small standalone driver that talks to the CAN chip directly over the Pico's `spi0` (1 MHz) without the Waveshare library.
* **Key functions:**
  * `mcp2515_init_loopback()`: Resets the chip, confirms configuration mode, sets **500 kbps** timing for a 16 MHz crystal (`CNF1 = 0x00`, `CNF2 = 0xD0`, `CNF3 = 0x82`), turns off filters, and enters loopback mode.
  * `can_send_std()`: Packs an 11-bit ID and up to 8 data bytes into transmit buffer 0 and fires a Request-To-Send command.
  * `can_receive_std()`: Returns `true` and fills in the ID, data and length if a frame is waiting in receive buffer 0.
  * Internal helpers `mcp2515_reset()`, `_read_reg()`, `_write_reg()`, `_bit_modify()`: the raw SPI commands (`0xC0`, `0x03`, `0x02`, `0x05`).
* **Where it's used:** `spi_check.c` has its own copy of this same logic, and `CMakeLists.txt` also compiles `mcp2515.c` into `obd_sim`, although `obd_sim.c` currently uses Waveshare's library instead.

### `spi_check.c` — Hardware self-test
* **Purpose:** Validates wiring and CAN chip before running the simulator.
* **How it works:** Initializes the chip in loopback mode, then every second sends the frame `0x123: 11 22 33 44 55 66 77 <counter>`, waits 10 ms, and tries to receive it. It prints `--> PASS` with the received bytes, or `FAIL` with the `CANINTF` and `EFLG` registers to help debug.

### `CMakeLists.txt` / `pico_sdk_import.cmake` — The build
* **Purpose:** `CMakeLists.txt` declares the board (`pico2_w`), SDK version, and the two firmware targets (`spi_check` and `obd_sim`), each with USB stdio on and UART stdio off. `pico_sdk_import.cmake` is Raspberry Pi's standard file that finds the SDK.

---

## 5. The data packet sent to the dashboard

Every ~250 ms (plus the time for the 7 queries), `main()` sends one newline-terminated text line over UART:

```text
SPD:51,RPM:2075,COOL:77,BAT:14.1,LOAD:42,IAT:28,THR:35\n
```

* The ESP32's `parse_can_telemetry_line()` (in `04_CAN_Telemetry.ino`) reads this fed in format with `sscanf()`. **Altered keys must also be updated in the parser**
* Speed is **km/h** and temperatures are **°C** by default; the dashboard converts to mph / °F itself when Imperial is selected in the settings tab.
* An identical copy of each line is also printed to USB with the prefix `[CAN->DEC]` for debugging.

---

## 6. Two real examples

### Example 1: What happens when the Pico asks for engine RPM?
1. **`obd_sim.c`** `main()` calls `query(PID_ENGINE_RPM, &telem)`.
2. `query()` builds the request `02 01 0C 00 00 00 00 00` and calls `can_send()` with ID `0x7DF`.
3. The MCP2515 (in loopback mode) delivers it to its own receive buffer. `can_recv()` reads it, sees ID `0x7DF`, and passes it to `ecu_handle()`.
4. `ecu_handle()` calls `pid_data(0x0C)`. If the sine wave is at its midpoint (`s = 0.5`), RPM is `800 + 1250 = 2050`, encoded as `2050 × 4 = 8200 = 0x2008`. The ECU replies on `0x7E8` with `04 41 0C 20 08`.
5. The reply loops back. `can_recv()` reads it and `decode_obd2_frame()` computes `(256 × 0x20 + 0x08) / 4 = 2050`, storing it in `telem.rpm`.

### Example 2: What happens after all 7 queries finish?
1. **`obd_sim.c`** `main()` formats the `VehicleTelemetry` struct into the `SPD:…,RPM:…` line with `snprintf()`.
2. `printf()` sends a copy to the USB serial monitor.
3. `uart_puts()` sends the line out of `GP0` to the ESP32-S3 screen.
4. On the screen, **`06_UART.ino`** collects characters until `\n` and hands the line to **`04_CAN_Telemetry.ino`**, which updates the Telemetry page.
5. `sleep_ms(250)` and the whole cycle starts again.

---

## 7. Troubleshooting

* **`FAIL: loopback init failed (check SPI wiring)` / `FAIL: Could not enter Loopback Mode`**
  * Make sure the Pico-CAN-B HAT is fully seated on the Pico headers, then run `spi_check.uf2` first. The chip talks over `spi0` on `GP4`–`GP7`, so nothing else should use those pins.
* **`TX timeout` or `PID xx: no response` in the serial monitor**
  * `TX timeout` means the chip never finished transmitting. Check power and the 16 MHz oscillator on the CAN board. `no response` for a PID that isn't in `SUPPORTED[]` is normal (that's what `TEST_UNSUPPORTED_PID` demonstrates).
* **The serial monitor is blank**
  * Output is over **USB**, not the UART pins. The first prints appear only after the Pico boots, and the program waits 5 seconds before starting, so open the monitor right after plugging in.
* **Dashboard stays on `[WAITING FOR PICO UART...]`**
  * Check that the screen's DIP switch is on **`UART2`**, **Pico `GP0`** → **ESP32 `UART2 RXD`**, and **Pico `GND`** → **ESP32 `UART2 GND`**. Both sides must use **115200** baud.
* **Build error: cannot find `./lib/MCP2515/MCP2515.h` or `DEV_Config.h`**
  * Copy Waveshare's Pico-CAN-B `lib/` folder (with `MCP2515/`, `Config/`, and the files they depend on) next to `obd_sim.c`.
* **Linker errors like `undefined reference to MCP2515_Init` / `DEV_Module_Init`**
  * Waveshare's `lib/` `.c` files must be added to the `obd_sim` target in `CMakeLists.txt` (in `add_executable(obd_sim ...)`), and any extra include folders added in `target_include_directories`. As written, only `obd_sim.c` and `mcp2515.c` are compiled.
* **`SDK location was not specified`**
  * Open the project through the Raspberry Pi Pico VS Code extension, or set the `PICO_SDK_PATH` environment variable.
