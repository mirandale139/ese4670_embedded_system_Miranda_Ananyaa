#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"

// Waveshare Pico-CAN-B SPI0 Pinout
#define SPI_PORT spi0
#define PIN_MISO 4
#define PIN_CS   5
#define PIN_SCK  6
#define PIN_MOSI 7

// MCP2515 SPI Instructions
#define MCP_RESET       0xC0
#define MCP_READ        0x03
#define MCP_WRITE       0x02
#define MCP_RTS_TX0     0x81
#define MCP_BITMOD      0x05

// MCP2515 Registers
#define REG_CANSTAT     0x0E
#define REG_CANCTRL     0x0F
#define REG_CNF3        0x28
#define REG_CNF2        0x29
#define REG_CNF1        0x2A
#define REG_CANINTF     0x2C
#define REG_TXB0CTRL    0x30
#define REG_TXB0SIDH    0x31
#define REG_TXB0SIDL    0x32
#define REG_TXB0DLC     0x35
#define REG_TXB0D0      0x36
#define REG_RXB0CTRL    0x60
#define REG_RXB0SIDH    0x61
#define REG_RXB0SIDL    0x62
#define REG_RXB0DLC     0x65
#define REG_RXB0D0      0x66

// Operating Modes (CANCTRL bits 7:5)
#define MODE_NORMAL     0x00
#define MODE_LOOPBACK   0x40
#define MODE_CONFIG     0x80

static inline void cs_select(void)   { gpio_put(PIN_CS, 0); }
static inline void cs_deselect(void) { gpio_put(PIN_CS, 1); }

void mcp2515_reset(void) {
    uint8_t cmd = MCP_RESET;
    cs_select();
    spi_write_blocking(SPI_PORT, &cmd, 1);
    cs_deselect();
    sleep_ms(10);
}

uint8_t mcp2515_read_reg(uint8_t reg) {
    uint8_t tx[3] = { MCP_READ, reg, 0x00 };
    uint8_t rx[3] = { 0 };
    cs_select();
    spi_write_read_blocking(SPI_PORT, tx, rx, 3);
    cs_deselect();
    return rx[2];
}

void mcp2515_write_reg(uint8_t reg, uint8_t val) {
    uint8_t tx[3] = { MCP_WRITE, reg, val };
    cs_select();
    spi_write_blocking(SPI_PORT, tx, 3);
    cs_deselect();
}

void mcp2515_bit_modify(uint8_t reg, uint8_t mask, uint8_t val) {
    uint8_t tx[4] = { MCP_BITMOD, reg, mask, val };
    cs_select();
    spi_write_blocking(SPI_PORT, tx, 4);
    cs_deselect();
}

bool mcp2515_init_loopback(void) {
    mcp2515_reset();

    // Verify Configuration Mode before setting bit timing
    if ((mcp2515_read_reg(REG_CANSTAT) & 0xE0) != MODE_CONFIG) {
        return false;
    }

    // 500 kbps @ 16 MHz oscillator
    mcp2515_write_reg(REG_CNF1, 0x00);
    mcp2515_write_reg(REG_CNF2, 0xD0);
    mcp2515_write_reg(REG_CNF3, 0x82);

    // Accept all messages in RXB0 (turn filters/masks off)
    mcp2515_write_reg(REG_RXB0CTRL, 0x60);

    // Clear all interrupt flags
    mcp2515_write_reg(REG_CANINTF, 0x00);

    // Switch to Loopback Mode
    mcp2515_bit_modify(REG_CANCTRL, 0xE0, MODE_LOOPBACK);
    sleep_ms(5);

    return ((mcp2515_read_reg(REG_CANSTAT) & 0xE0) == MODE_LOOPBACK);
}

void can_send_std(uint16_t id, const uint8_t *data, uint8_t len) {
    if (len > 8) len = 8;

    // Pack 11-bit Standard ID into SIDH (bits 10:3) and SIDL (bits 2:0 in [7:5])
    mcp2515_write_reg(REG_TXB0SIDH, (uint8_t)(id >> 3));
    mcp2515_write_reg(REG_TXB0SIDL, (uint8_t)((id & 0x07) << 5));
    mcp2515_write_reg(REG_TXB0DLC, len);

    for (uint8_t i = 0; i < len; i++) {
        mcp2515_write_reg(REG_TXB0D0 + i, data[i]);
    }

    // Request-to-Send for TXB0
    uint8_t rts = MCP_RTS_TX0;
    cs_select();
    spi_write_blocking(SPI_PORT, &rts, 1);
    cs_deselect();
}

bool can_receive_std(uint16_t *id_out, uint8_t *data_out, uint8_t *len_out) {
    uint8_t intf = mcp2515_read_reg(REG_CANINTF);
    if ((intf & 0x01) == 0) {
        return false; // RX0IF not set
    }

    uint8_t sidh = mcp2515_read_reg(REG_RXB0SIDH);
    uint8_t sidl = mcp2515_read_reg(REG_RXB0SIDL);
    *id_out = ((uint16_t)sidh << 3) | (sidl >> 5);

    uint8_t dlc = mcp2515_read_reg(REG_RXB0DLC) & 0x0F;
    if (dlc > 8) dlc = 8;
    *len_out = dlc;

    for (uint8_t i = 0; i < dlc; i++) {
        data_out[i] = mcp2515_read_reg(REG_RXB0D0 + i);
    }

    // Clear RX0IF flag so RXB0 can accept the next frame
    mcp2515_bit_modify(REG_CANINTF, 0x01, 0x00);
    return true;
}

int main(void) {
    stdio_init_all();
    sleep_ms(2000);

    spi_init(SPI_PORT, 1000 * 1000);
    gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SCK,  GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);

    gpio_init(PIN_CS);
    gpio_set_dir(PIN_CS, GPIO_OUT);
    cs_deselect();

    printf("\n--- Step 2: MCP2515 Loopback TX/RX Test ---\n");
    if (!mcp2515_init_loopback()) {
        printf("FAIL: Could not enter Loopback Mode (CANSTAT=0x%02X)\n",
               mcp2515_read_reg(REG_CANSTAT));
        while (true) sleep_ms(1000);
    }
    printf("Loopback Mode Active (CANSTAT=0x%02X)\n\n", mcp2515_read_reg(REG_CANSTAT));

    uint8_t counter = 0;
    while (true) {
        uint8_t tx_data[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, counter };
        can_send_std(0x123, tx_data, 8);

        sleep_ms(10); // Give internal loopback time to complete

        uint16_t rx_id = 0;
        uint8_t rx_data[8] = { 0 };
        uint8_t rx_len = 0;

        if (can_receive_std(&rx_id, rx_data, &rx_len)) {
            printf("RX ID: 0x%03X | DLC: %u | Data:", rx_id, rx_len);
            for (uint8_t i = 0; i < rx_len; i++) {
                printf(" %02X", rx_data[i]);
            }
            printf("  --> PASS\n");
        } else {
            printf("FAIL: No frame in RXB0 (CANINTF=0x%02X, EFLG=0x%02X)\n",
                   mcp2515_read_reg(REG_CANINTF), mcp2515_read_reg(0x2D));
        }

        counter++;
        sleep_ms(1000);
    }
}