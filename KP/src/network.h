#pragma once
#include <zmq.h>
#include <stdbool.h>
typedef struct { void *ctx, *socket; } Network;
typedef struct { unsigned char bytes[255]; int len; } Address;
bool connect_net(Network *n, bool server);
void close_net(Network *n);
void transmit(Network *n, const Address *to, const char *text);
