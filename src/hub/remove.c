#include <stdio.h>
#include <stdlib.h>

#include "hub.h"

void removeNode(
    Hub *hub,
    uint16_t id
) {
    Node *nodes = hub->nodes;
    if(nodes == NULL || hub->current_node_count == 0) return;

    uint16_t index = hub->current_node_count;
    for(uint16_t i = 0; i < hub->current_node_count; i++) {
        if(nodes[i].id == id) {
            index = i;
            break;
        }
    }

    // id not found, nothing to remove
    if(index == hub->current_node_count) return;

    for(uint16_t i = index; i < (uint16_t)(hub->current_node_count - 1); i++) {
        nodes[i] = nodes[i + 1];
    }

    hub->current_node_count--;

    if(hub->current_node_count == 0) {
        free(hub->nodes);
        hub->nodes = NULL;
        return;
    }

    Node *shrunk = realloc(hub->nodes, sizeof(Node) * (size_t)hub->current_node_count);
    if(shrunk != NULL) hub->nodes = shrunk;
}
