#include "demo.h"
#include "deadline_tide_model.h"
#include "deadline_tide_storage.h"
#include "deadline_tide_ble.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "ui_pixel.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "deadline_tide";

#define TIDE_SAMPLE_TASK_COUNT 5
#define BROWSE_TIMEOUT_MS 8000
#define STORAGE_QUEUE_LEN 1
#define SYNC_WINDOW_MS 60000

/*
 * 第一阶段使用内置英文任务，避免当前 Montserrat 字体缺少 CJK glyph。
 * day 0 是演示用“今天”；第二阶段同步协议接入后替换为桥接端下发的日序号。
 */
static deadline_tide_task_t s_tasks[DEADLINE_TIDE_MAX_TASKS] = {
    { 1, "RELEASE",       "PRODUCT",  -3,  3, 50, DEADLINE_TIDE_PRIVACY_FULL,     DEADLINE_TIDE_SOURCE_MANUAL,   false },
    { 2, "DESIGN REVIEW", "DESIGN",   -1,  7, 40, DEADLINE_TIDE_PRIVACY_CATEGORY, DEADLINE_TIDE_SOURCE_CALENDAR, false },
    { 3, "API INTEGRATE", "ENGINEER",  2, 11, 30, DEADLINE_TIDE_PRIVACY_FULL,     DEADLINE_TIDE_SOURCE_CALENDAR, false },
    { 4, "PRIVATE EVENT", "PERSONAL",   1,  5, 20, DEADLINE_TIDE_PRIVACY_BUSY,     DEADLINE_TIDE_SOURCE_CALENDAR, false },
    { 5, "HIDDEN EVENT",  "PERSONAL",   0,  1, 10, DEADLINE_TIDE_PRIVACY_HIDDEN,   DEADLINE_TIDE_SOURCE_CALENDAR, false },
};

/* 页面状态只在持有 LVGL lock 的按键回调或 LVGL timer 中修改。 */
static lv_obj_t *s_scr;
static lv_obj_t *s_mode;
static lv_obj_t *s_position;
static lv_obj_t *s_title;
static lv_obj_t *s_remaining;
static lv_obj_t *s_status;
static lv_obj_t *s_battery;
static lv_obj_t *s_water;
static lv_obj_t *s_wave;
static lv_obj_t *s_dots[DEADLINE_TIDE_MAX_TASKS];
static lv_timer_t *s_browse_timer;
static lv_timer_t *s_battery_timer;
static lv_timer_t *s_sync_timer;
static QueueHandle_t s_storage_queue;
static TaskHandle_t s_storage_task;
static int s_selected = -1;
static int32_t s_today_day;
typedef enum {
    TIDE_PAGE_MAIN = 0,
    TIDE_PAGE_DETAIL,
    TIDE_PAGE_CONFIRM,
} tide_page_t;

static bool s_browsing;
static bool s_ready;
static bool s_storage_ready;
static size_t s_task_count = TIDE_SAMPLE_TASK_COUNT;
static tide_page_t s_page;
static bool s_sync_enabled;

typedef struct {
    size_t task_count;
    int32_t today_day;
    bool apply_ui;
    deadline_tide_task_t tasks[DEADLINE_TIDE_MAX_TASKS];
} tide_snapshot_t;

static void refresh(void);

/* NVS 写入在独立任务执行，避免阻塞 button 组件任务。 */
static void storage_task(void *arg)
{
    (void)arg;
    tide_snapshot_t snapshot;
    for (;;) {
        if (xQueueReceive(s_storage_queue, &snapshot, portMAX_DELAY) != pdTRUE) continue;
        esp_err_t save_err = deadline_tide_storage_save(snapshot.tasks,
            snapshot.task_count, snapshot.today_day);
        if (snapshot.apply_ui) {
            deadline_tide_ble_report_save_result(save_err, snapshot.task_count);
        }
        if (save_err != ESP_OK || !snapshot.apply_ui || !bsp_lvgl_lock(500)) continue;
        memcpy(s_tasks, snapshot.tasks, sizeof(s_tasks));
        s_task_count = snapshot.task_count;
        s_today_day = snapshot.today_day;
        s_browsing = false;
        s_page = TIDE_PAGE_MAIN;
        s_selected = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
        /* 保持同步窗口至超时，让网页读取持久化后的 STATUS_OK。 */
        refresh();
        bsp_lvgl_unlock();
    }
}

