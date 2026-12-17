#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hub.h"

const char *hubAuthName(HubAuth auth) {
    switch(auth) {
        case HUB_AUTH_PASSWORD: return "password";
        case HUB_AUTH_KEY: return "key";
        default: return "none";
    }
}

HubAuth hubAuthFromName(const char *name) {
    if(name == NULL) return HUB_AUTH_NONE;
    if(strcmp(name, "password") == 0) return HUB_AUTH_PASSWORD;
    if(strcmp(name, "key") == 0) return HUB_AUTH_KEY;
    return HUB_AUTH_NONE;
}

bool appendNode(
    Hub *hub,
    const char *ip,
    uint16_t port,
    uint16_t ssh_port,
    HubAuth auth,
    const char *username,
    const char *password,
    const char *key_path
) {
    if(hub->current_node_count >= HUB_MAX_NODES) return false;
    if(ip == NULL || ip[0] == '\0') return false;

    Node *nodes = realloc(hub->nodes, sizeof(Node) * (size_t)(hub->current_node_count + 1));
    if(nodes == NULL) return false;

    Node node = {
        .id = (uint16_t)(hub->total_node_count + 1),
        .ip = {0},
        .port = port,
        .ssh_port = ssh_port,
        .auth = auth,
        .username = {0},
        .password = {0},
        .key_path = {0}
    };

    snprintf(node.ip, sizeof(node.ip), "%s", ip);
    if(username != NULL) snprintf(node.username, sizeof(node.username), "%s", username);
    if(password != NULL) snprintf(node.password, sizeof(node.password), "%s", password);
    if(key_path != NULL) snprintf(node.key_path, sizeof(node.key_path), "%s", key_path);

    nodes[hub->current_node_count] = node;

    hub->nodes = nodes;
    hub->current_node_count++;
    hub->total_node_count++;

    return true;
}
