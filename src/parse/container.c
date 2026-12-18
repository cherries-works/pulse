#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>

#include "utils.h"
#include "parse.h"
#include "log.h"
#include "args.h"

char *NORMAL_PREFIX = "0::/";
char *DOCKER_PREFIX = "system.slice";
char *SYSTEMD_PREFIX = "user.slice";
char *LXC_PREFIX = "lxc.payload";
char *K8S_PREFIX = "kubepods.slice";
char *PODMAN_PREFIX = "machine.slice";

uint16_t getContainers(
    CWInfo cwinfo,
    CWArgs cwargs,

    Container *containers,
    size_t containers_size
) {
    size_t processes_buffer_size = BUFFER_ONE_KB * 8;
    char _processes_buffer[processes_buffer_size];
    char *processes_buffer = _processes_buffer;

    struct dirent *proc_entry;
    DIR *proc_dir = opendir(PROC_DIR);

    if(proc_dir == NULL) {
        _log(cwinfo, L_ERROR, "Cherries Pulse Error :: Reading /proc failed (getContainers).");
        return 0;
    }

    uint8_t keys_until_utime = 14;
    uint16_t container_count = 0;
    
    size_t proc_file_name_size = 32;
    char proc_file_name[proc_file_name_size];

    size_t proc_name_size = 64;
    char proc_name[proc_name_size];
    while((proc_entry = readdir(proc_dir)) != NULL) {
        Container container = {
            .root = false,
            .runtime = R_OTHER
        };

        pid_t proc_pid = 0;
        uint64_t proc_ram = 0;
        uint64_t proc_cpu = 0;
        char *proc_entry_name = proc_entry->d_name;

        pid_t pid = (pid_t)atoi(proc_entry_name);
        if(pid == 0) continue;
        proc_pid = pid;

        snprintf(
            proc_file_name,
            proc_file_name_size,
            "/proc/%d/cgroup",
            pid
        );

        char *cursor = processes_buffer;
        readFile(proc_file_name, processes_buffer_size, processes_buffer);

        char *newline = strchr(processes_buffer, '\n');
        if(newline == NULL) continue;
        *newline = '\0';
        if(strcmp(processes_buffer, NORMAL_PREFIX) == 0) continue;

        char *slash = strchr(processes_buffer, '/');
        if(slash == NULL) continue;
        *slash = '\0';
        processes_buffer = slash + 1;
        
        slash = strchr(processes_buffer, '/');
        if(slash == NULL) continue;
        *slash = '\0';

        if(strcmp(processes_buffer, SYSTEMD_PREFIX) == 0) {
            processes_buffer = slash + 1;
            container.root = true;

            if(strstr(processes_buffer, ".scope")) {
                if(strstr(processes_buffer, "docker-")) container.runtime = R_DOCKER;
                else if(strstr(processes_buffer, "kubepods-")) container.runtime = R_K8S;
                else if(strstr(processes_buffer, "libpod-")) container.runtime = R_PODMAN;
                else if(strstr(processes_buffer, "lxc.payload")) container.runtime = R_LXC;
            }
        } else if(strcmp(processes_buffer, LXC_PREFIX) == 0) {
            processes_buffer = slash + 1;
            container.runtime = R_LXC;
        } else if(strcmp(processes_buffer, PODMAN_PREFIX) == 0) {
            processes_buffer = slash + 1;
            if(strstr(processes_buffer, ".scope")) {
                container.runtime = R_PODMAN;
            }
        } else if(strcmp(processes_buffer, DOCKER_PREFIX) == 0) {
            processes_buffer = slash + 1;
            if(strstr(processes_buffer, ".scope")) {
                container.runtime = R_DOCKER;
            }
        } else if(strcmp(processes_buffer, K8S_PREFIX) == 0) {
            processes_buffer = slash + 1;
            container.runtime = R_K8S;
        }

        if(container.runtime == R_OTHER) continue;
        container_count++;

        snprintf(
            proc_file_name,
            proc_file_name_size,
            "/proc/%d/status",
            pid
        );

        cursor = processes_buffer;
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

        for(uint8_t i = 0; i < keys_until_utime; i++) {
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

        for(uint8_t i = 0; i < containers_size; i++) {
            bool t = containers[i].process.ram < proc_ram;
            if(cwargs.sort == CPU) t = containers[i].process.cpu < proc_cpu;

            if(t) {
                for(size_t j = containers_size - 1; j > i; j--) {
                    containers[j] = containers[j - 1];
                }

                containers[i].root = container.root;
                containers[i].runtime = container.runtime;

                containers[i].process.pid = proc_pid;
                containers[i].process.cpu = proc_cpu;
                containers[i].process.ram = proc_ram;
                strcpy(containers[i].process.name, proc_name);
                break;
            } else {
                continue;
            }
        }
    }

    closedir(proc_dir);
    return container_count;
}
