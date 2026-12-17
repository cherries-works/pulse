#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hub.h"

bool appendNode(
    Hub *hub,
    const char *ip,
    uint16_t port,
    uint16_t ssh_port,
    const char *username,
    const char *password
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
        .username = {0},
        .password = {0}
    };

    snprintf(node.ip, sizeof(node.ip), "%s", ip);
    if(username != NULL) snprintf(node.username, sizeof(node.username), "%s", username);
    if(password != NULL) snprintf(node.password, sizeof(node.password), "%s", password);

    nodes[hub->current_node_count] = node;

    hub->nodes = nodes;
    hub->current_node_count++;
    hub->total_node_count++;

    return true;
}
