#include "messages.h"
#include "tree.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include <spawn.h>
#include <inttypes.h>

#define REQUEST_TIMEOUT 3000
#define MAX_REQUESTS 256

extern char **environ;

typedef struct {
    int active;
    uint64_t request_id;
    int id;
    MessageType type;
    int64_t deadline;
} Request;

typedef struct {
    Node *root;

    void *context;
    void *input;
    void *output;

    int session;
    int64_t heartbeat_interval;

    uint64_t next_request;
    Request requests[MAX_REQUESTS];
} Controller;

static volatile sig_atomic_t interrupted = 0;

static void signal_handler(int sig) {
    (void)sig;
    interrupted = 1;
}

static int parse_int(const char *str, int *value) {
    if (str == NULL) {
        return -1;
    }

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

static void *connect_node(Controller *controller, int id) {
    char endpoint[128];

    if (make_endpoint(endpoint, sizeof(endpoint),
                      controller->session, id) == -1) {
        return NULL;
    }

    void *socket = create_socket(controller->context,
                                 ZMQ_PUSH);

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

static int send_wait(void *socket, const Message *message) {
    zmq_pollitem_t item = {
        socket, 0, ZMQ_POLLOUT, 0
    };

    int result;

    do {
        result = zmq_poll(&item, 1, REQUEST_TIMEOUT);
    } while (result == -1 && errno == EINTR && !interrupted);

    if (result == -1) {
        perror("zmq_poll");
        return -1;
    }

    if (result == 0) {
        return -1;
    }

    return send_message(socket, message) == 1 ? 0 : -1;
}

static int send_direct(Controller *controller,
                       int id, Message *message) {
    void *socket = connect_node(controller, id);

    if (socket == NULL) {
        return -1;
    }

    int linger = REQUEST_TIMEOUT;

    if (zmq_setsockopt(socket, ZMQ_LINGER,
                       &linger, sizeof(linger)) == -1) {
        perror("zmq_setsockopt");
        close_socket(socket);
        return -1;
    }

    int result = send_wait(socket, message);

    if (close_socket(socket) == -1) {
        result = -1;
    }

    return result;
}

static int update_root(Controller *controller) {
    if (controller->output != NULL) {
        if (close_socket(controller->output) == -1) {
            return -1;
        }

        controller->output = NULL;
    }

    if (controller->root != NULL) {
        controller->output =
            connect_node(controller, controller->root->id);

        if (controller->output == NULL) {
            return -1;
        }
    }

    return 0;
}

static int update_children(Controller *controller, Node *node) {
    if (node == NULL) {
        return 0;
    }

    Message message = {0};

    message.type = MSG_SET_CHILDREN;
    message.id = node->id;

    message.left = node->left != NULL
                 ? node->left->id : NO_NODE;

    message.right = node->right != NULL
                  ? node->right->id : NO_NODE;

    return send_direct(controller, node->id, &message);
}

static int update_parent(Controller *controller, Node *node) {
    Message message = {0};

    message.type = MSG_SET_PARENT;
    message.id = node->id;

    message.parent = node->parent != NULL
                   ? node->parent->id : NO_NODE;

    return send_direct(controller, node->id, &message);
}

static int rebuild_connections(Controller *controller,
                               Node *node) {
    if (node == NULL) {
        return 0;
    }

    if (!node->available) {
        return 0;
    }

    if (update_parent(controller, node) == -1 ||
        update_children(controller, node) == -1) {
        return -1;
    }

    if (rebuild_connections(controller, node->left) == -1 ||
        rebuild_connections(controller, node->right) == -1) {
        return -1;
    }

    return 0;
}

static int terminate_process(pid_t pid) {
    if (pid <= 0) {
        return 0;
    }

    if (kill(pid, SIGTERM) == -1 && errno != ESRCH) {
        perror("kill");
        return -1;
    }

    pid_t result;

    do {
        result = waitpid(pid, NULL, 0);
    } while (result == -1 && errno == EINTR);

    if (result == -1 && errno != ECHILD) {
        perror("waitpid");
        return -1;
    }

    return 0;
}

static void create_node(Controller *controller,
                        int id, int has_parent,
                        int parent_id) {
    if (id == NO_NODE) {
        printf("Error: Reserved id\n");
        return;
    }

    if (tree_find(controller->root, id) != NULL) {
        printf("Error: Already exists\n");
        return;
    }

    Node *parent = tree_find_parent(controller->root, id);

    int expected_parent = parent != NULL
                        ? parent->id : NO_NODE;

    if (has_parent && parent_id != expected_parent) {
        if (parent_id != NO_NODE &&
            tree_find(controller->root, parent_id) == NULL) {
            printf("Error: Parent not found\n");
        } else {
            printf("Error: Invalid parent for BST\n");
        }

        return;
    }

    if (parent != NULL && !tree_is_available(parent)) {
        printf("Error: Parent is unavailable\n");
        return;
    }

    char id_string[32];
    char parent_string[32];
    char session_string[32];

    snprintf(id_string, sizeof(id_string), "%d", id);
    snprintf(parent_string, sizeof(parent_string),
             "%d", expected_parent);
    snprintf(session_string, sizeof(session_string),
             "%d", controller->session);

    char *args[] = {
        "./worker",
        id_string,
        parent_string,
        session_string,
        NULL
    };

    pid_t pid;

    int result = posix_spawn(&pid, "./worker",
                             NULL, NULL, args, environ);

    if (result != 0) {
        fprintf(stderr, "posix_spawn: %s\n",
                strerror(result));
        printf("Error: Cannot create process\n");
        return;
    }

    Node *node = tree_insert(&controller->root, id, pid);

    if (node == NULL) {
        terminate_process(pid);
        printf("Error: Cannot insert node\n");
        return;
    }

    Message ping = {0};

    ping.type = MSG_PING;
    ping.id = id;

    if (send_direct(controller, id, &ping) == -1) {
        terminate_process(pid);
        tree_remove(&controller->root, id);
        printf("Error: Worker is unavailable\n");
        return;
    }

    if (parent == NULL) {
        result = update_root(controller);
    } else {
        result = update_children(controller, parent);
    }

    if (result == -1) {
        terminate_process(pid);
        tree_remove(&controller->root, id);
        printf("Error: Cannot connect node\n");
        return;
    }

    if (controller->heartbeat_interval > 0) {
        Message heartbeat = {0};

        heartbeat.type = MSG_HEARTBIT;
        heartbeat.id = id;
        heartbeat.value = controller->heartbeat_interval;

        if (send_direct(controller, id, &heartbeat) == -1) {
            fprintf(stderr, "Cannot configure heartbit\n");
        }
    }

    printf("Ok: %d\n", (int)pid);
}

static void remove_node(Controller *controller, int id) {
    Node *node = tree_find(controller->root, id);

    if (node == NULL) {
        printf("Error: Not found\n");
        return;
    }

    if (!tree_is_available(node)) {
        printf("Error: Node is unavailable\n");
        return;
    }

    if (terminate_process(node->pid) == -1) {
        printf("Error: Cannot terminate process\n");
        return;
    }

    if (tree_remove(&controller->root, id) == -1) {
        printf("Error: Cannot remove node\n");
        return;
    }

    if (update_root(controller) == -1 ||
        rebuild_connections(controller,
                            controller->root) == -1) {
        printf("Error: Cannot rebuild connections\n");
        return;
    }

    printf("Ok\n");
}

static Request *find_request(Controller *controller,
                             uint64_t request_id) {
    for (int i = 0; i < MAX_REQUESTS; i++) {
        if (controller->requests[i].active &&
            controller->requests[i].request_id == request_id) {
            return &controller->requests[i];
        }
    }

    return NULL;
}

static Request *new_request(Controller *controller,
                            int id, MessageType type) {
    int64_t now = current_time_ms();

    if (now == -1) {
        return NULL;
    }

    for (int i = 0; i < MAX_REQUESTS; i++) {
        Request *request = &controller->requests[i];

        if (!request->active) {
            request->active = 1;
            request->request_id = ++controller->next_request;
            request->id = id;
            request->type = type;
            request->deadline = now + REQUEST_TIMEOUT;

            return request;
        }
    }

    return NULL;
}

static void execute_command(Controller *controller,
                            int id, MessageType type) {
    Node *node = tree_find(controller->root, id);

    if (node == NULL) {
        if (type == MSG_PING) {
            printf("Error: Not found\n");
        } else {
            printf("Error:%d: Not found\n", id);
        }

        return;
    }

    if (!tree_is_available(node)) {
        if (type == MSG_PING) {
            printf("Ok: 0\n");
        } else {
            printf("Error:%d: Node is unavailable\n", id);
        }

        return;
    }

    Request *request = new_request(controller, id, type);

    if (request == NULL) {
        printf("Error: Cannot create request\n");
        return;
    }

    Message message = {0};

    message.type = type;
    message.id = id;
    message.request_id = request->request_id;

    if (controller->output == NULL ||
        send_message(controller->output, &message) != 1) {
        request->active = 0;

        if (type == MSG_PING) {
            printf("Ok: 0\n");
        } else {
            printf("Error:%d: Node is unavailable\n", id);
        }
    }
}

static void handle_reply(Controller *controller,
                         const Message *message) {
    if (message->type == MSG_ALIVE) {
        Node *node = tree_find(controller->root, message->id);

        if (node != NULL && node->pid == message->pid) {
            int64_t now = current_time_ms();

            if (now != -1) {
                node->last_heartbeat = now;
                node->available = 1;
            }
        }

        return;
    }

    if (message->type != MSG_REPLY) {
        return;
    }

    Request *request =
        find_request(controller, message->request_id);

    if (request == NULL) {
        return;
    }

    if (request->type == MSG_PING) {
        printf("Ok: %d\n", message->status == STATUS_OK);

    } else if (message->status == STATUS_OK) {
        if (request->type == MSG_TIME) {
            printf("Ok:%d: %" PRId64 "\n",
                   request->id, message->value);
        } else {
            printf("Ok:%d\n", request->id);
        }

    } else if (message->status == STATUS_NOT_FOUND) {
        printf("Error:%d: Not found\n", request->id);

    } else if (message->status == STATUS_UNAVAILABLE) {
        printf("Error:%d: Node is unavailable\n",
               request->id);

    } else {
        printf("Error:%d: Execution failed\n", request->id);
    }

    request->active = 0;
}

static void check_requests(Controller *controller,
                           int64_t now) {
    for (int i = 0; i < MAX_REQUESTS; i++) {
        Request *request = &controller->requests[i];

        if (request->active && now >= request->deadline) {
            if (request->type == MSG_PING) {
                printf("Ok: 0\n");
            } else {
                printf("Error:%d: Node is unavailable\n",
                       request->id);
            }

            request->active = 0;
        }
    }
}

static int configure_heartbeat(Controller *controller,
                               Node *node,
                               int interval) {
    if (node == NULL) {
        return 0;
    }

    int64_t now = current_time_ms();

    if (now == -1) {
        return -1;
    }

    node->last_heartbeat = now;

    Message message = {0};

    message.type = MSG_HEARTBIT;
    message.id = node->id;
    message.value = interval;

    int result = 0;

    if (tree_is_available(node) &&
        send_direct(controller, node->id, &message) == -1) {
        result = -1;
    }

    if (configure_heartbeat(controller,
                            node->left, interval) == -1) {
        result = -1;
    }

    if (configure_heartbeat(controller,
                            node->right, interval) == -1) {
        result = -1;
    }

    return result;
}

static void check_heartbeat(Controller *controller,
                            Node *node, int64_t now) {
    if (node == NULL ||
        controller->heartbeat_interval <= 0) {
        return;
    }

    if (node->available &&
        now - node->last_heartbeat >=
        4 * controller->heartbeat_interval) {

        node->available = 0;

        printf("Heartbit: node %d is unavailable now\n",
               node->id);
    }

    check_heartbeat(controller, node->left, now);
    check_heartbeat(controller, node->right, now);
}

static void mark_dead(Node *node, pid_t pid) {
    if (node == NULL) {
        return;
    }

    if (node->pid == pid) {
        node->pid = 0;
        return;
    }

    mark_dead(node->left, pid);
    mark_dead(node->right, pid);
}

static void reap_children(Controller *controller) {
    while (1) {
        pid_t pid = waitpid(-1, NULL, WNOHANG);

        if (pid > 0) {
            mark_dead(controller->root, pid);
        } else if (pid == 0) {
            return;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == ECHILD) {
            return;
        } else {
            perror("waitpid");
            return;
        }
    }
}

static int handle_command(Controller *controller, char *line) {
    char *command = strtok(line, " \t\r\n");

    if (command == NULL) {
        return 1;
    }

    if (strcmp(command, "exit") == 0) {
        return 0;
    }

    int id;

    if (parse_int(strtok(NULL, " \t\r\n"), &id) == -1) {
        printf("Error: Invalid argument\n");
        return 1;
    }

    if (strcmp(command, "create") == 0) {
        char *argument = strtok(NULL, " \t\r\n");

        int parent = NO_NODE;

        if (argument != NULL &&
            parse_int(argument, &parent) == -1) {
            printf("Error: Invalid parent\n");
            return 1;
        }

        create_node(controller, id,
                    argument != NULL, parent);

    } else if (strcmp(command, "remove") == 0) {
        remove_node(controller, id);

    } else if (strcmp(command, "exec") == 0) {
        char *subcommand = strtok(NULL, " \t\r\n");

        if (subcommand == NULL) {
            printf("Error: Missing subcommand\n");

        } else if (strcmp(subcommand, "start") == 0) {
            execute_command(controller, id, MSG_START);

        } else if (strcmp(subcommand, "stop") == 0) {
            execute_command(controller, id, MSG_STOP);

        } else if (strcmp(subcommand, "time") == 0) {
            execute_command(controller, id, MSG_TIME);

        } else {
            printf("Error: Unknown subcommand\n");
        }

    } else if (strcmp(command, "ping") == 0) {
        execute_command(controller, id, MSG_PING);

    } else if (strcmp(command, "heartbit") == 0) {
        if (id <= 0) {
            printf("Error: Invalid interval\n");
            return 1;
        }

        controller->heartbeat_interval = id;

        if (configure_heartbeat(controller,
                                controller->root, id) == -1) {
            printf("Error: Cannot configure all nodes\n");
        } else {
            printf("Ok\n");
        }

    } else {
        printf("Error: Unknown command\n");
    }

    return 1;
}

static void terminate_tree(Node *node) {
    if (node == NULL) {
        return;
    }

    terminate_tree(node->left);
    terminate_tree(node->right);

    terminate_process(node->pid);
}

static int controller_loop(Controller *controller) {
    char line[256];

    while (!interrupted) {
        zmq_pollitem_t items[] = {
            {controller->input, 0, ZMQ_POLLIN, 0},
            {NULL, STDIN_FILENO, ZMQ_POLLIN, 0}
        };

        int result = zmq_poll(items, 2, 20);

        if (result == -1) {
            if (errno == EINTR) {
                continue;
            }

            perror("zmq_poll");
            return -1;
        }

        if (items[0].revents & ZMQ_POLLIN) {
            Message message;

            result = receive_message(controller->input,
                                     &message);

            if (result == -1) {
                return -1;
            }

            if (result == 1) {
                handle_reply(controller, &message);
            }
        }

        if (items[1].revents & ZMQ_POLLIN) {
            if (fgets(line, sizeof(line), stdin) == NULL) {
                if (ferror(stdin)) {
                    perror("fgets");
                    return -1;
                }

                break;
            }

            if (!handle_command(controller, line)) {
                break;
            }
        }

        reap_children(controller);

        int64_t now = current_time_ms();

        if (now == -1) {
            return -1;
        }

        check_requests(controller, now);
        check_heartbeat(controller, controller->root, now);
    }

    return 0;
}

int main(void) {
    Controller controller = {0};

    controller.session = (int)getpid();

    if (setvbuf(stdout, NULL, _IONBF, 0) != 0 ||
        setvbuf(stdin, NULL, _IONBF, 0) != 0) {
        fprintf(stderr, "Cannot configure buffering\n");
        return EXIT_FAILURE;
    }

    struct sigaction action = {0};

    action.sa_handler = signal_handler;

    if (sigemptyset(&action.sa_mask) == -1 ||
        sigaction(SIGINT, &action, NULL) == -1 ||
        sigaction(SIGTERM, &action, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    controller.context = zmq_ctx_new();

    if (controller.context == NULL) {
        perror("zmq_ctx_new");
        return EXIT_FAILURE;
    }

    controller.input = create_socket(controller.context,
                                     ZMQ_PULL);

    int result = -1;

    if (controller.input != NULL) {
        char endpoint[128];

        if (make_endpoint(endpoint, sizeof(endpoint),
                          controller.session, NO_NODE) == 0) {

            if (zmq_bind(controller.input, endpoint) == -1) {
                perror("zmq_bind");
            } else {
                printf("Controller PID: %d\n",
                       controller.session);

                result = controller_loop(&controller);
            }
        }
    }

    terminate_tree(controller.root);
    tree_free(controller.root);

    if (controller.output != NULL &&
        close_socket(controller.output) == -1) {
        result = -1;
    }

    if (controller.input != NULL &&
        close_socket(controller.input) == -1) {
        result = -1;
    }

    int status;

    do {
        status = zmq_ctx_term(controller.context);
    } while (status == -1 && errno == EINTR);

    if (status == -1) {
        perror("zmq_ctx_term");
        result = -1;
    }

    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}