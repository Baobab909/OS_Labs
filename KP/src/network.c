#include "network.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool connect_net(Network *n, bool server) {
    n->ctx=zmq_ctx_new();
    if (!n->ctx) return false;
    n->socket=zmq_socket(n->ctx,server ? ZMQ_ROUTER : ZMQ_DEALER);
    if (!n->socket) return false;
    int linger=500;
    zmq_setsockopt(n->socket,ZMQ_LINGER,&linger,sizeof linger);
    const char *port=getenv("KP_PORT");
    char url[64];
    snprintf(url,sizeof url,"tcp://127.0.0.1:%s",port ? port : "5555");
    return (server ? zmq_bind(n->socket,url) : zmq_connect(n->socket,url))==0;
}
void close_net(Network *n) {
    if (n->socket) zmq_close(n->socket);
    if (n->ctx) zmq_ctx_term(n->ctx);
}
void transmit(Network *n, const Address *to, const char *text) {
    if (to && zmq_send(n->socket,to->bytes,to->len,ZMQ_SNDMORE)<0) return;
    if (zmq_send(n->socket,text,strlen(text),0)<0) perror("send");
}
