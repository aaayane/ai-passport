#include "deadline_tide_storage.h"
#include "deadline_tide_protocol.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stdbool.h>

static const char *TAG = "tide_store";
static const char *NAMESPACE = "deadline_tide";
static const char *KEY_SCHEMA = "schema";
static const char *KEY_COUNT = "task_count";
static const char *KEY_CRC = "task_crc";
static const char *KEY_TASKS = "tasks";
static const char *KEY_TODAY = "today_day";
static const uint8_t SCHEMA_VERSION = 2;

static nvs_handle_t s_handle;
static bool s_ready;

esp_err_t deadline_tide_storage_init(void)
{
    if (s_ready) return ESP_OK;
    esp_err_t err = nvs_flash_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s; data was not erased", esp_err_to_name(err));
        return err;
    }
    err = nvs_open(NAMESPACE, NVS_READWRITE, &s_handle);
    if (err != ESP_OK) return err;

    uint8_t schema = 0;
    err = nvs_get_u8(s_handle, KEY_SCHEMA, &schema);
    if (err == ESP_ERR_NVS_NOT_FOUND || (err == ESP_OK && schema != SCHEMA_VERSION)) {
        /* Only erase this application's namespace when its schema is incompatible. */
        err = nvs_erase_all(s_handle);
        if (err == ESP_OK) err = nvs_set_u8(s_handle, KEY_SCHEMA, SCHEMA_VERSION);
        if (err == ESP_OK) err = nvs_commit(s_handle);
    }
    if (err == ESP_OK) s_ready = true;
    return err;
}

esp_err_t deadline_tide_storage_load(deadline_tide_task_t *tasks,
                                     size_t capacity,
                                     size_t *task_count,
                                     int32_t *today_day)
{
    if (!s_ready || !tasks || !task_count || !today_day) return ESP_ERR_INVALID_STATE;
    uint8_t count = 0;
    uint32_t expected_crc = 0;
    esp_err_t err = nvs_get_u8(s_handle, KEY_COUNT, &count);
    if (err != ESP_OK) return err;
    if (count > capacity || count > DEADLINE_TIDE_MAX_TASKS) return ESP_ERR_INVALID_SIZE;
    err = nvs_get_u32(s_handle, KEY_CRC, &expected_crc);
    if (err != ESP_OK) return err;
    err = nvs_get_i32(s_handle, KEY_TODAY, today_day);
    if (err != ESP_OK) return err;

    if (count == 0) {
        *task_count = 0;
        return expected_crc == deadline_tide_crc32(NULL, 0)
             ? ESP_OK : ESP_ERR_INVALID_CRC;
    }
    uint8_t payload[DEADLINE_TIDE_MAX_PAYLOAD];
    size_t length = sizeof(payload);
    err = nvs_get_blob(s_handle, KEY_TASKS, payload, &length);
    if (err != ESP_OK) return err;
    if (deadline_tide_crc32(payload, length) != expected_crc) return ESP_ERR_INVALID_CRC;
    int decoded = deadline_tide_decode_tasks(payload, length, count, tasks, capacity);
    if (decoded < 0) return ESP_ERR_INVALID_RESPONSE;
    *task_count = (size_t)decoded;
    return ESP_OK;
}

esp_err_t deadline_tide_storage_save(const deadline_tide_task_t *tasks,
                                     size_t task_count,
                                     int32_t today_day)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    uint8_t payload[DEADLINE_TIDE_MAX_PAYLOAD];
    int length = deadline_tide_encode_tasks(tasks, task_count, payload, sizeof(payload));
    if (length < 0) return ESP_ERR_INVALID_ARG;
    uint32_t crc = deadline_tide_crc32(payload, (size_t)length);

    esp_err_t err = task_count == 0 ? nvs_erase_key(s_handle, KEY_TASKS)
                                    : nvs_set_blob(s_handle, KEY_TASKS, payload, (size_t)length);
    if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    if (err == ESP_OK) err = nvs_set_u8(s_handle, KEY_COUNT, (uint8_t)task_count);
    if (err == ESP_OK) err = nvs_set_u32(s_handle, KEY_CRC, crc);
    if (err == ESP_OK) err = nvs_set_i32(s_handle, KEY_TODAY, today_day);
    if (err == ESP_OK) err = nvs_commit(s_handle);
    if (err != ESP_OK) ESP_LOGE(TAG, "Save task snapshot failed: %s", esp_err_to_name(err));
    return err;
}
