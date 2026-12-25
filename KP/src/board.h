#pragma once
#include <stdbool.h>
typedef struct {
    int cells[100], health[11], remaining;
    bool shots[100];
} Board;
void place(Board *b);
int fire(Board *b, int pos);
void fields(char out[1024], const Board *own, const Board *enemy);
