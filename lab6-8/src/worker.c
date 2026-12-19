#include "messages.h"
#include "timer.h"

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <unistd.h>

typedef struct {
    int id;
    int session;

    void *context;
    void *input;
    void *parent;

    void *left;
    void *right;

    int parent_id;
    int left_id;
    int right_id;

    Timer timer;

    int64_t heartbeat_interval;
    int64_t last_heartbeat;

    int running;
} Worker;

static volatile sig_atomic_t interrupted = 0;

static void signal_handler(int sig) {
    (void)sig;
    interrupted = 1;
}

static int parse_int(const char *str, int *value) {
    char *end;

    errno = 0;
    long number = strtol(str, &end, 10);

    if (errno != 0 || end == str || *end != '\0'
        || number < INT_MIN || number > INT_MAX) {
        return -1;
    }

    *value = (int)number;
    return 0;
}

static void *connect_node(Worker *worker, int id) {
    char endpoint[128];

    if (make_endpoint(endpoint, sizeof(endpoint),
                      worker->session, id) == -1) {
        return NULL;
    }

    void *socket = create_socket(worker->context, ZMQ_PUSH);

    if (socket == NULL) {
        return NULL;
    }

    int immediate = 1;

    if (zmq_setsockopt(socket, ZMQ_IMMEDIATE,
                       &immediate, sizeof(immediate)) == -1) {
        perror("zmq_setsockopt");
        close_socket(socket);
        return NULL;
    }

    if (zmq_connect(socket, endpoint) == -1) {
        perror("zmq_connect");
        close_socket(socket);
        return NULL;
    }

    return socket;
}

static int change_connection(Worker *worker,
                             void **socket,
                             int *old_id,
                             int new_id) {
    if (*old_id == new_id) {
        return 0;
    }

    void *new_socket = NULL;

    if (new_id != NO_NODE) {
        new_socket = connect_node(worker, new_id);

        if (new_socket == NULL) {
            return -1;
        }
    }

    if (*socket != NULL) {
        if (close_socket(*socket) == -1) {
            if (new_socket != NULL) {
                close_socket(new_socket);
            }

            return -1;
        }
    }

    *socket = new_socket;
    *old_id = new_id;

    return 0;
}

static int send_up(Worker *worker, const Message *message) {
    zmq_pollitem_t item = {
        worker->parent, 0, ZMQ_POLLOUT, 0
    };

    int result;

    do {
        result = zmq_poll(&item, 1, 1000);
    } while (result == -1 && errno == EINTR && !interrupted);

    if (result <= 0) {
        return result;
    }

    return send_message(worker->parent, message);
}

static void send_reply(Worker *worker,
                       const Message *request,
                       MessageStatus status,
                       int64_t value) {
    Message reply = {0};

    reply.type = MSG_REPLY;
    reply.status = status;
    reply.id = request->id;
    reply.request_id = request->request_id;
    reply.value = value;
    reply.pid = getpid();

    int result = send_up(worker, &reply);

    if (result != 1) {
        fprintf(stderr, "Node %d: reply was not sent\n",
                worker->id);
    }
}

static void execute_timer(Worker *worker,
                          const Message *message) {
    int result = -1;
    int64_t value = 0;

    switch (message->type) {
        case MSG_START:
            result = timer_start(&worker->timer);
            break;

        case MSG_STOP:
            result = timer_stop(&worker->timer);
            break;

        case MSG_TIME:
            result = timer_time(&worker->timer, &value);
            break;

        default:
            break;
    }

    if (result == -1) {
        send_reply(worker, message, STATUS_ERROR, 0);
    } else {
        send_reply(worker, message, STATUS_OK, value);
    }
}

static void forward_message(Worker *worker,
                            const Message *message) {
    void *socket;

    if (message->id < worker->id) {
        socket = worker->left;
    } else {
        socket = worker->right;
    }

    if (socket == NULL) {
        send_reply(worker, message, STATUS_NOT_FOUND, 0);
        return;
    }

    int result = send_message(socket, message);

    if (result != 1) {
        send_reply(worker, message, STATUS_UNAVAILABLE, 0);
    }
}

