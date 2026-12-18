#include <string.h>
#include <stdio.h>

#include <sys/mman.h>
#include <sys/types.h>

#include <unistd.h>
#include <inttypes.h>

#include "parse.h"
#include "render.h"
#include "utils.h"
#include "http.h"
#include "daemon.h"
#include "log.h"
#include "app.h"
#include "setup.h"
#include "args.h"

void top(CWArgs cwargs, CWInfo cwinfo) {
    _log(
        cwinfo,
        L_INFO,
        "Running top() -> command top"
    );

    // two samples one second apart so per-process CPU usage is a delta,
    // not the cumulative counter since boot.
    System system = getSystem(cwinfo, cwargs);
    if(cwargs.sort == CPU) sortProcessesByCpuUsage(&system);

    if(cwargs.json) {
        char top_json[BUFFER_ONE_KB * 32];
        size_t top_json_len = 0;

        top_json_len += (size_t)snprintf(top_json + top_json_len, sizeof(top_json) - top_json_len,
            "{"
            "\"timestamp\":%" PRIu64 ","
            "\"processes\":[",
            time(NULL)
        );

        for(uint8_t i = 0; i < cwargs.processes_count; i++) {
            if(i != 0) {
                top_json_len += (size_t)snprintf(top_json + top_json_len, sizeof(top_json) - top_json_len, ",");
            }

            char name[sizeof(system.processes[i].name) * 6];
            escapeJson(system.processes[i].name, name, sizeof(name));

            top_json_len += (size_t)snprintf(top_json + top_json_len, sizeof(top_json) - top_json_len,
                "{\"pid\":%d,\"ram\":%" PRIu64 ",\"cpu\":%" PRIu64 ",\"cpu_usage\":%.2f,\"ram_usage\":%.2f,\"name\":\"%s\"}",
                system.processes[i].pid,
                system.processes[i].ram,
                system.processes[i].cpu,
                system.processes[i].cpu_usage,
                system.processes[i].ram_usage,
                name
            );
        }

        top_json_len += (size_t)snprintf(top_json + top_json_len, sizeof(top_json) - top_json_len, "]}");

        printf("%s\n", top_json);
        return;
    }

    printf("%s%sCherries Pulse%s ───────────────────────────────────────────────────────────┐\n", BOLD, RED, RESET);
    printf("┌── PROCESSES ────────────────────────────────────────────────────────────┐\n");
    for(uint8_t i = 0; i < cwargs.processes_count; i++) {
        Process process = system.processes[i];
        printProcess(process);
    }
    printf("└─────────────────────────────────────────────────────────────────────────┘\n");
}
