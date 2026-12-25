#include "network.h"
#include "board.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

enum { LIMIT=128, MAX_SCORES=4096 };
typedef struct { char name[33]; int wins, losses; } Score;
typedef struct { Address addr; Score *score; int room; } Player;
typedef struct { char name[33]; int ids[2], turn; Board boards[2]; } Game;
static Network net;
static Score scores[MAX_SCORES];
static int count;
static Player players[LIMIT];
static Game games[LIMIT];

static void save(void) {
    FILE *f=fopen("stats.tmp","w");
    if (!f) { perror("stats.tmp"); return; }
    for (int i=0; i<count; i++)
        fprintf(f,"%s %d %d\n",scores[i].name,scores[i].wins,scores[i].losses);
    int failed=ferror(f);
    if (fclose(f) || failed || rename("stats.tmp","stats.txt"))
        perror("stats.txt");
}

static void login_user(const Address *a, const char *name) {
    int slot=-1;
    for (int i=0; i<LIMIT; i++) {
        if (!players[i].score) slot=i;
        else if (!strcmp(players[i].score->name,name)) {
            transmit(&net,a,"Логин занят. Введите login ДругоеИмя");
            return;
        }
    }
    int j=0;
    while (j<count && strcmp(scores[j].name,name)) j++;
    if (slot<0 || j==MAX_SCORES) { transmit(&net,a,"Сервер заполнен"); return; }
    if (j==count) {
        snprintf(scores[j].name,sizeof scores[j].name,"%s",name);
        count++;
    }
    players[slot]=(Player){*a,&scores[j],-1};
    char msg[256];
    snprintf(msg,sizeof msg,"Привет, %s! create sea | join sea | stats | exit",name);
    transmit(&net,a,msg);
}

static void show(Game *g, const char *event) {
    for (int i=0; i<2; i++) {
        char grid[1024],msg[1600];
        fields(grid,&g->boards[i],&g->boards[1-i]);
        snprintf(msg,sizeof msg,"%s\n%s%s",event,grid,
                 !g->boards[0].remaining || !g->boards[1].remaining ? "Игра завершена" :
                 g->turn==i ? "Ваш ход (например B5)" : "Ход соперника");
        transmit(&net,&players[g->ids[i]].addr,msg);
    }
}

static void finish(Game *g, int winner) {
    Player *a=&players[g->ids[winner]], *b=&players[g->ids[1-winner]];
    a->score->wins++;
    b->score->losses++;
    save();
    transmit(&net,&a->addr,"Победа! Статистика — stats");
    transmit(&net,&b->addr,"Поражение. Статистика — stats");
    a->room=b->room=-1;
    g->name[0]=0;
}

static void enter(int id, const char *name, bool create) {
    Player *p=&players[id];
    int slot=-1, found=-1;
    for (int i=0; i<LIMIT; i++) {
        if (!games[i].name[0]) slot=i;
        else if (!strcmp(games[i].name,name)) found=i;
    }
    if (create) {
        if (slot<0 || found>=0) { transmit(&net,&p->addr,"Комната занята"); return; }
        Game *g=&games[slot];
        snprintf(g->name,sizeof g->name,"%s",name);
        g->ids[0]=id;
        g->ids[1]=-1;
        g->turn=0;
        p->room=slot;
        transmit(&net,&p->addr,"Игра создана. Ожидание соперника...");
    } else {
        if (found<0 || games[found].ids[1]>=0) {
            transmit(&net,&p->addr,"Игра не найдена или заполнена");
            return;
        }
        Game *g=&games[found];
        g->ids[1]=id;
        p->room=found;
        place(&g->boards[0]);
        place(&g->boards[1]);
        char msg[180];
        snprintf(msg,sizeof msg,"%s: %s против %s",name,players[g->ids[0]].score->name,p->score->name);
        show(g,msg);
    }
}

static int position(const char *s) {
    int col=toupper((unsigned char)s[0])-'A';
    if (col<0 || col>9) return -1;
    if (!strcmp(s+1,"10")) return 90+col;
    if (s[1]<'1' || s[1]>'9' || s[2]) return -1;
    return (s[1]-'1')*10+col;
}

