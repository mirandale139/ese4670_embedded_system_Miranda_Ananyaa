// =========================================================================
// FILE: 06_UART.ino
// PURPOSE: Hardware UART driver for receiving live telemetry lines from
//          the Raspberry Pi Pico 2W over the Waveshare UART2 JST header.
// =========================================================================

// Initializes Serial1 at 115200 baud on GPIO 44 (RX) / GPIO 43 (TX)
void init_can_uart()
{
    Serial1.begin(115200, SERIAL_8N1, CAN_UART_RX_PIN, CAN_UART_TX_PIN);
}

// Reads available bytes without blocking LVGL; forwards full lines to 04_CAN_Telemetry.ino
void poll_can_uart()
{
    while (Serial1.available() > 0) {
        char c = (char)Serial1.read();
        Serial.write(c); // Mirror raw Pico UART bytes to USB Serial Monitor

        if (c == '\n') {
            can_rx_line.trim();
            parse_can_telemetry_line(can_rx_line);
            can_rx_line = "";
        } else if (c != '\r' && can_rx_line.length() < 120) {
            can_rx_line += c;
        }
    }
}