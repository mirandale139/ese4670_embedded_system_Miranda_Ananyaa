#include <stdio.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "mcp2515.h"

#define DASH_UART    uart0
#define DASH_BAUD    115200
#define DASH_TX_PIN  0
#define DASH_RX_PIN  1

#define OBD_ECU_REPLY_ID  0x7E8
#define OBD_MODE_01_RESP  0x41
#define PID_COOLANT_TEMP  0x05
#define PID_ENGINE_RPM    0x0C
#define PID_VEHICLE_SPEED 0x0D
#define PID_MODULE_VOLT   0x42

typedef struct {
    int   speed_kmh;
    int   rpm;
    int   coolant_c;
    float battery_v;
} VehicleTelemetry;

static void decode_obd2_frame(uint16_t id, const uint8_t *d, uint8_t len, VehicleTelemetry *t) {
    if (id != OBD_ECU_REPLY_ID || len < 4 || d[1] != OBD_MODE_01_RESP) return;

    uint8_t pid = d[2];
    uint8_t A   = d[3];
    uint8_t B   = (len >= 5) ? d[4] : 0;

    switch (pid) {
        case PID_VEHICLE_SPEED: t->speed_kmh = A; break;
        case PID_ENGINE_RPM:    t->rpm = ((256 * (int)A) + (int)B) / 4; break;
        case PID_COOLANT_TEMP:  t->coolant_c = (int)A - 40; break;
        case PID_MODULE_VOLT:   t->battery_v = ((256.0f * A) + B) / 1000.0f; break;
        default: break;
    }
}

static void simulate_and_receive_pid(uint8_t pid, uint8_t A, uint8_t B, uint8_t payload_bytes, VehicleTelemetry *t) {
    uint8_t frame[8] = { payload_bytes, OBD_MODE_01_RESP, pid, A, B, 0x00, 0x00, 0x00 };
    can_send_std(OBD_ECU_REPLY_ID, frame, 8);
    sleep_ms(2);

    uint16_t rx_id = 0;
    uint8_t rx_data[8] = { 0 };
    uint8_t rx_len = 0;
    if (can_receive_std(&rx_id, rx_data, &rx_len)) {
        decode_obd2_frame(rx_id, rx_data, rx_len, t);
    }
}

int main(void) {
    stdio_init_all();

    uart_init(DASH_UART, DASH_BAUD);
    gpio_set_function(DASH_TX_PIN, GPIO_FUNC_UART);
    gpio_set_function(DASH_RX_PIN, GPIO_FUNC_UART);

    sleep_ms(2000);
    printf("\n--- OBD-II CAN Simulator + UART Bridge ---\n");

    if (!mcp2515_init_loopback()) {
        printf("FAIL: Loopback init failed\n");
        while (true) sleep_ms(1000);
    }

    VehicleTelemetry telem = { 0, 800, 65, 14.1f };
    int sim_speed = 0;
    int dir = 3;

    while (true) {
        sim_speed += dir;
        if (sim_speed >= 105) { sim_speed = 105; dir = -3; }
        if (sim_speed <= 0)   { sim_speed = 0;   dir =  3; }

        int sim_rpm     = 800 + (sim_speed * 25);
        int sim_coolant = 65 + (sim_speed / 4);
        int sim_mv      = 13800 + ((sim_speed % 6) * 100);
        uint16_t rpm_raw = (uint16_t)(sim_rpm * 4);

        simulate_and_receive_pid(PID_VEHICLE_SPEED, (uint8_t)sim_speed, 0, 3, &telem);
        simulate_and_receive_pid(PID_ENGINE_RPM,    (uint8_t)(rpm_raw >> 8), (uint8_t)(rpm_raw & 0xFF), 4, &telem);
        simulate_and_receive_pid(PID_COOLANT_TEMP,  (uint8_t)(sim_coolant + 40), 0, 3, &telem);
        simulate_and_receive_pid(PID_MODULE_VOLT,   (uint8_t)(sim_mv >> 8), (uint8_t)(sim_mv & 0xFF), 4, &telem);

        char packet[64];
        snprintf(packet, sizeof(packet), "SPD:%d,RPM:%d,COOL:%d,BAT:%.1f\n",
                 telem.speed_kmh, telem.rpm, telem.coolant_c, telem.battery_v);

        printf("[CAN->DEC] %s", packet);
        uart_puts(DASH_UART, packet);

        sleep_ms(250);
    }
}