#ifndef MESSAGES_H
#define MESSAGES_H

#include <stdint.h>
#include <zmq.h>
#include <stddef.h>

typedef enum {
    MSG_CREATE,
    MSG_REMOVE,
    MSG_START,
    MSG_STOP,
    MSG_TIME,
    MSG_HEARTBIT,
    MSG_PING,
    MSG_EXIT,
    MSG_REPLY,
    MSG_ALIVE,
    MSG_SET_CHILDREN,
    MSG_SET_PARENT
} MessageType;

typedef enum {
    STATUS_OK,
    STATUS_NOT_FOUND,
    STATUS_ALREADY_EXISTS,
    STATUS_UNAVAILABLE,
    STATUS_ERROR
} MessageStatus;

typedef struct {
    MessageType type;
    MessageStatus status;
    int id;
    int parent;
    int left;
    int right;
    int pid;
    int64_t value;
    uint64_t request_id;
} Message;

int send_message(void *socket, const Message *message);
int receive_message(void *socket, Message *message);

void *create_socket(void *context, int type);
int close_socket(void *socket);

int64_t current_time_ms(void);

#define NO_NODE (-1)

int make_endpoint(char *buffer, size_t size,
                  int session, int id);

#endif