static void process_message(Worker *worker,
                            const Message *message) {
    if (message->type == MSG_REPLY ||
        message->type == MSG_ALIVE) {

        if (send_up(worker, message) != 1) {
            fprintf(stderr, "Node %d: forwarding failed\n",
                    worker->id);
        }

        return;
    }

    if (message->id != worker->id) {
        forward_message(worker, message);
        return;
    }

    switch (message->type) {
        case MSG_START:
        case MSG_STOP:
        case MSG_TIME:
            execute_timer(worker, message);
            break;

        case MSG_PING:
            send_reply(worker, message, STATUS_OK, 1);
            break;

        case MSG_HEARTBIT:
            if (message->value <= 0) {
                send_reply(worker, message, STATUS_ERROR, 0);
                break;
            }

            worker->heartbeat_interval = message->value;
            worker->last_heartbeat = 0;

            send_reply(worker, message, STATUS_OK, 0);
            break;

        case MSG_SET_PARENT: {
            if (worker->parent_id == message->parent) {
                break;
            }

            void *new_parent = connect_node(
                worker, message->parent
            );

            if (new_parent == NULL) {
                send_reply(worker, message, STATUS_ERROR, 0);
                break;
            }

            if (close_socket(worker->parent) == -1) {
                close_socket(new_parent);
                worker->running = 0;
                break;
            }

            worker->parent = new_parent;
            worker->parent_id = message->parent;

            break;
        }

        case MSG_SET_CHILDREN:
            if (change_connection(worker,
                                  &worker->left,
                                  &worker->left_id,
                                  message->left) == -1 ||
                change_connection(worker,
                                  &worker->right,
                                  &worker->right_id,
                                  message->right) == -1) {
                send_reply(worker, message, STATUS_ERROR, 0);
            } else {
                send_reply(worker, message, STATUS_OK, 0);
            }

            break;

        case MSG_REMOVE:
        case MSG_EXIT:
            send_reply(worker, message, STATUS_OK, 0);
            worker->running = 0;
            break;

        default:
            send_reply(worker, message, STATUS_ERROR, 0);
            break;
    }
}

static int send_heartbeat(Worker *worker) {
    if (worker->heartbeat_interval <= 0) {
        return 0;
    }

    int64_t now = current_time_ms();

    if (now == -1) {
        return -1;
    }

    if (now - worker->last_heartbeat <
        worker->heartbeat_interval) {
        return 0;
    }

    Message message = {0};

    message.type = MSG_ALIVE;
    message.id = worker->id;
    message.pid = getpid();
    message.status = STATUS_OK;

    int result = send_up(worker, &message);

    worker->last_heartbeat = now;

    if (result == -1) {
        return -1;
    }

    return 0;
}

static int worker_loop(Worker *worker) {
    while (worker->running && !interrupted) {
        zmq_pollitem_t item = {
            worker->input, 0, ZMQ_POLLIN, 0
        };

        int result = zmq_poll(&item, 1, 20);

        if (result == -1) {
            if (errno == EINTR) {
                continue;
            }

            perror("zmq_poll");
            return -1;
        }

        if (item.revents & ZMQ_POLLIN) {
            Message message;

            result = receive_message(worker->input,
                                     &message);

            if (result == -1) {
                return -1;
            }

            if (result == 1) {
                process_message(worker, &message);
            }
        }

        if (worker->running &&
            send_heartbeat(worker) == -1) {
            return -1;
        }
    }

    return 0;
}

static int cleanup(Worker *worker) {
    int result = 0;

    if (worker->left != NULL &&
        close_socket(worker->left) == -1) {
        result = -1;
    }

    if (worker->right != NULL &&
        close_socket(worker->right) == -1) {
        result = -1;
    }

    if (worker->parent != NULL &&
        close_socket(worker->parent) == -1) {
        result = -1;
    }

    if (worker->input != NULL &&
        close_socket(worker->input) == -1) {
        result = -1;
    }

    if (worker->context != NULL) {
        int status;

        do {
            status = zmq_ctx_term(worker->context);
        } while (status == -1 && errno == EINTR);

        if (status == -1) {
            perror("zmq_ctx_term");
            result = -1;
        }
    }

    return result;
}

int main(int argc, char *argv[]) {
    if (argc != 4) {
        fprintf(stderr,
                "Usage: %s id parent session\n",
                argv[0]);

        return EXIT_FAILURE;
    }

    Worker worker = {0};
    int parent_id;

    if (parse_int(argv[1], &worker.id) == -1 ||
        parse_int(argv[2], &parent_id) == -1 ||
        parse_int(argv[3], &worker.session) == -1) {
        fprintf(stderr, "Invalid arguments\n");
        return EXIT_FAILURE;
    }

    worker.parent_id = parent_id;
    worker.left_id = NO_NODE;
    worker.right_id = NO_NODE;
    worker.running = 1;

    timer_init(&worker.timer);

    struct sigaction action = {0};

    action.sa_handler = signal_handler;

    if (sigemptyset(&action.sa_mask) == -1) {
        perror("sigemptyset");
        return EXIT_FAILURE;
    }

    if (sigaction(SIGTERM, &action, NULL) == -1 ||
        sigaction(SIGINT, &action, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    worker.context = zmq_ctx_new();

    if (worker.context == NULL) {
        perror("zmq_ctx_new");
        return EXIT_FAILURE;
    }

    worker.input = create_socket(worker.context, ZMQ_PULL);

    if (worker.input == NULL) {
        cleanup(&worker);
        return EXIT_FAILURE;
    }

    char endpoint[128];

    if (make_endpoint(endpoint, sizeof(endpoint),
                      worker.session, worker.id) == -1) {
        cleanup(&worker);
        return EXIT_FAILURE;
    }

    if (zmq_bind(worker.input, endpoint) == -1) {
        perror("zmq_bind");
        cleanup(&worker);
        return EXIT_FAILURE;
    }

    worker.parent = connect_node(&worker, parent_id);

    if (worker.parent == NULL) {
        cleanup(&worker);
        return EXIT_FAILURE;
    }

    int result = worker_loop(&worker);

    if (cleanup(&worker) == -1) {
        result = -1;
    }

    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}