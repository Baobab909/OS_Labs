#include "network.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    Network net={0};
    if (!connect_net(&net,false)) {
        perror("ZeroMQ");
        close_net(&net);
        return 1;
    }
    setbuf(stdout,NULL);
    setbuf(stdin,NULL);
    char line[256]="login ", msg[2048];
    printf("МОРСКОЙ БОЙ\nЛогин: ");
    if (fgets(line+6,sizeof line-6,stdin)) {
        transmit(&net,NULL,line);
        puts("Ход: A1–J10 | leave — сдаться | exit — выйти");
        zmq_pollitem_t items[]={{net.socket,0,ZMQ_POLLIN,0},{NULL,0,ZMQ_POLLIN,0}};
        bool waiting=true;
        for (;;) {
            int rc=zmq_poll(items,2,waiting ? 4000 : -1);
            if (rc<=0) { puts("Нет ответа сервера"); break; }
            if (items[0].revents & ZMQ_POLLIN) {
                int len=zmq_recv(net.socket,msg,sizeof msg-1,0);
                if (len<0 || len>=(int)sizeof msg) break;
                msg[len]=0;
                if (!strcmp(msg,"BYE")) break;
                waiting=false;
                printf("\n%s\n> ",msg);
            }
            if (items[1].revents & ZMQ_POLLIN) {
                if (!fgets(line,sizeof line,stdin)) { transmit(&net,NULL,"exit"); break; }
                line[strcspn(line,"\r\n")]=0;
                if (*line) transmit(&net,NULL,line);
                if (!strcmp(line,"exit")) waiting=true;
            }
        }
    }
    close_net(&net);
    return 0;
}
