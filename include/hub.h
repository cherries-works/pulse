#ifndef HUB_H
#define HUB_H

#include <stdint.h>
#include <stdbool.h>

#include "setup.h"

#define REMOTE_FETCH_BUFFER (1024 * 32)
#define REMOTE_TIMEOUT_SECONDS 2L
#define REMOTE_BOOTSTRAP_INTERVAL 15 // ssh attempts between failed polls

#define HUB_MAX_NODES 64
#define HUB_IP_LENGTH 46 // covers IPv4 and full IPv6
#define HUB_CREDENTIAL_LENGTH 64

typedef struct {
    char hostname[256];
    float cpu;
    float ram;
    float load;
    bool online;
    char note[64]; // status hint, e.g. bootstrap progress
} HubRow;

typedef struct {
    char data[REMOTE_FETCH_BUFFER];
    size_t len;
} FetchBuffer;

typedef enum {
    HUB_AUTH_NONE = 0, // no credentials, HTTP polling only
    HUB_AUTH_PASSWORD, // username + password, used with sshpass
    HUB_AUTH_KEY      // username + private key file, used with ssh -i
} HubAuth;

typedef struct {
    uint16_t id; // unique identifier

    char ip[HUB_IP_LENGTH];
    uint16_t port; // the port of the node's API
    uint16_t ssh_port; // the port the node's sshd listens on
    HubAuth auth; // how to log in over ssh, if at all
    char username[HUB_CREDENTIAL_LENGTH];
    char password[HUB_CREDENTIAL_LENGTH]; // only for HUB_AUTH_PASSWORD
    char key_path[HUB_CREDENTIAL_LENGTH * 2]; // only for HUB_AUTH_KEY
} Node;

typedef struct {
    uint16_t total_node_count; // total node counts from start
    uint16_t current_node_count; // current node count

    Node *nodes;
} Hub;

extern Hub createHub();
extern const char *hubAuthName(HubAuth auth);
extern HubAuth hubAuthFromName(const char *name);
extern bool appendNode(
    Hub *hub,
    const char *ip,
    uint16_t port,
    uint16_t ssh_port,
    HubAuth auth,
    const char *username,
    const char *password,
    const char *key_path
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
