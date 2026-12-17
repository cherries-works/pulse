#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <sys/stat.h>

#include "hub.h"
#include "utils.h"

// trim() only strips leading whitespace, this also strips the tail
static void hubTrim(char *s) {
    trim(s);

    size_t len = strlen(s);
    while(len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

// strips surrounding whitespace and quotes from a toml value, in place
char *hubValue(char *value) {
    hubTrim(value);

    size_t len = strlen(value);
    if(len >= 2 && value[0] == '\"' && value[len - 1] == '\"') {
        value[len - 1] = '\0';
        value++;
    }

    return value;
}

void hubPath(
    CWInfo cwinfo,
    char *out,
    size_t out_size
) {
    snprintf(out, out_size, "%s/hub.toml", cwinfo.pulse);
}

void loadHub(
    Hub *hub,
    CWInfo cwinfo
) {
    char path[BUFFER_ONE_KB];
    hubPath(cwinfo, path, sizeof(path));

    char conf[BUFFER_ONE_KB];
    size_t n = readFile(path, BUFFER_ONE_KB, conf);
    if(n == 0) return;
    conf[n] = '\0';

    Node node = {
        .id = 0,
        .ip = {0},
        .port = 8383,
        .ssh_port = 22,
        .username = {0},
        .password = {0}
    };
    bool in_node = false;

    char *line = conf;
    while(line != NULL && *line != '\0') {
        char *newline = strchr(line, '\n');
        if(newline != NULL) *newline = '\0';

        // tolerate CRLF files
        size_t line_len = strlen(line);
        if(line_len > 0 && line[line_len - 1] == '\r') line[line_len - 1] = '\0';

        if(strcmp(line, "[[nodes]]") == 0) {
            if(in_node) appendNode(hub, node.ip, node.port, node.ssh_port, node.username, node.password);
            memset(&node, 0, sizeof(node));
            node.port = 8383;
            node.ssh_port = 22;
            in_node = true;
        } else if(in_node) {
            char *eq = strchr(line, '=');
            if(eq != NULL) {
                *eq = '\0';
                char *key = line;
                char *value = hubValue(eq + 1);
                hubTrim(key);

                if(strcmp(key, "ip") == 0) {
                    snprintf(node.ip, sizeof(node.ip), "%s", value);
                } else if(strcmp(key, "port") == 0) {
                    int port = atoi(value);
                    if(port > 0 && port <= UINT16_MAX) node.port = (uint16_t)port;
                } else if(strcmp(key, "ssh_port") == 0) {
                    int ssh_port = atoi(value);
                    if(ssh_port > 0 && ssh_port <= UINT16_MAX) node.ssh_port = (uint16_t)ssh_port;
                } else if(strcmp(key, "username") == 0) {
                    snprintf(node.username, sizeof(node.username), "%s", value);
                } else if(strcmp(key, "password") == 0) {
                    snprintf(node.password, sizeof(node.password), "%s", value);
                }
            }
        }

        if(newline == NULL) break;
        line = newline + 1;
    }

    if(in_node) appendNode(hub, node.ip, node.port, node.ssh_port, node.username, node.password);
}

void saveHub(
    Hub *hub,
    CWInfo cwinfo
) {
    char path[BUFFER_ONE_KB];
    hubPath(cwinfo, path, sizeof(path));

    FILE *file = fopen(path, "w");
    if(file == NULL) return;

    for(uint16_t i = 0; i < hub->current_node_count; i++) {
        Node node = hub->nodes[i];

        fprintf(
            file,
            "[[nodes]]\n"
            "ip = \"%s\"\n"
            "port = %" PRIu16 "\n"
            "ssh_port = %" PRIu16 "\n"
            "username = \"%s\"\n"
            "password = \"%s\"\n\n",
            node.ip,
            node.port,
            node.ssh_port,
            node.username,
            node.password
        );
    }

    fclose(file);

    // credentials are stored in plain text, keep the file private
    chmod(path, 0600);
}
