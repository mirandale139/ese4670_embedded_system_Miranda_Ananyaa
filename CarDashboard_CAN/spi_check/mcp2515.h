#ifndef MCP2515_H
#define MCP2515_H

#include <stdint.h>
#include <stdbool.h>

bool mcp2515_init_loopback(void);
void can_send_std(uint16_t id, const uint8_t *data, uint8_t len);
bool can_receive_std(uint16_t *id_out, uint8_t *data_out, uint8_t *len_out);

#endif