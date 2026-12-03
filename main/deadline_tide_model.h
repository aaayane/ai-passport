#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DEADLINE_TIDE_MAX_TASKS 8
#define DEADLINE_TIDE_TITLE_MAX 24

typedef enum {
    DEADLINE_TIDE_PRIVACY_FULL = 0,
    DEADLINE_TIDE_PRIVACY_CATEGORY,
    DEADLINE_TIDE_PRIVACY_BUSY,
    DEADLINE_TIDE_PRIVACY_HIDDEN,
} deadline_tide_privacy_t;

typedef enum {
    DEADLINE_TIDE_SOURCE_MANUAL = 0,
    DEADLINE_TIDE_SOURCE_CALENDAR,
} deadline_tide_source_t;

typedef enum {
    DEADLINE_TIDE_STAGE_DISTANT = 0,
    DEADLINE_TIDE_STAGE_WEEK,
    DEADLINE_TIDE_STAGE_THREE_DAYS,
    DEADLINE_TIDE_STAGE_TOMORROW,
    DEADLINE_TIDE_STAGE_TODAY,
    DEADLINE_TIDE_STAGE_OVERDUE,
    DEADLINE_TIDE_STAGE_COMPLETE,
} deadline_tide_stage_t;

typedef struct {
    uint32_t id;
    char title[DEADLINE_TIDE_TITLE_MAX + 1];
    char category[DEADLINE_TIDE_TITLE_MAX + 1];
    int32_t start_day;
    int32_t deadline_day;
    uint32_t updated_at;
    deadline_tide_privacy_t privacy;
    deadline_tide_source_t source;
    bool completed;
} deadline_tide_task_t;

typedef struct {
    deadline_tide_stage_t stage;
    uint8_t level_percent;
    int32_t days_remaining;
} deadline_tide_status_t;

/*
 * 根据截止日计算潮位阶段。day 使用同一时区下的整数日序号；函数无副作用、
 * 不分配内存，可在 host tests 和设备任务中调用。
 */
deadline_tide_status_t deadline_tide_status(int32_t deadline_day,
                                             int32_t today_day,
                                             bool completed);

/*
 * 从未完成且允许展示的任务中选出默认任务。逾期任务优先；多个逾期任务中
 * 最近刚逾期的优先；未来任务按截止时间升序。返回任务下标，无候选时返回 -1。
 */
int deadline_tide_nearest(const deadline_tide_task_t *tasks,
                          size_t count,
                          int32_t today_day);

/*
 * 按与默认排序一致的顺序寻找相邻任务。direction < 0 表示上一项，> 0 表示
 * 下一项；首尾循环。current_index 不可见时从默认任务开始。无候选时返回 -1。
 */
int deadline_tide_cycle(const deadline_tide_task_t *tasks,
                        size_t count,
                        int32_t today_day,
                        int current_index,
                        int direction);

/* 返回设备允许显示的标题，不转移字符串所有权。 */
const char *deadline_tide_display_title(const deadline_tide_task_t *task);
