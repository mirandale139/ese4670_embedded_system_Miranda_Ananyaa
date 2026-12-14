#include "./lib/MCP2515/MCP2515.h"
#include "./lib/Config/DEV_Config.h"
#include <math.h>
#include "./lib/Config/Debug.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"

// defining the UART communication between pi and esp32
#define DASH_UART    uart0
#define DASH_BAUD    115200 // establish baud rate
#define DASH_TX_PIN  0 // pico is TX
#define DASH_RX_PIN  1 // ESP32 is RX (does not go both ways)

#define OBD_REQUEST_ID    0x7DF // functional request id (all ecus listen)
#define OBD_ECU_REPLY_ID  0x7E8 // first ecu reply id
#define OBD_MODE_01       0x01  // mode 1 is for only show current data
#define OBD_MODE_01_RESP  0x41  // mode + 0x40 is the positive response
#define PID_ENGINE_LOAD   0x04
#define PID_COOLANT_TEMP  0x05
#define PID_ENGINE_RPM    0x0C
#define PID_VEHICLE_SPEED 0x0D
#define PID_INTAKE_TEMP   0x0F
#define PID_THROTTLE      0x11
#define PID_MODULE_VOLT   0x42  // control module voltage (battery)

// set to 1 to also query a fake unsupported pid each cycle (should print "no response")
#define TEST_UNSUPPORTED_PID 0

// holds the latest decoded values that get sent to the dashboard
typedef struct {
    int   speed_kmh;
    int   rpm;
    int   coolant_c;
    float battery_v;
    float load_pct;      // engine load %
    int   intake_c;      // intake air temp
    float throttle_pct;  // throttle position %
} VehicleTelemetry;

// MCP2515 registers
#define R_CANSTAT  0x0E // status or current mode
#define R_CANCTRL  0x0F // control bits to request mode
#define R_CANINTF  0x2C // interrupt flags
#define R_TXB0CTRL 0x30 // transmit control
#define R_TXB0SIDH 0x31 // transmit id high 8 bits
#define R_TXB0SIDL 0x32 // transmit id low 3 bits
#define R_TXB0DLC  0x35 // data length code
#define R_TXB0D0   0x36 // data byte
#define R_RXB0CTRL 0x60 // receive buffer control
#define R_RXB0SIDH 0x61 // received frames
#define R_RXB0SIDL 0x62 // received frames
#define R_RXB0DLC  0x65 // received frames
#define R_RXB0D0   0x66 // received frames

// write method that undergoes the write into register process
static void wr(uint8_t reg, uint8_t val)
{
    DEV_Digital_Write(MCP2515_CS_PIN, 0);
    DEV_SPI_WriteByte(CAN_WRITE);
    DEV_SPI_WriteByte(reg);
    DEV_SPI_WriteByte(val);
    DEV_Digital_Write(MCP2515_CS_PIN, 1);
}

// read method to simplify reading bytes
static uint8_t rd(uint8_t reg)
{
    DEV_Digital_Write(MCP2515_CS_PIN, 0);
    DEV_SPI_WriteByte(CAN_READ);
    DEV_SPI_WriteByte(reg);
    uint8_t v = DEV_SPI_ReadByte();
    DEV_Digital_Write(MCP2515_CS_PIN, 1);
    return v;
}

// returns true if the chip really entered loopback mode
static bool enter_loopback(void)
{
    wr(R_CANCTRL, 0x80);              // configuration mode first, write to register
    sleep_ms(5); // wait for mode to change
    wr(R_RXB0CTRL, 0x60);             // turns off filters to accept every frame
    wr(R_CANCTRL, 0x40);              // loopback mode - send the transmitted frames right back to CAN receiver
    sleep_ms(5);
    wr(R_CANINTF, 0x00);              // clear any stale interrupt flags
    uint8_t mode = rd(R_CANSTAT) >> 5; //read the CANSTAT status and shift to isolate the mode bits
    // modes: 000 for normal, 001 for sleep, 010 for loopback, 011 for listen only
    printf("CAN mode = %u (2 = loopback)\r\n", mode); // print out mode
    return mode == 2;
}

static int can_send(uint16_t id, const uint8_t *d, uint8_t dlc)
{
    wr(R_TXB0SIDH, id >> 3); // write the bits of the id
    wr(R_TXB0SIDL, (id & 7) << 5); // write other bits of id (lower)
    wr(R_TXB0DLC, dlc); // set the data length for transfer

    for (uint8_t i = 0; i < dlc; i++) {
        wr(R_TXB0D0 + i, d[i]); // use loop to copy data into each reg
    }

    wr(R_TXB0CTRL, 0x08); // set TXREQ = start transmit

    for (int t = 0; t < 100; t++) {   // polling: wait until the TXREQ has cleared to know that the frame was sent
        if (!(rd(R_TXB0CTRL) & 0x08)) return 0;
        sleep_ms(1); // otherwise wait and try again
    }
    return -1; // timeout code if not connected and transmitted
}