static bool has_unfinished_task(void)
{
    for (size_t i = 0; i < s_task_count; i++) {
        if (!s_tasks[i].completed) return true;
    }
    return false;
}

static void request_save(void)
{
    if (!s_storage_ready || !s_storage_queue) return;
    tide_snapshot_t snapshot = {
        .task_count = s_task_count,
        .today_day = s_today_day,
        .apply_ui = false,
    };
    memcpy(snapshot.tasks, s_tasks, sizeof(s_tasks));
    xQueueOverwrite(s_storage_queue, &snapshot);
}

/* NimBLE callback: copy the validated snapshot into the worker queue only. */
static esp_err_t on_ble_tasks(const deadline_tide_task_t *tasks, size_t task_count,
                              int32_t today_day, void *user)
{
    (void)user;
    if (!tasks || task_count > DEADLINE_TIDE_MAX_TASKS || !s_storage_queue) {
        return ESP_ERR_INVALID_STATE;
    }
    tide_snapshot_t snapshot = {
        .task_count = task_count,
        .today_day = today_day,
        .apply_ui = true,
    };
    memcpy(snapshot.tasks, tasks, task_count * sizeof(*tasks));
    return xQueueOverwrite(s_storage_queue, &snapshot) == pdTRUE
         ? ESP_OK : ESP_ERR_TIMEOUT;
}

/* 返回可见任务中的排序位置和总数，用于主屏 1/4 指示。 */
static void visible_position(int selected, int *position, int *count)
{
    int cursor = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
    *position = 0;
    *count = 0;
    if (cursor < 0) return;

    int first = cursor;
    do {
        if (cursor == selected) *position = *count;
        (*count)++;
        cursor = deadline_tide_cycle(s_tasks, s_task_count, s_today_day,
                                     cursor, 1);
    } while (cursor >= 0 && cursor != first && *count < (int)s_task_count);
}

static const char *stage_text(deadline_tide_stage_t stage)
{
    switch (stage) {
    case DEADLINE_TIDE_STAGE_WEEK:       return "NOTICE THE TIDE";
    case DEADLINE_TIDE_STAGE_THREE_DAYS: return "TIDE IS CLOSER";
    case DEADLINE_TIDE_STAGE_TOMORROW:   return "ARRIVES TOMORROW";
    case DEADLINE_TIDE_STAGE_TODAY:      return "ONE STEP TODAY";
    case DEADLINE_TIDE_STAGE_OVERDUE:    return "RESCHEDULE IT";
    case DEADLINE_TIDE_STAGE_COMPLETE:   return "TIDE RECEDED";
    default:                             return "WATER IS CALM";
    }
}

static void remaining_text(char *out, size_t size, deadline_tide_status_t status)
{
    if (status.stage == DEADLINE_TIDE_STAGE_COMPLETE) {
        snprintf(out, size, "COMPLETE");
    } else if (status.days_remaining < 0) {
        snprintf(out, size, "%ld DAYS LATE", (long)-status.days_remaining);
    } else if (status.days_remaining == 0) {
        snprintf(out, size, "TODAY");
    } else if (status.days_remaining == 1) {
        snprintf(out, size, "1 DAY LEFT");
    } else if (status.days_remaining > 30) {
        snprintf(out, size, "%ld WEEKS LEFT",
                 (long)((status.days_remaining + 6) / 7));
    } else {
        snprintf(out, size, "%ld DAYS LEFT", (long)status.days_remaining);
    }
}

