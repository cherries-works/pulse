#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <fcntl.h>

#include "utils.h"
#include "parse.h"
#include "log.h"
#include "args.h"

#define PREV_PROCS_CAP 1024

typedef struct {
    pid_t pid;
    uint64_t cpu;
} PrevProc;

static PrevProc prev_procs[PREV_PROCS_CAP];
static uint16_t prev_procs_used = 0;
static uint16_t prev_procs_next = 0;
static uint64_t prev_cpu_total = 0;
static bool have_prev_cpu_total = false;

uint16_t getProcesses(
    CWInfo cwinfo,
    CWArgs cwargs,
    Process *processes,
    size_t processes_size
) {
    size_t processes_buffer_size = BUFFER_ONE_KB * 8;
    char processes_buffer[processes_buffer_size];
    
    struct dirent *proc_entry;
    DIR *proc_dir = opendir(PROC_DIR);

    if(proc_dir == NULL) {
        _log(cwinfo, L_ERROR, "Cherries Pulse Error :: Reading /proc failed.");
        return 0;
    }

    uint16_t process_count = 0;

    size_t proc_file_name_size = 32;
    char proc_file_name[proc_file_name_size];

    size_t proc_name_size = 64;
    char proc_name[proc_name_size];

    // system-wide usage delta since the previous scan, the denominator
    // for every processes current CPU usage.
    size_t stat_buffer_size = BUFFER_ONE_KB * 6;
    char stat_buffer[stat_buffer_size];
    readFile(PROC_STAT_FILE, stat_buffer_size, stat_buffer);
    Cpu cpu_total = getCpu(stat_buffer_size, stat_buffer);

    uint64_t total_delta = 0;
    if (have_prev_cpu_total && cpu_total.total > prev_cpu_total) {
        total_delta = cpu_total.total - prev_cpu_total;
    }
    prev_cpu_total = cpu_total.total;
    have_prev_cpu_total = true;

    while((proc_entry = readdir(proc_dir)) != NULL) {
        pid_t proc_pid = 0;
        uint64_t proc_ram = 0;
        uint64_t proc_cpu = 0;
        char *proc_entry_name = proc_entry->d_name;

        pid_t pid = (pid_t)atoi(proc_entry_name);
        if(pid == 0) continue;
        process_count++;
        proc_pid = pid;

        snprintf(
            proc_file_name,
            proc_file_name_size,
            "/proc/%d/status",
            pid
        );

        char *cursor = processes_buffer;
        readFile(proc_file_name, processes_buffer_size, processes_buffer);
        proc_ram = parseMemoryKey(processes_buffer, "VmRSS");

        snprintf(
            proc_file_name,
            proc_file_name_size,
            "/proc/%d/stat",
            pid
        );
        readFile(proc_file_name, processes_buffer_size, processes_buffer);
        cursor = processes_buffer;

        char *close_bracket = strchr(cursor, ')');
        if(!close_bracket) continue;
        // skip ')' and the space before the state field.
        cursor = close_bracket + 2;

        // from the state field, utime is the 12th token (field 14).
        for(uint8_t i = 0; i < 11; i++) {
            char *next = strchr(cursor, ' ');
            if(!next) break;
            cursor = next + 1;
        }

        char *utime = strchr(cursor, ' ');
        if(!utime) continue;
        *utime = '\0';
        proc_cpu += strtoull(cursor, NULL, 10);

        cursor = utime + 1;
        char *stime = strchr(cursor, ' ');
        if(!stime) continue;
        *stime = '\0';
        proc_cpu += strtoull(cursor, NULL, 10);

        // current CPU usage from the delta against the previous scan.
        float proc_cpu_usage = 0.0f;
        if (total_delta > 0) {
            for (uint16_t k = 0; k < prev_procs_used; k++) {
                if (prev_procs[k].pid != pid) continue;

                if (proc_cpu >= prev_procs[k].cpu) {
                    proc_cpu_usage = ((float)(proc_cpu - prev_procs[k].cpu)
                        / (float)total_delta) * 100.0f;
                    if (proc_cpu_usage > 100.0f) proc_cpu_usage = 100.0f;
                }
                break;
            }
        }

        bool found_prev = false;
        for (uint16_t k = 0; k < prev_procs_used; k++) {
            if (prev_procs[k].pid == pid) {
                prev_procs[k].cpu = proc_cpu;
                found_prev = true;
                break;
            }
        }

        if (!found_prev) {
            if (prev_procs_used < PREV_PROCS_CAP) {
                prev_procs[prev_procs_used].pid = pid;
                prev_procs[prev_procs_used].cpu = proc_cpu;
                prev_procs_used++;
            } else {
                prev_procs[prev_procs_next].pid = pid;
                prev_procs[prev_procs_next].cpu = proc_cpu;
                prev_procs_next = (uint16_t)((prev_procs_next + 1) % PREV_PROCS_CAP);
            }
        }

        snprintf(
            proc_file_name,
            proc_file_name_size,
            "/proc/%d/comm",
            pid
        );

        size_t name_size = readFile(proc_file_name, proc_name_size, proc_name);
        // the names wrap 16 characters total whilst printing.
        size_t max_name_size = 16;
        if(name_size >= max_name_size) {
            // -4 because of ... and \0 (4 bytes)
            for(size_t i = max_name_size - 4; i < max_name_size; i++) {
                proc_name[i] = '.';
            }
            proc_name[max_name_size - 1] = '\0';
        } else {
            proc_name[name_size - 1] = '\0';
        }

        // with deltas available, CPU sort ranks by current usage;
        // before the second scan there is no delta, so fall back to
        // the cumulative counters.
        bool usage_ordering = cwargs.sort == CPU && total_delta > 0;
        float proc_sort_value;
        if (usage_ordering) proc_sort_value = proc_cpu_usage;
        else if (cwargs.sort == CPU) proc_sort_value = (float)proc_cpu;
        else proc_sort_value = (float)proc_ram;

        for(uint8_t i = 0; i < processes_size; i++) {
            float current_value;
            if (usage_ordering) current_value = processes[i].cpu_usage;
            else if (cwargs.sort == CPU) current_value = (float)processes[i].cpu;
            else current_value = (float)processes[i].ram;

            if(current_value < proc_sort_value) {
                for(size_t j = processes_size - 1; j > i; j--) {
                    processes[j] = processes[j - 1];
                }

                processes[i].pid = proc_pid;
                processes[i].cpu = proc_cpu;
                processes[i].cpu_usage = proc_cpu_usage;
                processes[i].ram = proc_ram;
                strcpy(processes[i].name, proc_name);
                break;
            } else {
                continue;
            }
        }
    }

    closedir(proc_dir);
    return process_count;
}

