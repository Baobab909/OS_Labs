#ifndef TIMER_H
#define TIMER_H

#include <stdint.h>
#include <time.h>

typedef struct {
    int running;
    int64_t elapsed;
    struct timespec started;
} Timer;

void timer_init(Timer *timer);
int timer_start(Timer *timer);
int timer_stop(Timer *timer);
int timer_time(Timer *timer, int64_t *result);

#endif