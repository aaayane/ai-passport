#include <assert.h>
#include <string.h>

#include "deadline_tide_protocol.h"

static void write_u32_le(uint8_t *dst, uint32_t value)
{
    dst[0] = value & 0xff;
    dst[1] = (value >> 8) & 0xff;
    dst[2] = (value >> 16) & 0xff;
    dst[3] = (value >> 24) & 0xff;
}

int main(void)
{
    assert(deadline_tide_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926U);

    uint8_t payload[DEADLINE_TIDE_WIRE_TASK_SIZE] = {0};
    write_u32_le(payload + 0, 42);
    write_u32_le(payload + 4, 20000);
    write_u32_le(payload + 8, 20003);
    write_u32_le(payload + 12, 1234);
    payload[16] = DEADLINE_TIDE_PRIVACY_CATEGORY;
    payload[17] = DEADLINE_TIDE_SOURCE_CALENDAR;
    memcpy(payload + 20, "SECRET", 6);
    memcpy(payload + 45, "PRODUCT", 7);

    deadline_tide_task_t tasks[DEADLINE_TIDE_MAX_TASKS];
    assert(deadline_tide_decode_tasks(payload, sizeof(payload), 1,
                                      tasks, DEADLINE_TIDE_MAX_TASKS) == 1);
    assert(tasks[0].id == 42);
    assert(tasks[0].deadline_day == 20003);
    assert(strcmp(tasks[0].title, "SECRET") == 0);
    assert(strcmp(deadline_tide_display_title(&tasks[0]), "PRODUCT") == 0);

    uint8_t encoded[DEADLINE_TIDE_WIRE_TASK_SIZE] = {0};
    assert(deadline_tide_encode_tasks(tasks, 1, encoded, sizeof(encoded)) ==
           DEADLINE_TIDE_WIRE_TASK_SIZE);
    assert(memcmp(encoded, payload, sizeof(payload)) == 0);

    payload[16] = 99;
    assert(deadline_tide_decode_tasks(payload, sizeof(payload), 1,
                                      tasks, DEADLINE_TIDE_MAX_TASKS) == -1);
    return 0;
}
