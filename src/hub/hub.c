#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hub.h"

Hub createHub() {
    Hub hub = {
        .current_node_count = 0,
        .total_node_count = 0,
        .nodes = NULL
    };

    return hub;
}

void freeHub(Hub *hub) {
    free(hub->nodes);
    hub->nodes = NULL;
    hub->current_node_count = 0;
}

Node *findNode(
    Hub *hub,
    const char *ip
) {
    if(ip == NULL) return NULL;

    for(uint16_t i = 0; i < hub->current_node_count; i++) {
        if(strcmp(hub->nodes[i].ip, ip) == 0) return &hub->nodes[i];
    }

    return NULL;
}
