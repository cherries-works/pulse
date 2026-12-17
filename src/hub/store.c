#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <fcntl.h>
#include <unistd.h>

#include "hub.h"
#include "utils.h"

static void hubTrim(char *s) {
    trim(s);

    size_t len = strlen(s);
    while(len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

char *hubValue(char *value) {
    hubTrim(value);

    size_t len = strlen(value);
    if(len >= 2 && value[0] == '\"' && value[len - 1] == '\"') {
        value[len - 1] = '\0';
        value++;
    }

    char *src = value;
    char *dst = value;
    while(*src != '\0') {
        if(*src == '\\' && src[1] != '\0') {
            src++;
            switch(*src) {
                case 'n': *dst++ = '\n'; break;
                case 'r': *dst++ = '\r'; break;
                case 't': *dst++ = '\t'; break;
                default:  *dst++ = *src;  break;
            }
        } else {
            *dst++ = *src;
        }
        src++;
    }
    *dst = '\0';

    return value;
}

static void hubWriteEscaped(
    FILE *file,
    const char *s
) {
    for(const char *p = s; *p != '\0'; p++) {
        switch(*p) {
            case '"':  fputs("\\\"", file); break;
            case '\\': fputs("\\\\", file); break;
            case '\n': fputs("\\n", file);  break;
            case '\r': fputs("\\r", file);  break;
            case '\t': fputs("\\t", file);  break;
            default:   fputc(*p, file);      break;
        }
    }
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
        .auth = HUB_AUTH_NONE,
        .username = {0},
        .password = {0},
        .key_path = {0}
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
            if(in_node) appendNode(hub, node.ip, node.port, node.ssh_port, node.auth, node.username, node.password, node.key_path);
            memset(&node, 0, sizeof(node));
            node.port = 8383;
            node.ssh_port = 22;
            node.auth = HUB_AUTH_NONE;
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
                } else if(strcmp(key, "auth") == 0) {
                    node.auth = hubAuthFromName(value);
                } else if(strcmp(key, "key_path") == 0) {
                    snprintf(node.key_path, sizeof(node.key_path), "%s", value);
                }
            }
        }

        if(newline == NULL) break;
        line = newline + 1;
    }

    if(in_node) {
        if(node.auth == HUB_AUTH_NONE) {
            if(node.key_path[0] != '\0') node.auth = HUB_AUTH_KEY;
            else if(node.password[0] != '\0') node.auth = HUB_AUTH_PASSWORD;
        }
        appendNode(hub, node.ip, node.port, node.ssh_port, node.auth, node.username, node.password, node.key_path);
    }
}

void saveHub(
    Hub *hub,
    CWInfo cwinfo
) {
    char path[BUFFER_ONE_KB];
    hubPath(cwinfo, path, sizeof(path));

    char tmp_path[BUFFER_ONE_KB];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);

    int fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if(fd < 0) return;

    FILE *file = fdopen(fd, "w");
    if(file == NULL) {
        close(fd);
        unlink(tmp_path);
        return;
    }

    for(uint16_t i = 0; i < hub->current_node_count; i++) {
        Node node = hub->nodes[i];

        fprintf(
            file,
            "[[nodes]]\n"
            "ip = \"%s\"\n"
            "port = %" PRIu16 "\n"
            "ssh_port = %" PRIu16 "\n"
            "auth = \"%s\"\n"
            "username = \"",
            node.ip,
            node.port,
            node.ssh_port,
            hubAuthName(node.auth)
        );
        hubWriteEscaped(file, node.username);
        fputs("\"\n" "password = \"", file);
        hubWriteEscaped(file, node.password);
        fputs("\"\n" "key_path = \"", file);
        hubWriteEscaped(file, node.key_path);
        fputs("\"\n\n", file);
    }

    if(fflush(file) != 0) {
        fclose(file);
        unlink(tmp_path);
        return;
    }

    if(fsync(fileno(file)) != 0) {
        fclose(file);
        unlink(tmp_path);
        return;
    }

    fclose(file);

    if(rename(tmp_path, path) != 0) {
        unlink(tmp_path);
    }
}
