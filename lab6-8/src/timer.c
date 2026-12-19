#include "timer.h"
#include <stdio.h>

static int64_t difference_ms(struct timespec start,
                             struct timespec end) {
    return (end.tv_sec - start.tv_sec) * 1000LL
         + (end.tv_nsec - start.tv_nsec) / 1000000LL;
}

void timer_init(Timer *timer) {
    timer->running = 0;
    timer->elapsed = 0;
    timer->started.tv_sec = 0;
    timer->started.tv_nsec = 0;
}

int timer_start(Timer *timer) {
    if (timer->running) {
        return 0;
    }

    if (clock_gettime(CLOCK_MONOTONIC, &timer->started) == -1) {
        perror("clock_gettime");
        return -1;
    }

    timer->running = 1;

    return 0;
}

int timer_stop(Timer *timer) {
    if (!timer->running) {
        return 0;
    }

    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("clock_gettime");
        return -1;
    }

    timer->elapsed += difference_ms(timer->started, now);
    timer->running = 0;

    return 0;
}

int timer_time(Timer *timer, int64_t *result) {
    *result = timer->elapsed;

    if (timer->running) {
        struct timespec now;

        if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
            perror("clock_gettime");
            return -1;
        }

        *result += difference_ms(timer->started, now);
    }

    return 0;
}