static void handle(const Address *a, const char *text) {
    char cmd[64]={0},arg[64]={0},extra,msg[256];
    int n=sscanf(text,"%63s %63s %c",cmd,arg,&extra);
    if (n<1 || n>2 || strlen(arg)>32) {
        transmit(&net,a,"Проверьте команду. Имя до 32 байт");
        return;
    }
    int id=0;
    while (id<LIMIT && (players[id].addr.len!=a->len ||
           memcmp(players[id].addr.bytes,a->bytes,a->len))) id++;
    if (id==LIMIT) {
        if (!strcmp(cmd,"login") && n==2) login_user(a,arg);
        else transmit(&net,a,"Введите login Имя");
        return;
    }
    Player *p=&players[id];
    Game *g=p->room<0 ? NULL : &games[p->room];
    printf("%s: %s %s\n",p->score->name,cmd,arg);
    if (!strcmp(cmd,"stats")) {
        snprintf(msg,sizeof msg,"%s | Побед: %d | Поражений: %d",
                 p->score->name,p->score->wins,p->score->losses);
        transmit(&net,a,msg);
    } else if (!strcmp(cmd,"exit") || !strcmp(cmd,"leave")) {
        if (g && g->ids[1]>=0) finish(g,g->ids[0]==id ? 1 : 0);
        else if (g) { g->name[0]=0; p->room=-1; }
        if (!strcmp(cmd,"exit")) {
            *p=(Player){0};
            transmit(&net,a,"BYE");
        } else transmit(&net,a,"Вы в меню");
    } else if (!g) {
        if (n==2 && (!strcmp(cmd,"create") || !strcmp(cmd,"join")))
            enter(id,arg,!strcmp(cmd,"create"));
        else transmit(&net,a,"create Имя | join Имя | stats | exit");
    } else if (g->ids[1]<0) transmit(&net,a,"Ожидание соперника. Отмена: leave");
    else if (g->ids[g->turn]!=id) transmit(&net,a,"Сейчас ход соперника");
    else {
        const char *coord=!strcmp(cmd,"shoot") ? arg : cmd;
        int pos=position(coord);
        if (pos<0) { transmit(&net,a,"Введите A1–J10 латиницей"); return; }
        Board *target=&g->boards[1-g->turn];
        int result=fire(target,pos);
        if (result<0) { transmit(&net,a,"Уже стреляли"); return; }
        const char *labels[]={"Мимо","Попадание","Потоплен"};
        snprintf(msg,sizeof msg,"%s → %s: %s",p->score->name,coord,labels[result]);
        if (!result) g->turn=1-g->turn;
        show(g,msg);
        if (!target->remaining) finish(g,g->turn);
    }
}

static bool more(void) {
    int value=0;
    size_t size=sizeof value;
    return !zmq_getsockopt(net.socket,ZMQ_RCVMORE,&value,&size) && value;
}

int main(void) {
    srand((unsigned)time(NULL));
    if (!connect_net(&net,true)) { perror("ZeroMQ"); close_net(&net); return 1; }
    FILE *f=fopen("stats.txt","r");
    if (f) {
        while (count<MAX_SCORES && fscanf(f,"%32s %d %d",scores[count].name,
               &scores[count].wins,&scores[count].losses)==3) count++;
        fclose(f);
    }
    setbuf(stdout,NULL);
    puts("Сервер запущен");
    for (;;) {
        Address a={0};
        char text[256];
        a.len=zmq_recv(net.socket,a.bytes,sizeof a.bytes,0);
        if (a.len<0) break;
        if (!more()) continue;
        int len=zmq_recv(net.socket,text,sizeof text-1,0);
        if (len<0) break;
        if (more() || len>=(int)sizeof text || a.len>(int)sizeof a.bytes) {
            while (more()) if (zmq_recv(net.socket,text,sizeof text,0)<0) break;
            continue;
        }
        text[len]=0;
        handle(&a,text);
    }
    close_net(&net);
    return 0;
}
