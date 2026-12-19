#include "messages.h"

#include <stdio.h>
#include <errno.h>
#include <time.h>

void *create_socket(void *context, int type) {
    void *socket = zmq_socket(context, type);

    if (socket == NULL) {
        perror("zmq_socket");
        return NULL;
    }

    int linger = 0;

    if (zmq_setsockopt(socket, ZMQ_LINGER,
                       &linger, sizeof(linger)) == -1) {
        perror("zmq_setsockopt");
        close_socket(socket);
        return NULL;
                       }

    return socket;
}

int close_socket(void *socket) {
    if (zmq_close(socket) == -1) {
        perror("zmq_close");
        return -1;
    }

    return 0;
}

int send_message(void *socket, const Message *message) {
    int result;

    do {
        result = zmq_send(socket, message,
                          sizeof(Message), ZMQ_DONTWAIT);
    } while (result == -1 && errno == EINTR);

    if (result == -1) {
        if (errno == EAGAIN) {
            return 0;
        }

        perror("zmq_send");
        return -1;
    }

    if (result != (int)sizeof(Message)) {
        fprintf(stderr, "Invalid message size\n");
        return -1;
    }

    return 1;
}

int receive_message(void *socket, Message *message) {
    int result;

    do {
        result = zmq_recv(socket, message,
                          sizeof(Message), ZMQ_DONTWAIT);
    } while (result == -1 && errno == EINTR);

    if (result == -1) {
        if (errno == EAGAIN) {
            return 0;
        }

        perror("zmq_recv");
        return -1;
    }

    if (result != (int)sizeof(Message)) {
        fprintf(stderr, "Invalid message size\n");
        return -1;
    }

    return 1;
}

int64_t current_time_ms(void) {
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        perror("clock_gettime");
        return -1;
    }

    return now.tv_sec * 1000LL
         + now.tv_nsec / 1000000LL;
}

int make_endpoint(char *buffer, size_t size,
                  int session, int id) {
    int result = snprintf(buffer, size,
                          "ipc://@oslab_%d_%d",
                          session, id);

    if (result < 0 || (size_t)result >= size) {
        fprintf(stderr, "Invalid endpoint\n");
        return -1;
    }

    return 0;
}