#ifndef TREE_H
#define TREE_H

#include <stdint.h>
#include <sys/types.h>

typedef struct Node {
    int id;
    pid_t pid;

    int available;
    int64_t last_heartbeat;

    struct Node *parent;
    struct Node *left;
    struct Node *right;
} Node;

Node *tree_find(Node *root, int id);
Node *tree_find_parent(Node *root, int id);

Node *tree_insert(Node **root, int id, pid_t pid);

int tree_remove(Node **root, int id);
int tree_is_available(Node *node);

void tree_free(Node *root);

#endif