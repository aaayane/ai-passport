#include "deadline_tide_ble.h"
#include "deadline_tide_protocol.h"
#include "demo_radio.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <string.h>

static const char *TAG = "tide_ble";

enum {
    CMD_BEGIN = 1,
    CMD_CHUNK = 2,
    CMD_COMMIT = 3,
    CMD_ABORT = 4,
};

enum {
    STATUS_READY = 0,
    STATUS_RECEIVING = 1,
    STATUS_OK = 2,
    STATUS_ERROR = 3,
    STATUS_SAVING = 4,
};

enum {
    ERROR_NONE = 0,
    ERROR_FRAME = 1,
    ERROR_RANGE = 2,
    ERROR_CRC = 3,
    ERROR_DECODE = 4,
};

static const ble_uuid128_t SERVICE_UUID = BLE_UUID128_INIT(
    0x54, 0x4f, 0x4c, 0x4f, 0x46, 0x2f, 0x72, 0xa9,
    0x7f, 0x4f, 0x7a, 0x9d, 0x01, 0x00, 0x44, 0x7b);
static const ble_uuid128_t WRITE_UUID = BLE_UUID128_INIT(
    0x54, 0x4f, 0x4c, 0x4f, 0x46, 0x2f, 0x72, 0xa9,
    0x7f, 0x4f, 0x7a, 0x9d, 0x02, 0x00, 0x44, 0x7b);
static const ble_uuid128_t STATUS_UUID = BLE_UUID128_INIT(
    0x54, 0x4f, 0x4c, 0x4f, 0x46, 0x2f, 0x72, 0xa9,
    0x7f, 0x4f, 0x7a, 0x9d, 0x03, 0x00, 0x44, 0x7b);

static uint8_t s_addr_type;
static volatile bool s_synced;
static volatile bool s_enabled;
static volatile uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_status_handle;
static deadline_tide_ble_tasks_cb_t s_callback;
static void *s_callback_user;
static uint8_t s_payload[DEADLINE_TIDE_MAX_PAYLOAD];
static uint16_t s_expected_length;
static uint16_t s_received_length;
static uint32_t s_expected_crc;
static uint8_t s_expected_count;
static int32_t s_today_day;
static uint8_t s_status[4] = {STATUS_READY, ERROR_NONE, 0, DEADLINE_TIDE_PROTOCOL_VERSION};

