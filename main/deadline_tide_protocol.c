#include "deadline_tide_protocol.h"

#include <string.h>

static void write_u32_le(uint8_t *data, uint32_t value)
{
    data[0] = value & 0xff;
    data[1] = (value >> 8) & 0xff;
    data[2] = (value >> 16) & 0xff;
    data[3] = (value >> 24) & 0xff;
}

static uint32_t read_u32_le(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

uint32_t deadline_tide_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xffffffffU;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ (0xedb88320U & (uint32_t)-(int32_t)(crc & 1U));
        }
    }
    return crc ^ 0xffffffffU;
}


int deadline_tide_encode_tasks(const deadline_tide_task_t *tasks,
                               size_t task_count,
                               uint8_t *payload,
                               size_t capacity)
{
    const size_t required = task_count * DEADLINE_TIDE_WIRE_TASK_SIZE;
    if (!tasks || !payload || task_count > DEADLINE_TIDE_MAX_TASKS ||
        required > capacity) return -1;

    memset(payload, 0, required);
    for (size_t i = 0; i < task_count; i++) {
        const deadline_tide_task_t *task = &tasks[i];
        if (task->privacy > DEADLINE_TIDE_PRIVACY_HIDDEN ||
            task->source > DEADLINE_TIDE_SOURCE_CALENDAR ||
            task->deadline_day < task->start_day) return -1;
        uint8_t *record = payload + i * DEADLINE_TIDE_WIRE_TASK_SIZE;
        write_u32_le(record + 0, task->id);
        write_u32_le(record + 4, (uint32_t)task->start_day);
        write_u32_le(record + 8, (uint32_t)task->deadline_day);
        write_u32_le(record + 12, task->updated_at);
        record[16] = task->privacy;
        record[17] = task->source;
        record[18] = task->completed ? 1 : 0;
        memcpy(record + 20, task->title, strnlen(task->title, DEADLINE_TIDE_TITLE_MAX));
        memcpy(record + 45, task->category, strnlen(task->category, DEADLINE_TIDE_TITLE_MAX));
    }
    return (int)required;
}

int deadline_tide_decode_tasks(const uint8_t *payload,
                               size_t payload_length,
                               uint8_t task_count,
                               deadline_tide_task_t *tasks,
                               size_t capacity)
{
    if (!payload || !tasks || task_count > capacity ||
        task_count > DEADLINE_TIDE_MAX_TASKS ||
        payload_length != (size_t)task_count * DEADLINE_TIDE_WIRE_TASK_SIZE) {
        return -1;
    }

    memset(tasks, 0, capacity * sizeof(*tasks));
    for (size_t i = 0; i < task_count; i++) {
        const uint8_t *record = payload + i * DEADLINE_TIDE_WIRE_TASK_SIZE;
        deadline_tide_task_t *task = &tasks[i];
        task->id = read_u32_le(record + 0);
        task->start_day = (int32_t)read_u32_le(record + 4);
        task->deadline_day = (int32_t)read_u32_le(record + 8);
        task->updated_at = read_u32_le(record + 12);
        task->privacy = (deadline_tide_privacy_t)record[16];
        task->source = (deadline_tide_source_t)record[17];
        task->completed = record[18] != 0;
        memcpy(task->title, record + 20, DEADLINE_TIDE_TITLE_MAX + 1);
        memcpy(task->category, record + 45, DEADLINE_TIDE_TITLE_MAX + 1);
        task->title[DEADLINE_TIDE_TITLE_MAX] = '\0';
        task->category[DEADLINE_TIDE_TITLE_MAX] = '\0';

        if (task->privacy > DEADLINE_TIDE_PRIVACY_HIDDEN ||
            task->source > DEADLINE_TIDE_SOURCE_CALENDAR ||
            task->deadline_day < task->start_day) {
            return -1;
        }
    }
    return task_count;
}
