#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <fcntl.h>

#include "utils.h"
#include "log.h"
#include "setup.h"
#include "args.h"

const char *commands[] = {
    "MONITOR",
    "TOP",
    "INFO",
    "STOP",
    "HELP",
    "PROCESS",
    "PRUNE",
    "CONFIG",
    "SNAPSHOT",
    "VERSION",
    "UPGRADE",
    "REMOTE",
};

CWArgs parseArgs(CWInfo cwinfo, int argc, char* argv[]) {
    _log(
        cwinfo,
        L_INFO,
        "Parsing CLI arguments"
    );

    CWArgs p = {
        .web = false,
        .headless = false,

        .json = false,

        .hash = false,
        .current = false,
        .command = MONITOR,
        .sort = RAM,
        .no_color = false,
        .display = {
            .io = true,
            .load = true,
            .network = true,
            .processes = true,
            .resources = true,
            .containers = true
        },

        .sleep = 1,
        .style = 1,
        .history_snapshot_interval = 2,

        .port = 8383,
        .ssh_port = 22,
        .processes_count = 3,
        .containers_count = 3,
        
        .pid = -1,
        .name = "",
        .host = "",
        .username = "",
        .password = "",
        .key_path = "",

        .prune = ALL,
        .keep = 0,
        .until = "3000-00-00"
    };

    if(argc > 1) {
        char *arg = argv[1];
        if(!startsWith(arg, strlen(arg), "--", 2) && !startsWith(arg, strlen(arg), "-", 1)) {
            if(strcmp(arg, "monitor") == 0) p.command = MONITOR;
            else if(strcmp(arg, "info") == 0) p.command = INFO;
            else if(strcmp(arg, "help") == 0) p.command = HELP;
            else if(strcmp(arg, "top") == 0) p.command = TOP;
            else if(strcmp(arg, "stop") == 0) p.command = STOP;
            else if(strcmp(arg, "process") == 0) p.command = PROCESS;
            else if(strcmp(arg, "prune") == 0) p.command = PRUNE;
            else if(strcmp(arg, "config") == 0) p.command = CONFIG;
            else if(strcmp(arg, "snapshot") == 0) p.command = SNAPSHOT;
            else if(strcmp(arg, "version") == 0) p.command = VERSION;
            else if(strcmp(arg, "watch") == 0) p.command = WATCH;
            else if(strcmp(arg, "remote") == 0) p.command = REMOTE;
            else if(strcmp(arg, "upgrade") == 0) p.command = UPGRADE;
            else {
                printf("Invalid command.\n");
                return p;
            }
        }
    }

    char log_buffer[BUFFER_ONE_KB / 4];
    snprintf(log_buffer, BUFFER_ONE_KB / 4, "Running command %s", commands[p.command]);
    _log(
        cwinfo,
        L_INFO,
        log_buffer
    );

    for(int i = 0; i < argc; i++) {
        char* arg = argv[i];

        if(strcmp(arg, "--sleep") == 0) {
            if(i == argc - 1) continue;
            float sleep = (float)atof(argv[i + 1]);
            if(sleep <= 0.0 || sleep > 60.0) continue;
            p.sleep = sleep;
        }

        if(strcmp(arg, "--history-snapshot-interval") == 0) {
            if(i == argc - 1) continue;
            float history_snapshot_interval = (float)atof(argv[i + 1]);
            if(history_snapshot_interval <= 0.0 || history_snapshot_interval > 3600.0) continue;
            p.history_snapshot_interval = history_snapshot_interval;
        }

        if(strcmp(arg, "--style") == 0) {
            if(i == argc - 1) continue;
            uint8_t style = (uint8_t)atoi(argv[i + 1]);
            if(style <= 0 || style > 3) continue;
            p.style = style;
        }

        if(strcmp(arg, "--keep") == 0) {
            if(i == argc - 1) continue;
            uint8_t keep = (uint8_t)atoi(argv[i + 1]);
            if(keep <= 0 || keep > 200) continue;
            p.keep = keep;
        }

        if(strcmp(arg, "--until") == 0) {
            if(i == argc - 1) continue;
            strcpy(p.until, argv[i + 1]);
        }

        if(strcmp(arg, "--add") == 0) {
            if(i == argc - 1) continue;
            p.hub_add = true;
            snprintf(p.host, sizeof(p.host), "%s", argv[i + 1]);
        }

        if(strcmp(arg, "--remove") == 0) {
            if(i == argc - 1) continue;
            p.hub_remove = true;
            snprintf(p.host, sizeof(p.host), "%s", argv[i + 1]);
        }

        if(strcmp(arg, "--list") == 0) {
            p.hub_list = true;
        }

        if(strcmp(arg, "--username") == 0) {
            if(i == argc - 1) continue;
            snprintf(p.username, sizeof(p.username), "%s", argv[i + 1]);
        }

        if(strcmp(arg, "--password") == 0) {
            if(i == argc - 1) continue;
            snprintf(p.password, sizeof(p.password), "%s", argv[i + 1]);
        }

        if(strcmp(arg, "--key") == 0) {
            if(i == argc - 1) continue;
            snprintf(p.key_path, sizeof(p.key_path), "%s", argv[i + 1]);
        }

        if(strcmp(arg, "--name") == 0) {
            if(i == argc - 1) continue;
            strcpy(p.name, argv[i + 1]);
        }

        if(strcmp(arg, "--hide") == 0) {
            if(i == argc - 1) continue;
            char *hiding = argv[i + 1];
            
            char *split = strchr(hiding, ',');
            while(split != NULL) {
                *split = '\0';
    
                if(strcmp(hiding, "resources") == 0) {
                    p.display.resources = false;
                } else if(strcmp(hiding, "load") == 0) {
                    p.display.load = false;
                } else if(strcmp(hiding, "network") == 0) {
                    p.display.network = false;
                } else if(strcmp(hiding, "io") == 0) {
                    p.display.io = false;
                } else if(strcmp(hiding, "processes") == 0) {
                    p.display.processes = false;
                }

                hiding = split + 1;
                split = strchr(hiding, ',');
            }

            if(strcmp(hiding, "resources") == 0) {
                p.display.resources = false;
            } else if(strcmp(hiding, "load") == 0) {
                p.display.load = false;
            } else if(strcmp(hiding, "network") == 0) {
                p.display.network = false;
            } else if(strcmp(hiding, "io") == 0) {
                p.display.io = false;
            } else if(strcmp(hiding, "processes") == 0) {
                p.display.processes = false;
            }
        }

        if(strcmp(arg, "--prune") == 0) {
            if(i == argc - 1) continue;
            if(strcmp("history", argv[i + 1]) == 0) {
                p.prune = HISTORY;
            } else if(strcmp("logs", argv[i + 1]) == 0) {
                p.prune = LOGS;
            }
        }

        if(strcmp(arg, "--processes") == 0) {
            if(i == argc - 1) continue;
            uint8_t processes = (uint8_t)atoi(argv[i + 1]);
            if(p.command == MONITOR) {
                if(processes <= 0 || processes > 10) continue;
            } else if(p.command == TOP) {
                if(processes <= 0 || processes > 100) continue;
            }
            p.processes_count = processes;
        }

        if(strcmp(arg, "--containers") == 0) {
            if(i == argc - 1) continue;
            uint8_t containers = (uint8_t)atoi(argv[i + 1]);
            if(p.command == MONITOR) {
                if(containers <= 0 || containers > 10) continue;
            } else if(p.command == TOP) {
                if(containers <= 0 || containers > 100) continue;
            }
            p.containers_count = containers;
        }

        if(strcmp(arg, "--pid") == 0) {
            if(i == argc - 1) continue;
            pid_t pid = (pid_t)atoi(argv[i + 1]);
            p.pid = pid;
        }

        if(strcmp(arg, "--sort") == 0) {
            if(i == argc - 1) continue;
            if(strcmp("cpu", argv[i + 1]) == 0) {
                p.sort = CPU;
            }
        }

        if(strcmp(arg, "--port") == 0) {
            if(i == argc - 1) continue;
            int port = atoi(argv[i + 1]);

            if(p.command == MONITOR) {
                if (port < 1024) port = 1024;
                else if (port > UINT16_MAX) port = UINT16_MAX;
                p.web = 1;
            }

            if(port < 1 || port > UINT16_MAX) continue;
            p.port = (uint16_t)port;
        }

        if(strcmp(arg, "--ssh-port") == 0) {
            if(i == argc - 1) continue;
            int ssh_port = atoi(argv[i + 1]);
            if(ssh_port < 1 || ssh_port > UINT16_MAX) continue;
            p.ssh_port = (uint16_t)ssh_port;
        }

        if(strcmp(arg, "--json") == 0) {
            p.json = true;
        }

        if(strcmp(arg, "--hash") == 0) {
            p.hash = true;
        }

        if(strcmp(arg, "--web") == 0) {
            p.web = true;
        }
     
        if(strcmp(arg, "--headless") == 0) {
            p.headless = true;
        }

        if(strcmp(arg, "--reset") == 0) {
            p.reset = true;
        }
        
        if(strcmp(arg, "--current") == 0){
            p.current = true;
        }

        if(strcmp(arg, "--no-color") == 0 || strcmp(arg, "-nc") == 0) {
            p.no_color = true;
        }
    }

    if(p.command == MONITOR) {
        if(p.headless) {
            _log(
                cwinfo,
                L_INFO,
                "Running headless mode."
            );
        }
        if(p.web) {
            _log(
                cwinfo,
                L_INFO,
                "Running website."
            );
        }
    } else if(p.command == REMOTE) {
        if(argc > 2 && !startsWith(argv[2], strlen(argv[2]), "-", 1)) {
            snprintf(p.host, sizeof(p.host), "%s", argv[2]);
        }
    }

    return p;
}
