#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <inttypes.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <curl/curl.h>

#include "parse.h"
#include "render.h"
#include "utils.h"
#include "http.h"
#include "daemon.h"
#include "log.h"
#include "app.h"
#include "setup.h"
#include "args.h"
#include "hub.h"

// compile-time constant: the fetch buffer is embedded in a struct
#define REMOTE_FETCH_BUFFER (1024 * 32)
#define REMOTE_TIMEOUT_SECONDS 2L
#define REMOTE_BOOTSTRAP_INTERVAL 15 // ssh attempts between failed polls

static bool validIp(const char *ip) {
    struct in_addr ipv4;
    struct in6_addr ipv6;

    if(inet_pton(AF_INET, ip, &ipv4) == 1) return true;
    if(inet_pton(AF_INET6, ip, &ipv6) == 1) return true;

    return false;
}

static bool nodeHasSshCredentials(Node node) {
    return node.username[0] != '\0' && node.password[0] != '\0';
}

// ssh into the node and start pulse there, so the hub has something to poll.
// runs "nohup pulse monitor --web --headless" in the background of the node.
static void startRemotePulse(Node node) {
    char port_str[8];
    char ssh_port_str[8];
    snprintf(port_str, sizeof(port_str), "%" PRIu16, node.port);
    snprintf(ssh_port_str, sizeof(ssh_port_str), "%" PRIu16, node.ssh_port);

    char target[HUB_CREDENTIAL_LENGTH + HUB_IP_LENGTH + 2];
    snprintf(target, sizeof(target), "%s@%s", node.username, node.ip);

    size_t command_size = BUFFER_ONE_KB / 4;
    char command[command_size];
    snprintf(
        command,
        command_size,
        "nohup pulse monitor --web --headless --port %s >/dev/null 2>&1 &",
        port_str);

    char *argv[] = {
        "sshpass", "-e", "ssh",
        "-o", "StrictHostKeyChecking=accept-new",
        "-o", "ConnectTimeout=5",
        "-p", ssh_port_str,
        target, command, NULL
    };

    pid_t pid = fork();
    if(pid == 0) {
        setenv("SSHPASS", node.password, 1);
        
        execvp(argv[0], argv);
        exit(EXIT_SUCCESS);
    }

    if(pid > 0) waitpid(pid, NULL, 0);
}

typedef struct {
    char data[REMOTE_FETCH_BUFFER];
    size_t len;
} FetchBuffer;

// curl callback function
size_t fetchCB(
    char *ptr,
    size_t size,
    size_t nmemb,
    void *userdata
) {
    FetchBuffer *buffer = (FetchBuffer *)userdata;
    size_t total = size * nmemb;

    if(buffer->len + total >= sizeof(buffer->data)) {
        total = sizeof(buffer->data) - buffer->len - 1;
    }

    memcpy(buffer->data + buffer->len, ptr, total);
    buffer->len += total;
    buffer->data[buffer->len] = '\0';

    return size * nmemb;
}

bool fetchNodeMetrics(
    Node node,
    char *out,
    size_t out_size
) {
    char url[128];

    // IPv6 addresses need brackets in a URL
    if(strchr(node.ip, ':') != NULL) {
        snprintf(url, sizeof(url), "http://[%s]:%" PRIu16 "/api/metrics", node.ip, node.port);
    } else {
        snprintf(url, sizeof(url), "http://%s:%" PRIu16 "/api/metrics", node.ip, node.port);
    }

    FetchBuffer buffer = {.data = {0}, .len = 0};

    CURL *curl = curl_easy_init();
    if(curl == NULL) return false;

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, fetchCB);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &buffer);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, REMOTE_TIMEOUT_SECONDS);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "pulse-hub");

    if(node.username[0] != '\0') {
        curl_easy_setopt(curl, CURLOPT_USERNAME, node.username);
        curl_easy_setopt(curl, CURLOPT_PASSWORD, node.password);
        curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_BASIC);
    }

    CURLcode rc = curl_easy_perform(curl);
    curl_easy_cleanup(curl);

    if(rc != CURLE_OK) return false;

    snprintf(out, out_size, "%s", buffer.data);
    return true;
}