static void battery_refresh(lv_timer_t *timer)
{
    (void)timer;
    if (!s_battery) return;
    int soc = bsp_battery_soc();
    if (soc < 0) lv_obj_add_flag(s_battery, LV_OBJ_FLAG_HIDDEN);
    else {
        lv_obj_remove_flag(s_battery, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(s_battery, "%d%%", soc);
    }
}

/* 完成当前任务并异步请求持久化；调用者已持有 LVGL lock。 */
static void complete_selected(void)
{
    if (s_selected < 0) return;
    s_tasks[s_selected].completed = true;
    s_browsing = false;
    s_page = TIDE_PAGE_MAIN;
    s_selected = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
    request_save();
}

/* 刷新仅修改已有 LVGL 对象，不分配大图片或帧缓冲。 */
static void refresh(void)
{
    if (!s_scr) return;
    const int nearest = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
    if (s_selected < 0 || s_tasks[s_selected].completed ||
        s_tasks[s_selected].privacy == DEADLINE_TIDE_PRIVACY_HIDDEN) {
        s_selected = nearest;
    }

    if (s_selected < 0) {
        lv_label_set_text(s_mode, s_sync_enabled ? "SYNC READY" : "PRIVATE BY DEFAULT");
        lv_label_set_text(s_position, "0 / 0");
        lv_label_set_text(s_title, has_unfinished_task() ? "NO PUBLIC TASK" : "ALL TASKS DONE");
        lv_label_set_text(s_remaining, "CALM WATER");
        lv_label_set_text(s_status, has_unfinished_task()
                                    ? "PRIVATE ITEMS STAY OFF DEVICE"
                                    : "ALL TIDES HAVE RECEDED");
        lv_obj_set_y(s_water, 201);
        lv_obj_set_y(s_wave, 197);
        return;
    }

    const deadline_tide_task_t *task = &s_tasks[s_selected];
    const deadline_tide_status_t status = deadline_tide_status(
        task->deadline_day, s_today_day, task->completed);
    char remaining[24];
    char position[16];
    int visible_index = 0;
    int visible_count = 0;
    visible_position(s_selected, &visible_index, &visible_count);
    remaining_text(remaining, sizeof(remaining), status);
    snprintf(position, sizeof(position), "%u / %u",
             (unsigned)(visible_index + 1), (unsigned)visible_count);

    lv_label_set_text(s_position, position);
    lv_label_set_text(s_title, deadline_tide_display_title(task));

    if (s_page == TIDE_PAGE_DETAIL) {
        lv_label_set_text(s_mode, "TASK DETAIL");
        snprintf(remaining, sizeof(remaining), "DAY %ld TO %ld",
                 (long)task->start_day, (long)task->deadline_day);
        lv_label_set_text(s_remaining, remaining);
        lv_label_set_text(s_status, task->privacy == DEADLINE_TIDE_PRIVACY_FULL
                                    ? (task->source == DEADLINE_TIDE_SOURCE_MANUAL
                                       ? "SOURCE: MANUAL  OK: COMPLETE"
                                       : "SOURCE: CALENDAR  OK: COMPLETE")
                                    : "PRIVATE FIELDS HIDDEN  OK: COMPLETE");
    } else if (s_page == TIDE_PAGE_CONFIRM) {
        lv_label_set_text(s_mode, "CONFIRM");
        lv_label_set_text(s_remaining, "MARK COMPLETE?");
        lv_label_set_text(s_status, "UP/DOWN: CANCEL  OK: YES");
    } else {
        lv_label_set_text(s_mode, s_sync_enabled ? "SYNC READY"
                              : s_browsing ? "BROWSING" : "NEXT DEADLINE");
        lv_label_set_text(s_remaining, remaining);
        lv_label_set_text(s_status, task->privacy == DEADLINE_TIDE_PRIVACY_BUSY
                                    ? "DETAILS HIDDEN"
                                    : task->privacy == DEADLINE_TIDE_PRIVACY_CATEGORY
                                      ? "TITLE HIDDEN" : stage_text(status.stage));
    }

    const int panel_top = 58;
    const int panel_height = 174;
    const int shown_level = s_page == TIDE_PAGE_CONFIRM ? 50 : status.level_percent;
    const int water_height = (panel_height * shown_level) / 100;
    const int water_y = panel_top + panel_height - water_height;
    lv_obj_set_y(s_water, water_y);
    lv_obj_set_height(s_water, water_height);
    lv_obj_set_y(s_wave, water_y - 4);

    for (int i = 0; i < DEADLINE_TIDE_MAX_TASKS; i++) {
        if (!s_dots[i]) continue;
        lv_obj_add_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN);
    }
    int cursor = nearest;
    int dot = 0;
    if (cursor >= 0) {
        const int first = cursor;
        do {
            lv_obj_remove_flag(s_dots[dot], LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_bg_color(s_dots[dot],
                lv_color_hex(cursor == s_selected ? UI_PAPER : 0x5799A6), 0);
            dot++;
            cursor = deadline_tide_cycle(s_tasks, s_task_count,
                                         s_today_day, cursor, 1);
        } while (cursor >= 0 && cursor != first && dot < (int)s_task_count);
    }
}

static void sync_timeout(lv_timer_t *timer)
{
    (void)timer;
    s_sync_timer = NULL;
    s_sync_enabled = false;
    deadline_tide_ble_set_enabled(false);
    refresh();
}

static void open_sync_window(void)
{
    s_sync_enabled = true;
    deadline_tide_ble_set_enabled(true);
    if (s_sync_timer) lv_timer_delete(s_sync_timer);
    s_sync_timer = lv_timer_create(sync_timeout, SYNC_WINDOW_MS, NULL);
    lv_timer_set_repeat_count(s_sync_timer, 1);
    refresh();
}

static void browse_timeout(lv_timer_t *timer)
{
    (void)timer;
    s_browsing = false;
    s_selected = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
    /* repeat_count=1 会在回调返回后由 LVGL 删除 timer。 */
    s_browse_timer = NULL;
    refresh();
}

static void restart_browse_timer(void)
{
    if (s_browse_timer) lv_timer_delete(s_browse_timer);
    s_browse_timer = lv_timer_create(browse_timeout, BROWSE_TIMEOUT_MS, NULL);
    lv_timer_set_repeat_count(s_browse_timer, 1);
}

static void build_main_screen(void)
{
    s_scr = ui_pixel_screen_create("TIDE");
    ui_pixel_panel_create(s_scr, 14, 54, 212, 184, UI_INK);

    s_water = lv_obj_create(s_scr);
    lv_obj_remove_flag(s_water, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_water, 18, 132);
    lv_obj_set_size(s_water, 204, 100);
    lv_obj_set_style_radius(s_water, 0, 0);
    lv_obj_set_style_border_width(s_water, 0, 0);
    lv_obj_set_style_bg_color(s_water, lv_color_hex(0x087E98), 0);
    lv_obj_set_style_pad_all(s_water, 0, 0);

    s_wave = lv_obj_create(s_scr);
    lv_obj_remove_flag(s_wave, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_wave, 18, 128);
    lv_obj_set_size(s_wave, 204, 8);
    lv_obj_set_style_radius(s_wave, 0, 0);
    lv_obj_set_style_border_width(s_wave, 0, 0);
    lv_obj_set_style_bg_color(s_wave, lv_color_hex(0x68C0C9), 0);
    lv_obj_set_style_pad_all(s_wave, 0, 0);

    /* 文本在潮面之后创建，确保高水位不会遮住标题和状态。 */
    s_mode = ui_pixel_label(s_scr, "NEXT DEADLINE", &lv_font_montserrat_14,
                            0x79C7D0);
    lv_obj_set_pos(s_mode, 25, 65);

    s_position = ui_pixel_label(s_scr, "1 / 4", &lv_font_montserrat_14,
                                0x79C7D0);
    lv_obj_set_pos(s_position, 177, 65);

    s_title = ui_pixel_label(s_scr, "RELEASE", &lv_font_montserrat_20,
                             UI_PAPER);
    lv_obj_set_width(s_title, 184);
    lv_label_set_long_mode(s_title, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_title, 25, 92);

    s_remaining = ui_pixel_label(s_scr, "3 DAYS LEFT", &lv_font_montserrat_20,
                                 UI_PAPER);
    lv_obj_set_width(s_remaining, 190);
    lv_label_set_long_mode(s_remaining, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_remaining, 25, 187);
    s_status = ui_pixel_label(s_scr, "TIDE IS CLOSER", &lv_font_montserrat_14,
                              0xC6E3DF);
    lv_obj_set_width(s_status, 190);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_status, 25, 216);

    for (int i = 0; i < DEADLINE_TIDE_MAX_TASKS; i++) {
        s_dots[i] = lv_obj_create(s_scr);
        lv_obj_remove_flag(s_dots[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(s_dots[i], 25 + i * 14, 247);
        lv_obj_set_size(s_dots[i], 7, 7);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(s_dots[i], 0, 0);
        lv_obj_set_style_pad_all(s_dots[i], 0, 0);
    }

    s_battery = ui_pixel_label(s_scr, "--%", &lv_font_montserrat_14, UI_INK);
    lv_obj_set_pos(s_battery, 174, 31);
    ui_pixel_mascot_create(s_scr, 101, 242);
    battery_refresh(NULL);
    s_battery_timer = lv_timer_create(battery_refresh, 30000, NULL);
    refresh();
    lv_screen_load(s_scr);
}

/*
 * 在 app_main 上下文初始化 NVS 与保存 worker。页面可在存储失败时降级运行，
 * 因此返回值表示 demo 可进入；持久化失败只通过日志报告。
 */
bool demo_deadline_tide_prepare(void)
{
    esp_err_t err = deadline_tide_storage_init();
    s_storage_ready = err == ESP_OK;
    if (s_storage_ready) {
        size_t stored_count = 0;
        int32_t stored_today = 0;
        esp_err_t load_err = deadline_tide_storage_load(s_tasks,
            DEADLINE_TIDE_MAX_TASKS, &stored_count, &stored_today);
        if (load_err == ESP_OK) {
            s_task_count = stored_count;
            s_today_day = stored_today;
        }
        else if (load_err != ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGW(TAG, "Stored tasks unavailable: %s", esp_err_to_name(load_err));
        }
    } else {
        ESP_LOGW(TAG, "Storage unavailable: %s", esp_err_to_name(err));
    }

    if (s_storage_ready && !s_storage_queue) {
        s_storage_queue = xQueueCreate(STORAGE_QUEUE_LEN, sizeof(tide_snapshot_t));
    }
    if (s_storage_queue && !s_storage_task) {
        if (xTaskCreate(storage_task, "tide_store", 2560, NULL, 3,
                        &s_storage_task) != pdPASS) {
            s_storage_task = NULL;
            s_storage_ready = false;
            ESP_LOGW(TAG, "Storage worker unavailable; completion is session-only");
        }
    }
    esp_err_t ble_err = deadline_tide_ble_start(on_ble_tasks, NULL);
    if (ble_err != ESP_OK) ESP_LOGW(TAG, "BLE sync unavailable: %s", esp_err_to_name(ble_err));
    s_ready = true;
    /* 页面本身不依赖 NVS/BLE；外设失败时仍允许进入 demo。 */
    return true;
}

void demo_deadline_tide_enter(void)
{
    if (!s_ready) demo_deadline_tide_prepare();
    s_browsing = false;
    s_page = TIDE_PAGE_MAIN;
    s_selected = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
    build_main_screen();
}

void demo_deadline_tide_exit(void)
{
    if (s_browse_timer) { lv_timer_delete(s_browse_timer); s_browse_timer = NULL; }
    if (s_sync_timer) { lv_timer_delete(s_sync_timer); s_sync_timer = NULL; }
    s_sync_enabled = false;
    deadline_tide_ble_set_enabled(false);
    if (s_battery_timer) { lv_timer_delete(s_battery_timer); s_battery_timer = NULL; }
    if (s_scr) { lv_obj_delete(s_scr); s_scr = NULL; }
    s_mode = s_position = s_title = s_remaining = NULL;
    s_status = s_battery = s_water = s_wave = NULL;
    memset(s_dots, 0, sizeof(s_dots));
}

void demo_deadline_tide_key(bsp_btn_t btn, bsp_btn_ev_t ev)
{
    if (ev == BSP_BTN_LONG && btn == BSP_BTN_UP && s_page == TIDE_PAGE_MAIN) {
        open_sync_window();
        return;
    }
    if (ev == BSP_BTN_DOUBLE && btn == BSP_BTN_OK && s_page == TIDE_PAGE_MAIN) {
        if (s_selected >= 0) {
            if (s_browse_timer) { lv_timer_delete(s_browse_timer); s_browse_timer = NULL; }
            s_browsing = false;
            s_page = TIDE_PAGE_DETAIL;
            refresh();
        }
        return;
    }
    if (ev != BSP_BTN_CLICK) return;

    if (s_page == TIDE_PAGE_CONFIRM) {
        if (btn == BSP_BTN_OK) complete_selected();
        else s_page = TIDE_PAGE_DETAIL;
        refresh();
        return;
    }

    if (s_page == TIDE_PAGE_DETAIL) {
        if (btn == BSP_BTN_OK) s_page = TIDE_PAGE_CONFIRM;
        else s_page = TIDE_PAGE_MAIN;
        refresh();
        return;
    }

    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        int next = deadline_tide_cycle(s_tasks, s_task_count, s_today_day,
                                      s_selected,
                                      btn == BSP_BTN_UP ? -1 : 1);
        if (next >= 0) {
            s_selected = next;
            s_browsing = true;
            restart_browse_timer();
            refresh();
        }
    } else if (btn == BSP_BTN_OK) {
        if (s_browse_timer) { lv_timer_delete(s_browse_timer); s_browse_timer = NULL; }
        s_browsing = false;
        s_selected = deadline_tide_nearest(s_tasks, s_task_count, s_today_day);
        refresh();
    }
}
