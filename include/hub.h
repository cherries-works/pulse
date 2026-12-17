#ifndef HUB_H
#define HUB_H

#include <stdint.h>
#include <stdbool.h>

#include "setup.h"

#define HUB_MAX_NODES 64
#define HUB_IP_LENGTH 46 // covers IPv4 and full IPv6
#define HUB_CREDENTIAL_LENGTH 64

typedef struct {
    uint16_t id; // unique identifier

    char ip[HUB_IP_LENGTH];
    uint16_t port; // the port of the node's API
    uint16_t ssh_port; // the port the node's sshd listens on
    char username[HUB_CREDENTIAL_LENGTH];
    char password[HUB_CREDENTIAL_LENGTH];
} Node;

typedef struct {
    uint16_t total_node_count; // total node counts from start
    uint16_t current_node_count; // current node count

    Node *nodes;
} Hub;

extern Hub createHub();
extern bool appendNode(
    Hub *hub,
    const char *ip,
    uint16_t port,
    uint16_t ssh_port,
    const char *username,
    const char *password
);
extern void removeNode(
    Hub *hub,
    uint16_t id
);
extern Node *findNode(
    Hub *hub,
    const char *ip
);
extern void freeHub(Hub *hub);

extern void loadHub(
    Hub *hub,
    CWInfo cwinfo
);
extern void saveHub(
    Hub *hub,
    CWInfo cwinfo
);

#endif