static int can_recv(uint16_t *id, uint8_t *d)   // returns dlc, or -1 if nothing waiting
{
    uint8_t flags = rd(R_CANINTF); // read all the interrupt flags
    if (!(flags & 0x01)) return -1; // if bit 0 isn't set, there is no frame, return -1
    *id = (rd(R_RXB0SIDH) << 3) | (rd(R_RXB0SIDL) >> 5); // build 11 bit id with upper and lower bits
    uint8_t dlc = rd(R_RXB0DLC) & 0x0F; // read in the data length and overwrite bottom 4 with 0s

    for (uint8_t i = 0; i < dlc && i < 8; i++) { // copy the data bytes over until 8th byte
        d[i] = rd(R_RXB0D0 + i);
    }

    wr(R_CANINTF, flags & ~0x01); // write back any flags and clear bit 0 to indicate frame is free for next
    return dlc;
}

// simulate the ecu
// the parameter ids the ecu supports. 0x20 and 0x40 are the "next range" ids that tell
// a scan tool to also ask about 0x21-0x40 and 0x41-0x60 (0x42 battery lives in the last one)
static const uint8_t SUPPORTED[] = {
    PID_ENGINE_LOAD, PID_COOLANT_TEMP, PID_ENGINE_RPM, PID_VEHICLE_SPEED,
    PID_INTAKE_TEMP, PID_THROTTLE, 0x20, 0x40, PID_MODULE_VOLT
};

static uint32_t support_mask(uint8_t base) // bit mask for the 32 pids after base
{
    uint32_t m = 0; // bit mask
    for (unsigned i = 0; i < sizeof SUPPORTED; i++) { // for each support id, set the bit 32 - (pid - base)
        uint8_t p = SUPPORTED[i];
        if (p > base && p <= base + 32) m |= 1u << (32 - (p - base));
    }
    return m;
}

static void put_mask(uint32_t m, uint8_t *out)
{
    out[0] = m >> 24; out[1] = m >> 16; out[2] = m >> 8; out[3] = m; // split m into 4 bytes
}

static int pid_data(uint8_t pid, uint8_t *out) // returns byte count, 0 = unsupported
{
    float t = to_ms_since_boot(get_absolute_time()) / 1000.0f; // time since the boot occurred in seconds
    float s = 0.5f + 0.5f * sinf(t / 3.0f); // smooth value that oscillates (this is used to simulate RPM and speed sweep)

    switch (pid) { // go through the parameter ids
        case 0x00: put_mask(support_mask(0x00), out); return 4; // supported pids 01-20
        case 0x20: put_mask(support_mask(0x20), out); return 4; // supported pids 21-40
        case 0x40: put_mask(support_mask(0x40), out); return 4; // supported pids 41-60

        case PID_VEHICLE_SPEED: out[0] = (uint8_t)(105 * s); return 1; // speed km/h, sweeps 0-105
        case PID_ENGINE_RPM: { uint16_t raw = (uint16_t)((800 + 2500 * s) * 4); // RPM is determined from raw_rpm / 4
                    out[0] = raw >> 8; out[1] = raw & 0xFF; return 2; } // split it into high and low bytes
        case PID_COOLANT_TEMP: out[0] = (uint8_t)(65 + 25 * s + 40); return 1; // coolant 65-90 C (raw = C + 40)
        case PID_MODULE_VOLT: { uint16_t mv = (uint16_t)(13800 + 500 * s); // battery 13.8-14.3 V in millivolts
                    out[0] = mv >> 8; out[1] = mv & 0xFF; return 2; }
        case PID_ENGINE_LOAD: out[0] = (uint8_t)((20 + 50 * s) * 255 / 100); return 1; // load 20-70% (raw = % * 255 / 100)
        case PID_INTAKE_TEMP: out[0] = 25 + 40; return 1; // intake 25 C (raw = C + 40)
        case PID_THROTTLE:    out[0] = (uint8_t)((10 + 40 * s) * 255 / 100); return 1; // throttle 10-50%
    }
    return 0; // return for any unknown ids
}

static void ecu_handle(const uint8_t *req) // takes the frame of request and starts up ecu
{
    if (req[1] != OBD_MODE_01) return; // mode 1 is for only show current data
    uint8_t pid = req[2], payload[4], resp[8] = {0}; // get id, declare buffer, and 8 byte response variable
    int n = pid_data(pid, payload); // look up the data with the prev func
    if (!n) return; // if the pid is not supported, don't send over anything
    resp[0] = 2 + n; resp[1] = OBD_MODE_01_RESP; resp[2] = pid; // length in 0, mode 1, and then pid
    memcpy(&resp[3], payload, n); // copy the data in after the pid
    can_send(OBD_ECU_REPLY_ID, resp, 8); // send all the 8 bytes on the id
}

