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

void process(CWArgs cwargs, CWInfo cwinfo) {
    _log(
        cwinfo,
        L_INFO,
        "Running process() -> command process"
    );

    Process process = {
        .cpu = 0,
        .pid = 0,
        .ram = 0,
        .name = ""
    };

    if(cwargs.pid != -1) {
        int p = getProcess(cwinfo, &process, cwargs.pid);
        if(p == -1) return;
    } else {
        pid_t _pid = getPidByName(cwargs.name);
        if(_pid == -1) {
            _log(cwinfo, L_ERROR, "Invalid, or no name passed.");

            printf("Invalid, or no name passed.\n--name (name)\n\n");
            return;
        }

        int p = getProcess(cwinfo, &process, _pid);
        if(p == -1) return;
    }

    // second sample one second apart so CPU usage is a delta,
    // not the cumulative counter since boot.
    size_t stat_buffer_size = BUFFER_ONE_KB * 6;
    char stat_buffer[stat_buffer_size];

    readFile(PROC_STAT_FILE, stat_buffer_size, stat_buffer);
    Cpu cpu1 = getCpu(stat_buffer_size, stat_buffer);
    Process prev_process = process;

    sleep(1);

    readFile(PROC_STAT_FILE, stat_buffer_size, stat_buffer);
    Cpu cpu2 = getCpu(stat_buffer_size, stat_buffer);

    int p = getProcess(cwinfo, &process, process.pid);
    if(p == -1) return;

    process.cpu_usage = parseProcessCPUUsage(process, prev_process, cpu2, cpu1);

    if(cwargs.json) {
        char name[sizeof(process.name) * 6];
        escapeJson(process.name, name, sizeof(name));

        printf(
            "{"
            "\"timestamp\":%" PRIu64 ","
            "\"pid\":%d,"
            "\"parent_pid\":%d,"
            "\"name\":\"%s\","
            "\"status\":\"%s\","
            "\"threads\":%" PRIu64 ","
            "\"uptime\":%" PRIu64 ","
            "\"ram\":%" PRIu64 ","
            "\"cpu\":%" PRIu64 ","
            "\"cpu_usage\":%.2f,"
            "\"ram_usage\":%.2f"
            "}\n",
            time(NULL),
            process.pid,
            process.parent_pid,
            name,
            statuses[process.status],
            process.threads,
            process.uptime,
            process.ram,
            process.cpu,
            process.cpu_usage,
            process.ram_usage
        );
        return;
    }

    printf("%s%sCherries Pulse%s ───────────────────────────────────────────────────────────┐\n", BOLD, RED, RESET);
    printf("┌── PROCESS (%-6d) ─────────────────────────────────────────────────────┐\n", process.pid);
    printProcess(process);
    printf("└─────────────────────────────────────────────────────────────────────────┘\n");
    printProcessExtra(process);
    printf("───────────────────────────────────────────────────────────────────────────\n");
}
