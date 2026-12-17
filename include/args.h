#ifndef ARGS_H
#define ARGS_H

#include <stdint.h>

#include "setup.h"
#include "hub.h"


typedef enum {
    CPU,
    RAM
} Sort;

typedef enum {
    LOGS,
    HISTORY,
    ALL
} Prune;

typedef enum {
    MONITOR,
    TOP,
    INFO,
    STOP,
    HELP,
    PROCESS,
    PRUNE,
    CONFIG,
    SNAPSHOT,
    VERSION,
    WATCH,
    REMOTE,
    UPGRADE,
} Command;

typedef struct {
    bool resources;
    bool load;
    bool network;
    bool io;
    bool processes;
    bool containers;
} Display;

typedef struct {
    Command command;
   
    Display display; // for the MONITOR command

    bool web; // for the MONITOR command
    bool headless; // for the MONITOR command
    
    bool json; // for the INFO / SNAPSHOT / TOP / PROCESS / PRUNE / CONFIG / VERSION command
    
    bool reset; // for the CONFIG command
    
    bool hash; // for the VERSION command
    
    bool current; // for the CONFIG command

    bool hub_add; // for the REMOTE command
    bool hub_remove; // for the REMOTE command
    bool hub_list; // for the REMOTE command

    bool no_color; // for MONITOR / INFO / HELP / SNAPSHOT / TOP / PROCESS / WATCH command 

    Sort sort; // for the MONITOR / TOP command

    uint8_t style; // for the MONITOR command (1/2/3)

    uint8_t processes_count; // for the MONITOR / TOP command
    uint8_t containers_count; // for the MONITOR / TOP command

    uint16_t port; // for the MONITOR command
    uint16_t ssh_port; // for the REMOTE command (node's sshd port)
    float sleep; // for the MONITOR command
    float history_snapshot_interval; // for the MONITOR command
 
    pid_t pid; // for the PROCESS / WATCH command
    char host[64]; // for the REMOTE command
    char username[HUB_CREDENTIAL_LENGTH]; // for the REMOTE command
    char password[HUB_CREDENTIAL_LENGTH]; // for the REMOTE command
    char key_path[HUB_CREDENTIAL_LENGTH]; // for the REMOTE command, ssh key auth
    char name[256]; // for the PROCESS / WATCH command

    Prune prune; // for the PRUNE command
    uint8_t keep; // for the PRUNE command
    char until[64]; // for the PRUNE command
} CWArgs;

extern CWArgs parseArgs(CWInfo cwinfo, int argc, char* argv[]);

#endif