// this tests the values
// basically reverse the formulas to ensure alignment, and store the results for the dashboard
static void decode_obd2_frame(uint16_t id, const uint8_t *d, uint8_t len, VehicleTelemetry *t)
{
    if (id != OBD_ECU_REPLY_ID || len < 4 || d[1] != OBD_MODE_01_RESP) return; // only decode ecu replies

    uint8_t pid = d[2];
    uint8_t A   = d[3];
    uint8_t B   = (len >= 5) ? d[4] : 0; // second data byte, only used by 2 byte pids

    switch (pid) {
        case PID_VEHICLE_SPEED: t->speed_kmh = A; break;
        case PID_ENGINE_RPM:    t->rpm = ((256 * (int)A) + (int)B) / 4; break;
        case PID_COOLANT_TEMP:  t->coolant_c = (int)A - 40; break;
        case PID_MODULE_VOLT:   t->battery_v = ((256.0f * A) + B) / 1000.0f; break;
        case PID_ENGINE_LOAD:   t->load_pct = A * 100.0f / 255.0f; break;
        case PID_INTAKE_TEMP:   t->intake_c = (int)A - 40; break;
        case PID_THROTTLE:      t->throttle_pct = A * 100.0f / 255.0f; break;
        default: break;
    }
}

static bool query(uint8_t pid, VehicleTelemetry *t) // returns true if the ecu answered
{
    uint8_t req[8] = {0x02, OBD_MODE_01, pid, 0, 0, 0, 0, 0}; // build a request of length 2, mode 1, and pid, and padding
    uint8_t buf[8]; // init buffers for received data
    uint16_t id; // buffer for id

    if (can_send(OBD_REQUEST_ID, req, 8) < 0) { // if there is a timeout when the all ecus id is sent, error
        printf("TX timeout\r\n");
        return false;
    }

    // loop back delivers request to RXB0 and it is read, if it is 0x7DF, give it to ecu_handle for reply
    if (can_recv(&id, buf) > 0 && id == OBD_REQUEST_ID) ecu_handle(buf);

    // reply loops back, read and decode it if it is from 0x7E8
    int len = can_recv(&id, buf);
    if (len > 0 && id == OBD_ECU_REPLY_ID && buf[1] == OBD_MODE_01_RESP) {
        decode_obd2_frame(id, buf, len, t); // data starts at buf[3]
        return true;
    }
    printf("PID %02X: no response\r\n", pid); // otherwise no response
    return false;
}

int main(void)
{
    stdio_init_all(); // start uart serial output

    uart_init(DASH_UART, DASH_BAUD); // hardware uart to the esp32 dashboard
    gpio_set_function(DASH_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(DASH_RX_PIN, GPIO_FUNC_UART);

    for (int i = 0; i < 5; i++) {
        printf("boot %d\r\n", i); sleep_ms(1000); // buffer to allow for terminal to be opened
    }
    printf("\r\n OBD-II CAN Simulator + UART Bridge \r\n");

    DEV_Module_Init(); // set up spi and gpio
    MCP2515_Init(); // init the can module
    if (!enter_loopback()) { // switch can to loopback mode, stop if it didn't take
        printf("FAIL: loopback init failed (check SPI wiring)\r\n");
        while (true) sleep_ms(1000);
    }

    VehicleTelemetry telem = {0, 800, 65, 14.0f, 0.0f, 25, 0.0f}; // starting values until the first replies arrive

    while (true) { // loop forever
        query(PID_VEHICLE_SPEED, &telem); // run query on each pid the dashboard shows
        query(PID_ENGINE_RPM,    &telem);
        query(PID_COOLANT_TEMP,  &telem);
        query(PID_MODULE_VOLT,   &telem);
        query(PID_ENGINE_LOAD,   &telem); // extra values, appended to the end of the packet
        query(PID_INTAKE_TEMP,   &telem);
        query(PID_THROTTLE,      &telem);

        #if TEST_UNSUPPORTED_PID
                query(0x99, &telem); // the extra fake
        #endif

        char packet[96]; // build the line the esp32 dashboard parses (first 4 keys unchanged, new ones at the end)
        snprintf(packet, sizeof packet, "SPD:%d,RPM:%d,COOL:%d,BAT:%.1f,LOAD:%.0f,IAT:%d,THR:%.0f\n",
                 telem.speed_kmh, telem.rpm, telem.coolant_c, telem.battery_v,
                 telem.load_pct, telem.intake_c, telem.throttle_pct);

        printf("[CAN->DEC] %s", packet); // usb debug copy
        uart_puts(DASH_UART, packet);    // send to the dashboard

        sleep_ms(250);
    }
}
