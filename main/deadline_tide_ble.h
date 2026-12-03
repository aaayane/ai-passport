#pragma once

#include "deadline_tide_model.h"
#include "esp_err.h"
#include <stddef.h>

#define DEADLINE_TIDE_BLE_DEVICE_NAME "DeadlineTide"
#define DEADLINE_TIDE_BLE_SERVICE_UUID "7b440001-9d7a-4f7f-a972-2f464f4c4f54"
#define DEADLINE_TIDE_BLE_WRITE_UUID   "7b440002-9d7a-4f7f-a972-2f464f4c4f54"
#define DEADLINE_TIDE_BLE_STATUS_UUID  "7b440003-9d7a-4f7f-a972-2f464f4c4f54"

typedef esp_err_t (*deadline_tide_ble_tasks_cb_t)(const deadline_tide_task_t *tasks,
                                             size_t task_count,
                                             int32_t today_day,
                                             void *user);

/* Starts one connectable NimBLE peripheral for browser task synchronization. */
esp_err_t deadline_tide_ble_start(deadline_tide_ble_tasks_cb_t callback,
                                  void *user);

/* Opens or closes the physical-user-authorized synchronization window. */
esp_err_t deadline_tide_ble_set_enabled(bool enabled);

/* Called by the storage worker after the queued snapshot is durably committed. */
void deadline_tide_ble_report_save_result(esp_err_t result, size_t task_count);
