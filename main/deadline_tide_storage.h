#pragma once

#include "deadline_tide_model.h"
#include "esp_err.h"
#include <stddef.h>

/* Initialize the isolated NVS namespace. Never erases the whole NVS partition. */
esp_err_t deadline_tide_storage_init(void);

/* Load a complete task snapshot. Returns ESP_ERR_NVS_NOT_FOUND when absent. */
esp_err_t deadline_tide_storage_load(deadline_tide_task_t *tasks,
                                     size_t capacity,
                                     size_t *task_count,
                                     int32_t *today_day);

/* Atomically commit one complete task snapshot after encoding and CRC. */
esp_err_t deadline_tide_storage_save(const deadline_tide_task_t *tasks,
                                     size_t task_count,
                                     int32_t today_day);
