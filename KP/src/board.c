#include "board.h"
#include <stdio.h>
#include <stdlib.h>

static bool clear_area(const Board *b, int pos) {
    for (int y=pos/10-1; y<=pos/10+1; y++)
        for (int x=pos%10-1; x<=pos%10+1; x++)
            if (x>=0 && x<10 && y>=0 && y<10 && b->cells[y*10+x])
                return false;
    return true;
}

void place(Board *b) {
    const int lengths[]={0,4,3,3,2,2,2,1,1,1,1};
    *b=(Board){.remaining=20};
    for (int id=1; id<=10; id++) {
        int len=lengths[id];
        for (;;) {
            int start=rand()%100, step=rand()%2 ? 1 : 10;
            if ((step==1 ? start%10 : start/10)+len>10) continue;
            bool ok=true;
            for (int i=0; i<len; i++)
                if (!clear_area(b,start+i*step)) ok=false;
            if (!ok) continue;
            for (int i=0; i<len; i++) b->cells[start+i*step]=id;
            b->health[id]=len;
            break;
        }
    }
}

// -1 — повтор, 0 — мимо, 1 — ранен, 2 — потоплен.
int fire(Board *b, int pos) {
    if (pos<0 || pos>=100 || b->shots[pos]) return -1;
    b->shots[pos]=true;
    int ship=b->cells[pos];
    if (!ship) return 0;
    b->remaining--;
    return --b->health[ship] ? 1 : 2;
}

static char symbol(const Board *b, int i, bool own) {
    if (b->shots[i]) return b->cells[i] ? 'X' : 'o';
    return own && b->cells[i] ? '#' : '.';
}

void fields(char out[1024], const Board *own, const Board *enemy) {
    char *p=out;
    p+=sprintf(p,"   Ваш флот                   Противник\n"
                 "   A B C D E F G H I J        A B C D E F G H I J\n");
    for (int y=0; y<10; y++) {
        p+=sprintf(p,"%2d ",y+1);
        for (int x=0; x<10; x++) p+=sprintf(p,"%c ",symbol(own,y*10+x,true));
        p+=sprintf(p,"    %2d ",y+1);
        for (int x=0; x<10; x++) p+=sprintf(p,"%c ",symbol(enemy,y*10+x,false));
        *p++='\n';
    }
    sprintf(p,"# корабль   X попадание   o мимо\n");
}
