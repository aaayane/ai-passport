#include "deadline_tide_model.h"

#include <string.h>

/* 比较两个可见任务的默认优先级；负数表示 lhs 应排在 rhs 前。 */
static int compare_task(const deadline_tide_task_t *lhs,
                        const deadline_tide_task_t *rhs,
                        int32_t today_day)
{
    const bool lhs_overdue = lhs->deadline_day < today_day;
    const bool rhs_overdue = rhs->deadline_day < today_day;

    if (lhs_overdue != rhs_overdue) return lhs_overdue ? -1 : 1;
    if (lhs->deadline_day != rhs->deadline_day) {
        /* 逾期项选择最近刚逾期的；未来项选择最早到期的。 */
        if (lhs_overdue) return lhs->deadline_day > rhs->deadline_day ? -1 : 1;
        return lhs->deadline_day < rhs->deadline_day ? -1 : 1;
    }
    if (lhs->source != rhs->source) {
        return lhs->source == DEADLINE_TIDE_SOURCE_MANUAL ? -1 : 1;
    }
    if (lhs->updated_at != rhs->updated_at) {
        return lhs->updated_at > rhs->updated_at ? -1 : 1;
    }
    if (lhs->id == rhs->id) return 0;
    return lhs->id < rhs->id ? -1 : 1;
}

/* 隐藏或已完成任务不参与设备默认页和按键轮播。 */
static bool is_visible(const deadline_tide_task_t *task)
{
    return task && !task->completed && task->privacy != DEADLINE_TIDE_PRIVACY_HIDDEN;
}

deadline_tide_status_t deadline_tide_status(int32_t deadline_day,
                                             int32_t today_day,
                                             bool completed)
{
    const int32_t remaining = deadline_day - today_day;
    if (completed) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_COMPLETE,
            .level_percent = 20,
            .days_remaining = remaining,
        };
    }
    if (remaining < 0) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_OVERDUE,
            .level_percent = 100,
            .days_remaining = remaining,
        };
    }
    if (remaining == 0) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_TODAY,
            .level_percent = 91,
            .days_remaining = remaining,
        };
    }
    if (remaining == 1) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_TOMORROW,
            .level_percent = 76,
            .days_remaining = remaining,
        };
    }
    if (remaining <= 3) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_THREE_DAYS,
            .level_percent = 58,
            .days_remaining = remaining,
        };
    }
    if (remaining <= 7) {
        return (deadline_tide_status_t) {
            .stage = DEADLINE_TIDE_STAGE_WEEK,
            .level_percent = 36,
            .days_remaining = remaining,
        };
    }
    return (deadline_tide_status_t) {
        .stage = DEADLINE_TIDE_STAGE_DISTANT,
        .level_percent = 16,
        .days_remaining = remaining,
    };
}

int deadline_tide_nearest(const deadline_tide_task_t *tasks,
                          size_t count,
                          int32_t today_day)
{
    if (!tasks || count == 0) return -1;

    int best = -1;
    for (size_t i = 0; i < count; i++) {
        if (!is_visible(&tasks[i])) continue;
        if (best < 0 || compare_task(&tasks[i], &tasks[best], today_day) < 0) {
            best = (int)i;
        }
    }
    return best;
}

int deadline_tide_cycle(const deadline_tide_task_t *tasks,
                        size_t count,
                        int32_t today_day,
                        int current_index,
                        int direction)
{
    if (!tasks || count == 0 || direction == 0) return -1;

    int ordered[DEADLINE_TIDE_MAX_TASKS];
    size_t visible_count = 0;
    const size_t bounded_count = count > DEADLINE_TIDE_MAX_TASKS
                               ? DEADLINE_TIDE_MAX_TASKS : count;

    for (size_t i = 0; i < bounded_count; i++) {
        if (!is_visible(&tasks[i])) continue;
        size_t insert_at = visible_count;
        while (insert_at > 0 &&
               compare_task(&tasks[i], &tasks[ordered[insert_at - 1]], today_day) < 0) {
            ordered[insert_at] = ordered[insert_at - 1];
            insert_at--;
        }
        ordered[insert_at] = (int)i;
        visible_count++;
    }
    if (visible_count == 0) return -1;

    size_t position = 0;
    bool found = false;
    for (size_t i = 0; i < visible_count; i++) {
        if (ordered[i] == current_index) {
            position = i;
            found = true;
            break;
        }
    }
    if (!found) return ordered[0];

    if (direction < 0) {
        position = position == 0 ? visible_count - 1 : position - 1;
    } else {
        position = (position + 1) % visible_count;
    }
    return ordered[position];
}

const char *deadline_tide_display_title(const deadline_tide_task_t *task)
{
    if (!task || task->privacy == DEADLINE_TIDE_PRIVACY_HIDDEN) return "";
    if (task->privacy == DEADLINE_TIDE_PRIVACY_BUSY) return "BUSY";
    if (task->privacy == DEADLINE_TIDE_PRIVACY_CATEGORY) {
        return task->category[0] ? task->category : "CALENDAR";
    }
    return task->title;
}
