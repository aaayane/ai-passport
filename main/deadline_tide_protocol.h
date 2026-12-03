#pragma once

#include "deadline_tide_model.h"
#include <stddef.h>
#include <stdint.h>

#define DEADLINE_TIDE_PROTOCOL_VERSION 1
#define DEADLINE_TIDE_WIRE_TASK_SIZE 70
#define DEADLINE_TIDE_MAX_PAYLOAD (DEADLINE_TIDE_MAX_TASKS * DEADLINE_TIDE_WIRE_TASK_SIZE)

/* Standard reflected IEEE CRC-32, initial/final XOR both 0xffffffff. */
uint32_t deadline_tide_crc32(const uint8_t *data, size_t length);

/* Encode tasks into the stable wire format. Returns byte length or -1. */
int deadline_tide_encode_tasks(const deadline_tide_task_t *tasks,
                               size_t task_count,
                               uint8_t *payload,
                               size_t capacity);

/* Decode a complete, CRC-verified task payload. Returns decoded task count or -1. */
int deadline_tide_decode_tasks(const uint8_t *payload,
                               size_t payload_length,
                               uint8_t task_count,
                               deadline_tide_task_t *tasks,
                               size_t capacity);