// reads a numeric field that follows the given prefix, e.g. "\"cpu\":{\"idle\":"
uint64_t jsonU64(
    const char *json,
    const char *prefix
) {
    const char *pos = strstr(json, prefix);
    if(pos == NULL) return 0;

    return strtoull(pos + strlen(prefix), NULL, 10);
}

// reads a numeric "key": that appears after the given anchor, e.g.
// anchor "\"memory\":{" and key "\"total\":"
uint64_t jsonU64After(
    const char *json,
    const char *anchor,
    const char *key
) {
    const char *pos = strstr(json, anchor);
    if(pos == NULL) return 0;

    pos = strstr(pos, key);
    if(pos == NULL) return 0;

    return strtoull(pos + strlen(key), NULL, 10);
}

float jsonFloat(
    const char *json,
    const char *prefix
) {
    const char *pos = strstr(json, prefix);
    if(pos == NULL) return 0.0f;

    return strtof(pos + strlen(prefix), NULL);
}

void jsonHostname(
    const char *json,
    char *out,
    size_t out_size
) {
    snprintf(out, out_size, "?");

    const char *pos = strstr(json, "\"hostname\":\"");
    if(pos == NULL) return;
    pos += strlen("\"hostname\":\"");

    const char *end = strchr(pos, '"');
    if(end == NULL) return;

    size_t len = (size_t)(end - pos);
    if(len >= out_size) len = out_size - 1;

    memcpy(out, pos, len);
    out[len] = '\0';
}

bool printNodeStatus(
    Node node,
    uint64_t *prev_idle,
    uint64_t *prev_total
) {
    char json[REMOTE_FETCH_BUFFER] = {0};
    if(!fetchNodeMetrics(node, json, sizeof(json))) {
        printf("[%s:%" PRIu16 "] offline\n", node.ip, node.port);
        *prev_idle = 0;
        *prev_total = 0;
        return false;
    }

    uint64_t idle = jsonU64(json, "\"cpu\":{\"idle\":");
    uint64_t total = jsonU64After(json, "\"cpu\":{", "\"total\":");
    uint64_t mem_available = jsonU64(json, "\"memory\":{\"available\":");
    uint64_t mem_total = jsonU64After(json, "\"memory\":{", "\"total\":");
    float load1 = jsonFloat(json, "\"load\":{\"load1\":");

    char hostname[256];
    jsonHostname(json, hostname, sizeof(hostname));

    printf("[%s:%" PRIu16 "] %s  ", node.ip, node.port, hostname);

    // cpu usage needs a previous sample to compute a delta
    if(*prev_total != 0 && total > *prev_total) {
        float cpu = (1.0f - ((float)(idle - *prev_idle) / (float)(total - *prev_total))) * 100.0f;
        if(cpu < 0.0f) cpu = 0.0f;
        if(cpu > 100.0f) cpu = 100.0f;
        printf("cpu %5.1f%%  ", (double)cpu);
    } else {
        printf("cpu   --    ");
    }

    *prev_idle = idle;
    *prev_total = total;

    float mem_used = mem_total > 0
        ? (100.0f * (float)(mem_total - mem_available) / (float)mem_total)
        : 0.0f;

    printf("ram %5.1f%%  load %.2f\n", (double)mem_used, (double)load1);

    return true;
}

void remoteUsage(void) {
    printf("Usage:\n");
    printf("  pulse remote                        watch all saved hub nodes\n");
    printf("  pulse remote <ip>                   watch a single node without saving it\n");
    printf("  pulse remote --add <ip>             save a node to the hub\n");
    printf("  pulse remote --remove <ip>          remove a saved node from the hub\n");
    printf("  pulse remote --list                 list saved nodes\n");
    printf("\n");
    printf("The hub connects over ssh with the saved credentials and starts pulse\n");
    printf("on the node when its API is not running yet.\n");
    printf("\n");
    printf("Options: --port <api-port> --ssh-port <port> --username <user>\n");
    printf("         --password <pass> --sleep <seconds>\n");
}

