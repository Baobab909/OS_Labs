#include "tree.h"
#include "messages.h"

#include <stdio.h>
#include <stdlib.h>

Node *tree_find(Node *root, int id) {
    while (root != NULL) {
        if (id == root->id) {
            return root;
        }

        if (id < root->id) {
            root = root->left;
        } else {
            root = root->right;
        }
    }

    return NULL;
}

Node *tree_find_parent(Node *root, int id) {
    Node *parent = NULL;

    while (root != NULL) {
        parent = root;

        if (id < root->id) {
            root = root->left;
        } else if (id > root->id) {
            root = root->right;
        } else {
            return NULL;
        }
    }

    return parent;
}

Node *tree_insert(Node **root, int id, pid_t pid) {
    if (tree_find(*root, id) != NULL) {
        return NULL;
    }

    Node *parent = tree_find_parent(*root, id);

    Node *node = malloc(sizeof(Node));

    if (node == NULL) {
        perror("malloc");
        return NULL;
    }

    int64_t now = current_time_ms();

    if (now == -1) {
        free(node);
        return NULL;
    }

    node->id = id;
    node->pid = pid;
    node->available = 1;
    node->last_heartbeat = now;

    node->parent = parent;
    node->left = NULL;
    node->right = NULL;

    if (parent == NULL) {
        *root = node;
    } else if (id < parent->id) {
        parent->left = node;
    } else {
        parent->right = node;
    }

    return node;
}

static Node *tree_min(Node *node) {
    while (node->left != NULL) {
        node = node->left;
    }

    return node;
}

static void replace_node(Node **root,
                         Node *old_node,
                         Node *new_node) {
    if (old_node->parent == NULL) {
        *root = new_node;
    } else if (old_node == old_node->parent->left) {
        old_node->parent->left = new_node;
    } else {
        old_node->parent->right = new_node;
    }

    if (new_node != NULL) {
        new_node->parent = old_node->parent;
    }
}

int tree_remove(Node **root, int id) {
    Node *node = tree_find(*root, id);

    if (node == NULL) {
        return -1;
    }

    if (node->left == NULL) {
        replace_node(root, node, node->right);

    } else if (node->right == NULL) {
        replace_node(root, node, node->left);

    } else {
        Node *next = tree_min(node->right);

        if (next->parent != node) {
            replace_node(root, next, next->right);

            next->right = node->right;
            next->right->parent = next;
        }

        replace_node(root, node, next);

        next->left = node->left;
        next->left->parent = next;
    }

    free(node);

    return 0;
}

int tree_is_available(Node *node) {
    if (node == NULL) {
        return 0;
    }

    while (node != NULL) {
        if (!node->available) {
            return 0;
        }

        node = node->parent;
    }

    return 1;
}

void tree_free(Node *root) {
    if (root == NULL) {
        return;
    }

    tree_free(root->left);
    tree_free(root->right);

    free(root);
}