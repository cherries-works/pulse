#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <inttypes.h>
#include <arpa/inet.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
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
    if(node.auth == HUB_AUTH_NONE || node.username[0] == '\0') return false;
    if(node.auth == HUB_AUTH_KEY) return true;
    return node.password[0] != '\0';
}

// looks for a binary in PATH without spawning a shell
static bool commandExists(const char *name) {
    const char *path = getenv("PATH");
    if(path == NULL) return false;

    char buffer[BUFFER_ONE_KB];
    while(*path != '\0') {
        const char *end = strchr(path, ':');
        size_t len = end == NULL ? strlen(path) : (size_t)(end - path);

        if(len + strlen(name) + 2 < sizeof(buffer)) {
            if(len == 0) {
                snprintf(buffer, sizeof(buffer), "./%s", name);
            } else {
                memcpy(buffer, path, len);
                snprintf(buffer + len, sizeof(buffer) - len, "/%s", name);
            }
            if(access(buffer, X_OK) == 0) return true;
        }

        if(end == NULL) break;
        path = end + 1;
    }

    return false;
}

static int sshRun(Node node, const char *command, bool quiet) {
    char ssh_port_str[8];
    snprintf(ssh_port_str, sizeof(ssh_port_str), "%" PRIu16, node.ssh_port);

    char target[HUB_CREDENTIAL_LENGTH + HUB_IP_LENGTH + 2];
    snprintf(target, sizeof(target), "%s@%s", node.username, node.ip);

    char key_opt[BUFFER_ONE_KB / 4];
    key_opt[0] = '\0';

    if(node.auth == HUB_AUTH_NONE) {
        fprintf(stderr, "[%s:%" PRIu16 "] no credentials saved, "
            "add the node with --username and --password or --key\n",
            node.ip, node.port);
        return -1;
    }

    bool via_password = node.auth == HUB_AUTH_PASSWORD;

    // password auth needs sshpass, which is not always installed
    if(via_password && !commandExists("sshpass")) {
        fprintf(stderr, "[%s:%" PRIu16 "] password auth needs sshpass, "
            "install it or use --key instead\n", node.ip, node.port);
        return -1;
    }

    if(node.auth == HUB_AUTH_KEY && node.key_path[0] != '\0') {
        snprintf(key_opt, sizeof(key_opt), "-i%s", node.key_path);
    }

    const char *argv[16];
    size_t argn = 0;

    if(via_password) {
        argv[argn++] = "sshpass";
        argv[argn++] = "-e";
    }

    argv[argn++] = "ssh";
    if(key_opt[0] != '\0') argv[argn++] = key_opt;

    argv[argn++] = "-o";
    argv[argn++] = "StrictHostKeyChecking=accept-new";
    argv[argn++] = "-o";
    argv[argn++] = "ConnectTimeout=5";

    // key auth must never sit waiting for a passphrase prompt
    if(!via_password) {
        argv[argn++] = "-o";
        argv[argn++] = "BatchMode=yes";
    }

    argv[argn++] = "-p";
    argv[argn++] = ssh_port_str;
    argv[argn++] = target;
    argv[argn++] = command;
    argv[argn] = NULL;

    pid_t pid = fork();
    if(pid == 0) {
        if(via_password) setenv("SSHPASS", node.password, 1);

        if(quiet) {
            int devnull = open("/dev/null", O_WRONLY);
            if(devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
        }

        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }

    if(pid < 0) return -1;

    int status = 0;
    if(waitpid(pid, &status, 0) < 0) return -1;
    if(!WIFEXITED(status)) return -1;

    return WEXITSTATUS(status);
}

// ssh into the node and start pulse there, so the hub has something to poll.
// installs pulse first when the node does not have it yet.
static void startRemotePulse(Node node, char *note, size_t note_size) {
    char port_str[8];
    snprintf(port_str, sizeof(port_str), "%" PRIu16, node.port);

    snprintf(note, note_size, "not answering, checking over ssh");

    // ssh gives us a non-login shell whose PATH often lacks ~/.local/bin,
    // where the installer drops pulse, so look there as well
    int probe = sshRun(
        node,
        "command -v pulse >/dev/null 2>&1 "
        "|| [ -x \"$HOME/.local/bin/pulse\" ]",
        true);

    if(probe == 127 || probe == -1) {
        snprintf(note, note_size, "could not run ssh");
        return;
    }

    if(probe != 0) {
        snprintf(note, note_size, "pulse not found, installing over ssh");

        int install = sshRun(
            node,
            "curl -fsSL https://cherries.works/install/pulse.sh | sh",
            true);

        if(install != 0) {
            snprintf(note, note_size, "installing pulse failed (ssh exit %d)",
                install);
            return;
        }
    } else {
        snprintf(note, note_size, "pulse found, starting it over ssh");
    }

    // resolve pulse to an absolute path in the same non-login shell, then
    // start it; nohup plus a detached stdin keeps it alive after the ssh
    // session closes, and the check afterwards proves it actually came up
    size_t command_size = BUFFER_ONE_KB / 2;
    char command[command_size];
    
    // big command, but basically checking whether or not pulse exists
    // exporting it into the variable pulse_bin (and/or setting the ~/.local/bin/pulse)
    // to the session PATH.
    // nohup-ing and executing pulse monitor ...
    // into /dev/nul, and then sleeping for 2s (to wait till its done running)
    // then curling the latest metrics.
    snprintf(
        command,
        command_size,
        "pulse_bin=$(command -v pulse 2>/dev/null "
        "|| echo \"$HOME/.local/bin/pulse\") "
        "&& [ -x \"$pulse_bin\" ] "
        "&& nohup \"$pulse_bin\" monitor --web --headless --port %s "
        "</dev/null >/dev/null 2>&1 & "
        "sleep 2; "
        "curl -fsS -o /dev/null \"http://127.0.0.1:%s/api/metrics\"",
        port_str,
        port_str);

    int started = sshRun(node, command, false);
    if(started != 0) {
        snprintf(note, note_size,
            "pulse did not answer on port %s (ssh exit %d)",
            port_str, started);
        return;
    }

    snprintf(note, note_size, "pulse started over ssh");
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

    if(node.auth == HUB_AUTH_PASSWORD && node.username[0] != '\0') {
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

typedef struct {
    char hostname[256];
    float cpu;
    float ram;
    float load;
    bool online;
    char note[64]; // status hint, e.g. bootstrap progress
} HubRow;

bool sampleNodeStatus(
    Node node,
    HubRow *row,
    uint64_t *prev_idle,
    uint64_t *prev_total
) {
    char json[REMOTE_FETCH_BUFFER] = {0};
    if(!fetchNodeMetrics(node, json, sizeof(json))) {
        row->online = false;
        row->cpu = -1.0f;
        row->ram = -1.0f;
        row->load = 0.0f;
        *prev_idle = 0;
        *prev_total = 0;
        return false;
    }

    uint64_t idle = jsonU64(json, "\"cpu\":{\"idle\":");
    uint64_t total = jsonU64After(json, "\"cpu\":{", "\"total\":");
    uint64_t mem_available = jsonU64(json, "\"memory\":{\"available\":");
    uint64_t mem_total = jsonU64After(json, "\"memory\":{", "\"total\":");
    float load1 = jsonFloat(json, "\"load\":{\"load1\":");

    jsonHostname(json, row->hostname, sizeof(row->hostname));
    row->online = true;
    row->load = load1;

    // cpu usage needs a previous sample to compute a delta
    if(*prev_total != 0 && total > *prev_total) {
        float cpu = (1.0f - ((float)(idle - *prev_idle) / (float)(total - *prev_total))) * 100.0f;
        if(cpu < 0.0f) cpu = 0.0f;
        if(cpu > 100.0f) cpu = 100.0f;
        row->cpu = cpu;
    } else {
        row->cpu = -1.0f;
    }

    *prev_idle = idle;
    *prev_total = total;

    row->ram = mem_total > 0
        ? (100.0f * (float)(mem_total - mem_available) / (float)mem_total)
        : 0.0f;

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
    printf("         --password <pass> --key <private-key> --sleep <seconds>\n");
    printf("\n");
    printf("Auth: --password uses sshpass, --key uses an ssh private key and is the\n");
    printf("safer choice. The password is stored in plain text in hub.toml (0600).\n");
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

        if(!appendNode(&hub, cwargs.host, cwargs.port, cwargs.ssh_port, HUB_AUTH_PASSWORD, cwargs.username, cwargs.password, cwargs.key_path)) {
            printf("Failed to add node %s.\n", cwargs.host);
            return;
        }

        const char *hub_auth = hubAuthName(hub.nodes[hub.current_node_count - 1].auth);
        printf("Auth: %s\n", hub_auth);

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

    if(cwargs.host[0] != '\0') {
        if(!validIp(cwargs.host)) {
            printf("Invalid IP address: %s\n", cwargs.host);
            return;
        }

        if(!appendNode(&hub, cwargs.host, cwargs.port, cwargs.ssh_port, HUB_AUTH_PASSWORD, cwargs.username, cwargs.password, cwargs.key_path)) {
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

    uint64_t prev_idle[HUB_MAX_NODES] = {0};
    uint64_t prev_total[HUB_MAX_NODES] = {0};
    uint16_t failures[HUB_MAX_NODES] = {0};
    HubRow rows[HUB_MAX_NODES];

    memset(rows, 0, sizeof(rows));

    bool interactive = isatty(STDOUT_FILENO) != 0;

    while(true) {
        for(uint16_t i = 0; i < hub.current_node_count; i++) {
            Node node = hub.nodes[i];

            if(sampleNodeStatus(node, &rows[i], &prev_idle[i], &prev_total[i])) {
                failures[i] = 0;
                rows[i].note[0] = '\0';
                continue;
            }

            failures[i]++;

            // try to bring the node up over ssh: first failure, then
            // every REMOTE_BOOTSTRAP_INTERVAL consecutive failures
            if(nodeHasSshCredentials(node) && (failures[i] == 1 || failures[i] % REMOTE_BOOTSTRAP_INTERVAL == 0)) {
                snprintf(rows[i].note, sizeof(rows[i].note),
                    "starting pulse over ssh (%s auth)...", hubAuthName(node.auth));
                startRemotePulse(node, rows[i].note, sizeof(rows[i].note));
            } else if(!nodeHasSshCredentials(node)) {
                snprintf(rows[i].note, sizeof(rows[i].note),
                    "offline, no ssh credentials saved");
            } else {
                snprintf(rows[i].note, sizeof(rows[i].note),
                    "offline, retrying in %" PRIu16 "s", (uint16_t)REMOTE_BOOTSTRAP_INTERVAL);
            }
        }

        if(interactive) {
            float refresh = cwargs.sleep < 1.0f ? 1.0f : cwargs.sleep;

            clear();
            printf("%s%sCherries Pulse (Hub)%s ────── %" PRIu16 " Nodes(s) ────── Refresh: %s%.0fs%s ──────\n",
                BOLD, RED, RESET,
                hub.current_node_count,
                BOLD, (double)refresh, RESET);
            printf(" %-4s %-21s %-20s %-20s %-20s %-10s%s\n",
                "#", "Node", "Host", "CPU", "RAM", "Load", "Status");
            
            // bad habit of magic numbers, should probably fix that later
            for(uint8_t i = 0; i < 110; i++) printf("─");
            printf("\n");

            for(uint16_t i = 0; i < hub.current_node_count; i++) {
                Node node = hub.nodes[i];
                HubRow *row = &rows[i];
                char addr[HUB_IP_LENGTH + 8];

                snprintf(addr, sizeof(addr), "%s:%" PRIu16, node.ip, node.port);

                printf("  %s%-3" PRIu16 "%s %-21s %-15s ",
                    DIM, (uint16_t)(i + 1), RESET,
                    addr,
                    row->online ? row->hostname : "-");

                if(row->online) {
                    if(row->cpu >= 0.0f) {
                    printf("%s%s%s%2.1f%% %s%-10s",
                        RESET, BOLD, getColor(row->cpu), (double)row->cpu, getBars(row->cpu), RESET);
                    } else {
                        printf("%s%-20s%s ", DIM, "--", RESET);
                    }

                    printf("%s%s%s%2.1f%% %s%-10s ",
                        RESET, BOLD, getColor(row->ram), (double)row->ram, getBars(row->ram), RESET);

                    printf("%8.2f  ", (double)row->load);
                    printf("%8s%sonline%s", BOLD, GREEN, RESET);
                } else {
                    printf("%s%-20s %-20s %6s%s  ", DIM, "--", "--", "--", RESET);
                    printf("%s%s%s%s", BOLD, YELLOW,
                        row->note[0] != '\0' ? row->note : "offline", RESET);
                }

                printf("\n");
            }
        } else {
            for(uint16_t i = 0; i < hub.current_node_count; i++) {
                Node node = hub.nodes[i];
                HubRow *row = &rows[i];

                if(row->online && row->cpu >= 0.0f) {
                    printf("[%s:%" PRIu16 "] %s cpu %5.1f%% ram %5.1f%% load %.2f\n",
                        node.ip, node.port, row->hostname,
                        (double)row->cpu, (double)row->ram, (double)row->load);
                } else if(row->online) {
                    printf("[%s:%" PRIu16 "] %s cpu   --    ram %5.1f%% load %.2f\n",
                        node.ip, node.port, row->hostname,
                        (double)row->ram, (double)row->load);
                } else {
                    printf("[%s:%" PRIu16 "] %s\n",
                        node.ip, node.port,
                        row->note[0] != '\0' ? row->note : "offline");
                }
            }
        }

        fflush(stdout);
        sleep((unsigned int)(cwargs.sleep));
    }
}