void remote(CWArgs cwargs, CWInfo cwinfo) {
    _log(
        cwinfo,
        L_INFO,
        "Running remote() -> command remote"
    );

    Hub hub = createHub();

    if(cwargs.hub_list) {
        loadHub(&hub, cwinfo);

        if(hub.current_node_count == 0) {
            printf("No nodes saved. Add one with: pulse remote --add <ip>\n");
        } else {
            for(uint16_t i = 0; i < hub.current_node_count; i++) {
                Node node = hub.nodes[i];

                if(node.username[0] != '\0') {
                    printf("[%" PRIu16 "] %s:%" PRIu16 "  ssh: %s@:%" PRIu16 "\n", node.id, node.ip, node.port, node.username, node.ssh_port);
                } else {
                    printf("[%" PRIu16 "] %s:%" PRIu16 "\n", node.id, node.ip, node.port);
                }
            }
        }

        return;
    }

    if(cwargs.hub_add) {
        if(cwargs.host[0] == '\0' || !validIp(cwargs.host)) {
            remoteUsage();
            return;
        }

        loadHub(&hub, cwinfo);

        if(findNode(&hub, cwargs.host) != NULL) {
            printf("Node %s is already saved.\n", cwargs.host);
            return;
        }

        if(!appendNode(&hub, cwargs.host, cwargs.port, cwargs.ssh_port, cwargs.username, cwargs.password)) {
            printf("Failed to add node %s.\n", cwargs.host);
            return;
        }

        saveHub(&hub, cwinfo);

        printf("Node %s:%" PRIu16 " saved to the hub (ssh port %" PRIu16 ").\n", cwargs.host, cwargs.port, cwargs.ssh_port);
        return;
    }

    if(cwargs.hub_remove) {
        if(cwargs.host[0] == '\0') {
            remoteUsage();
            return;
        }

        loadHub(&hub, cwinfo);

        Node *node = findNode(&hub, cwargs.host);
        if(node == NULL) {
            printf("Node %s is not saved.\n", cwargs.host);
            return;
        }

        removeNode(&hub, node->id);
        saveHub(&hub, cwinfo);

        printf("Node %s removed from the hub.\n", cwargs.host);
        return;
    }

    // watch mode
    if(cwargs.host[0] != '\0') {
        // ad-hoc single node, not saved to the hub
        if(!validIp(cwargs.host)) {
            printf("Invalid IP address: %s\n", cwargs.host);
            return;
        }

        if(!appendNode(&hub, cwargs.host, cwargs.port, cwargs.ssh_port, cwargs.username, cwargs.password)) {
            printf("Failed to watch %s.\n", cwargs.host);
            return;
        }
    } else {
        loadHub(&hub, cwinfo);

        if(hub.current_node_count == 0) {
            printf("No nodes saved. Add one with: pulse remote --add <ip>\n");
            return;
        }
    }

    printf("Pulse hub - polling %" PRIu16 " node(s). Ctrl+C to stop.\n", hub.current_node_count);
    printf("Nodes whose API is down get pulse started over ssh when credentials are saved.\n");

    uint64_t prev_idle[HUB_MAX_NODES] = {0};
    uint64_t prev_total[HUB_MAX_NODES] = {0};
    uint16_t failures[HUB_MAX_NODES] = {0};

    while(true) {
        for(uint16_t i = 0; i < hub.current_node_count; i++) {
            Node node = hub.nodes[i];

            if(printNodeStatus(node, &prev_idle[i], &prev_total[i])) {
                failures[i] = 0;
                continue;
            }

            failures[i]++;

            // try to bring the node up over ssh: first failure, then
            // every REMOTE_BOOTSTRAP_INTERVAL consecutive failures
            if(nodeHasSshCredentials(node) && (failures[i] == 1 || failures[i] % REMOTE_BOOTSTRAP_INTERVAL == 0)) {
                printf("[%s:%" PRIu16 "] starting pulse over ssh (%s@:%" PRIu16 ")...\n",
                    node.ip, node.port, node.username, node.ssh_port);
                startRemotePulse(node);
            }
        }

        sleep((unsigned int)(cwargs.sleep < 1.0f ? 1.0f : cwargs.sleep));
    }
}