static uint16_t read_u16_le(const uint8_t *data)
{
    return (uint16_t)data[0] | ((uint16_t)data[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static void set_status(uint8_t state, uint8_t error, uint8_t count)
{
    s_status[0] = state;
    s_status[1] = error;
    s_status[2] = count;
    s_status[3] = DEADLINE_TIDE_PROTOCOL_VERSION;
}

static int handle_begin(const uint8_t *frame, uint16_t length)
{
    if (length != 14 || frame[1] != DEADLINE_TIDE_PROTOCOL_VERSION) return ERROR_FRAME;
    uint8_t count = frame[2];
    uint16_t payload_length = read_u16_le(frame + 4);
    if (count > DEADLINE_TIDE_MAX_TASKS ||
        payload_length != (uint16_t)(count * DEADLINE_TIDE_WIRE_TASK_SIZE) ||
        payload_length > sizeof(s_payload)) return ERROR_RANGE;

    s_expected_count = count;
    s_expected_length = payload_length;
    s_expected_crc = read_u32_le(frame + 6);
    s_today_day = (int32_t)read_u32_le(frame + 10);
    s_received_length = 0;
    memset(s_payload, 0, sizeof(s_payload));
    set_status(STATUS_RECEIVING, ERROR_NONE, count);
    return ERROR_NONE;
}

static int handle_chunk(const uint8_t *frame, uint16_t length)
{
    if (length < 4 || s_status[0] != STATUS_RECEIVING) return ERROR_FRAME;
    uint16_t offset = read_u16_le(frame + 1);
    uint16_t data_length = length - 3;
    if (offset != s_received_length ||
        offset + data_length > s_expected_length) return ERROR_RANGE;
    memcpy(s_payload + offset, frame + 3, data_length);
    s_received_length += data_length;
    return ERROR_NONE;
}

static int handle_commit(void)
{
    if (s_status[0] != STATUS_RECEIVING || s_received_length != s_expected_length) {
        return ERROR_RANGE;
    }
    if (deadline_tide_crc32(s_payload, s_expected_length) != s_expected_crc) {
        return ERROR_CRC;
    }
    deadline_tide_task_t tasks[DEADLINE_TIDE_MAX_TASKS];
    int decoded = deadline_tide_decode_tasks(s_payload, s_expected_length,
                                              s_expected_count, tasks,
                                              DEADLINE_TIDE_MAX_TASKS);
    if (decoded < 0) return ERROR_DECODE;
    set_status(STATUS_SAVING, ERROR_NONE, (uint8_t)decoded);
    if (!s_callback || s_callback(tasks, (size_t)decoded, s_today_day,
                                  s_callback_user) != ESP_OK) {
        return ERROR_DECODE;
    }
    return ERROR_NONE;
}

static int gatt_access(uint16_t conn_handle, uint16_t attr_handle,
                       struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn_handle;
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR && attr_handle == s_status_handle) {
        return os_mbuf_append(ctxt->om, s_status, sizeof(s_status)) == 0
             ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    if (!s_enabled) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;

    uint16_t length = OS_MBUF_PKTLEN(ctxt->om);
    uint8_t frame[244];
    if (length == 0 || length > sizeof(frame) ||
        os_mbuf_copydata(ctxt->om, 0, length, frame) != 0) {
        set_status(STATUS_ERROR, ERROR_FRAME, 0);
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }

    int error = ERROR_FRAME;
    if (frame[0] == CMD_BEGIN) error = handle_begin(frame, length);
    else if (frame[0] == CMD_CHUNK) error = handle_chunk(frame, length);
    else if (frame[0] == CMD_COMMIT && length == 1) error = handle_commit();
    else if (frame[0] == CMD_ABORT && length == 1) {
        set_status(STATUS_READY, ERROR_NONE, 0);
        return 0;
    }
    if (error != ERROR_NONE) {
        set_status(STATUS_ERROR, (uint8_t)error, 0);
        return BLE_ATT_ERR_UNLIKELY;
    }
    return 0;
}

static const struct ble_gatt_svc_def SERVICES[] = {{
    .type = BLE_GATT_SVC_TYPE_PRIMARY,
    .uuid = &SERVICE_UUID.u,
    .characteristics = (struct ble_gatt_chr_def[]) {{
        .uuid = &WRITE_UUID.u,
        .access_cb = gatt_access,
        .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
    }, {
        .uuid = &STATUS_UUID.u,
        .access_cb = gatt_access,
        .val_handle = &s_status_handle,
        .flags = BLE_GATT_CHR_F_READ,
    }, {0}},
}, {0}};

static int gap_event(struct ble_gap_event *event, void *arg);

static int advertise(void)
{
    if (!s_enabled || !s_synced || s_conn_handle != BLE_HS_CONN_HANDLE_NONE) return 0;
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = (ble_uuid128_t *)&SERVICE_UUID;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) return rc;

    struct ble_hs_adv_fields response = {0};
    response.name = (const uint8_t *)DEADLINE_TIDE_BLE_DEVICE_NAME;
    response.name_len = strlen(DEADLINE_TIDE_BLE_DEVICE_NAME);
    response.name_is_complete = 1;
    rc = ble_gap_adv_rsp_set_fields(&response);
    if (rc != 0) return rc;

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    return ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params,
                             gap_event, NULL);
}

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) s_conn_handle = event->connect.conn_handle;
        else advertise();
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        advertise();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        return 0;
    default:
        return 0;
    }
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "NimBLE reset: %d", reason);
}

static void on_sync(void)
{
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &s_addr_type);
    if (rc == 0) s_synced = true;
    if (rc == 0) rc = advertise();
    if (rc != 0) ESP_LOGE(TAG, "BLE advertise failed: %d", rc);
}

static void host_task(void *arg)
{
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t deadline_tide_ble_start(deadline_tide_ble_tasks_cb_t callback,
                                  void *user)
{
    s_callback = callback;
    s_callback_user = user;
    esp_err_t err = demo_radio_nvs_prepare();
    if (err != ESP_OK) return err;
    err = nimble_port_init();
    if (err != ESP_OK) return err;

    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc = ble_svc_gap_device_name_set(DEADLINE_TIDE_BLE_DEVICE_NAME);
    if (rc == 0) rc = ble_gatts_count_cfg(SERVICES);
    if (rc == 0) rc = ble_gatts_add_svcs(SERVICES);
    if (rc != 0) {
        nimble_port_deinit();
        return ESP_FAIL;
    }
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    nimble_port_freertos_init(host_task);
    ESP_LOGI(TAG, "Connectable GATT sync ready as %s", DEADLINE_TIDE_BLE_DEVICE_NAME);
    return ESP_OK;
}


esp_err_t deadline_tide_ble_set_enabled(bool enabled)
{
    s_enabled = enabled;
    if (!s_synced) return ESP_OK;
    if (!enabled) {
        ble_gap_adv_stop();
        if (s_conn_handle != BLE_HS_CONN_HANDLE_NONE) {
            ble_gap_terminate(s_conn_handle, BLE_ERR_REM_USER_CONN_TERM);
        }
        set_status(STATUS_READY, ERROR_NONE, 0);
        return ESP_OK;
    }
    return advertise() == 0 ? ESP_OK : ESP_FAIL;
}


void deadline_tide_ble_report_save_result(esp_err_t result, size_t task_count)
{
    set_status(result == ESP_OK ? STATUS_OK : STATUS_ERROR,
               result == ESP_OK ? ERROR_NONE : ERROR_DECODE,
               result == ESP_OK ? (uint8_t)task_count : 0);
}