int getProcess(
    CWInfo cwinfo,
    Process *p,
    pid_t pid
) {
    if(pid == 0) {
        _log(cwinfo, L_ERROR, "Invalid, or no pid passed.");

        printf("Invalid, or no pid passed.\n--pid (pid)\n\n");
        return -1;
    }

    size_t processes_buffer_size = BUFFER_ONE_KB * 8;
    char processes_buffer[processes_buffer_size];
    
    enum {
        keys_until_status = 3,
        keys_until_parent_pid = 4,
        keys_until_utime = 14,
        keys_until_stime = 15,
        keys_until_threads = 20,
        keys_until_uptime = 22
    };

    const size_t proc_file_name_size = 32;
    char proc_file_name[proc_file_name_size];
    
    const size_t proc_name_size = 64;
    char proc_name[proc_name_size];

    pid_t proc_pid = 0;
    pid_t proc_parent_pid = 0;
    
    uint64_t proc_uptime = 0;
    uint64_t proc_threads = 0;
    uint64_t proc_ram = 0;
    uint64_t proc_cpu = 0;
    proc_pid = pid;

    snprintf(
        proc_file_name,
        proc_file_name_size,
        "/proc/%d/status",
        proc_pid
    );

    char *cursor = processes_buffer;
    readFile(proc_file_name, processes_buffer_size, processes_buffer);
    proc_ram = parseMemoryKey(processes_buffer, "VmRSS");

    snprintf(
        proc_file_name,
        proc_file_name_size,
        "/proc/%d/stat",
        proc_pid
    );

    if (readFile(proc_file_name, processes_buffer_size, processes_buffer) == 0) {
        printf("Error: process with pid \"%d\" was not found.\n", (int)proc_pid);
        return -1;
    }
    cursor = processes_buffer;

    char *close_bracket = strchr(cursor, ')');
    if(!close_bracket) {
        printf("NO CLOSE BRACKET FOR PROCESS\n");
        return -1;
    }

    // skip ) and space.
    cursor = close_bracket + 2;

    for(int i = 2; i < 32; i++) {
        char *next = strchr(cursor, ' ');
        if(!next) break;
        *next = '\0';

        switch ((i + 1)) {
            case keys_until_status: {
                switch (*cursor) {
                    case 'R': p->status = S_RUNNING; break;
                    case 'S': p->status = S_SLEEPING; break;
                    case 'D': p->status = S_DISK_SLEEP; break;
                    case 'Z': p->status = S_ZOMBIE; break;
                    case 'T': p->status = S_STOPPED; break;
                    default:  p->status = S_UNKNOWN; break;
                }
                break;
            }
            case keys_until_parent_pid: {
                proc_parent_pid = atoi(cursor);
                break;
            }
            case keys_until_utime: {
                proc_cpu += strtoull(cursor, NULL, 10);
                break;
            }
            case keys_until_stime: {
                proc_cpu += strtoull(cursor, NULL, 10);
                break;
            }
            case keys_until_threads: {
                proc_threads = strtoull(cursor, NULL, 10);
                break;
            }
            case keys_until_uptime: {
                proc_uptime = strtoull(cursor, NULL, 10);
                break;
            }
            default: break;
        }

        cursor = next + 1;
    }

    snprintf(
        proc_file_name,
        proc_file_name_size,
        "/proc/%d/comm",
        proc_pid
    );

    size_t name_size = readFile(proc_file_name, proc_name_size, proc_name);
    // the names wrap 16 characters total whilst printing.
    size_t max_name_size = 16;
    if(name_size >= max_name_size) {
        // -4 because of ... and \0 (4 bytes)
        for(size_t i = max_name_size - 4; i < max_name_size; i++) {
            proc_name[i] = '.';
        }
        proc_name[max_name_size - 1] = '\0';
    } else {
        proc_name[name_size - 1] = '\0';
    }

    p->pid = proc_pid;
    p->parent_pid = proc_parent_pid;

    p->cpu = proc_cpu;
    p->ram = proc_ram;
    p->uptime = proc_uptime;
    p->threads = proc_threads;
    strcpy(p->name, proc_name);
        
    return 0;
}

pid_t getPidByName(char *name) {
    DIR *proc = opendir("/proc");
    if(!proc) return -1;

    struct dirent *entry;
    char comm_file[32];
    char comm[64];

    while((entry = readdir(proc)) != NULL) {
        // only numeric entries are pids
        char beginning = entry->d_name[0];
        if(beginning < '0' || beginning > '9') continue;

        pid_t pid = (pid_t)atoi(entry->d_name);
        snprintf(comm_file, sizeof(comm_file), "/proc/%d/comm", pid);

        size_t n = readFile(comm_file, sizeof(comm), comm);
        if(n <= 0) continue;

        comm[n - 1] = '\0';
        if(strcmp(comm, name) == 0) {
            closedir(proc);
            return (pid_t)atoi(entry->d_name);
        }
    }

    closedir(proc);
    return -1;
}
