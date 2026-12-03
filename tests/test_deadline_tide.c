#include <assert.h>
#include <string.h>

#include "deadline_tide_model.h"

static deadline_tide_task_t task(uint32_t id, int32_t deadline,
                                 deadline_tide_privacy_t privacy, bool completed)
{
    deadline_tide_task_t value = {
        .id = id,
        .deadline_day = deadline,
        .privacy = privacy,
        .source = DEADLINE_TIDE_SOURCE_CALENDAR,
        .completed = completed,
    };
    strcpy(value.title, "SECRET REVIEW");
    strcpy(value.category, "PRODUCT");
    return value;
}

int main(void)
{
    deadline_tide_status_t status = deadline_tide_status(103, 100, false);
    assert(status.stage == DEADLINE_TIDE_STAGE_THREE_DAYS);
    assert(status.level_percent == 58);
    assert(status.days_remaining == 3);
    assert(deadline_tide_status(100, 100, false).stage == DEADLINE_TIDE_STAGE_TODAY);
    assert(deadline_tide_status(99, 100, false).stage == DEADLINE_TIDE_STAGE_OVERDUE);
    assert(deadline_tide_status(120, 100, true).stage == DEADLINE_TIDE_STAGE_COMPLETE);

    deadline_tide_task_t tasks[] = {
        task(1, 103, DEADLINE_TIDE_PRIVACY_FULL, false),
        task(2, 101, DEADLINE_TIDE_PRIVACY_CATEGORY, false),
        task(3, 99, DEADLINE_TIDE_PRIVACY_BUSY, false),
        task(4, 98, DEADLINE_TIDE_PRIVACY_FULL, false),
        task(5, 100, DEADLINE_TIDE_PRIVACY_HIDDEN, false),
        task(6, 100, DEADLINE_TIDE_PRIVACY_FULL, true),
    };

    /* 最近刚逾期的是 day 99；长期逾期 day 98 不应永久霸屏。 */
    assert(deadline_tide_nearest(tasks, 6, 100) == 2);
    assert(deadline_tide_cycle(tasks, 6, 100, 2, 1) == 3);
    assert(deadline_tide_cycle(tasks, 6, 100, 3, 1) == 1);
    assert(deadline_tide_cycle(tasks, 6, 100, 1, -1) == 3);

    assert(strcmp(deadline_tide_display_title(&tasks[0]), "SECRET REVIEW") == 0);
    assert(strcmp(deadline_tide_display_title(&tasks[1]), "PRODUCT") == 0);
    assert(strcmp(deadline_tide_display_title(&tasks[2]), "BUSY") == 0);
    assert(strcmp(deadline_tide_display_title(&tasks[4]), "") == 0);

    /* 同一天时手工任务优先，再按更新时间倒序。 */
    deadline_tide_task_t tied[] = {
        task(10, 105, DEADLINE_TIDE_PRIVACY_FULL, false),
        task(11, 105, DEADLINE_TIDE_PRIVACY_FULL, false),
        task(12, 105, DEADLINE_TIDE_PRIVACY_FULL, false),
    };
    tied[0].source = DEADLINE_TIDE_SOURCE_CALENDAR;
    tied[0].updated_at = 30;
    tied[1].source = DEADLINE_TIDE_SOURCE_MANUAL;
    tied[1].updated_at = 10;
    tied[2].source = DEADLINE_TIDE_SOURCE_MANUAL;
    tied[2].updated_at = 20;
    assert(deadline_tide_nearest(tied, 3, 100) == 2);

    for (size_t i = 0; i < 6; i++) tasks[i].completed = true;
    assert(deadline_tide_nearest(tasks, 6, 100) == -1);
    return 0;
}
