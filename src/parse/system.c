#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "utils.h"
#include "parse.h"
#include "log.h"
#include "args.h"

System getSystem(
    CWInfo cwinfo,
    CWArgs cwargs
) {
    size_t stat_buffer_size = BUFFER_ONE_KB * 6;
    char stat_buffer[stat_buffer_size];
    readFile(PROC_STAT_FILE, stat_buffer_size, stat_buffer);
    Cpu cpu = getCpu(stat_buffer_size, stat_buffer);

    size_t mem_buffer_size = BUFFER_ONE_KB * 2;
    char mem_buffer[mem_buffer_size];
    readFile(PROC_MEM_FILE, mem_buffer_size, mem_buffer);
    Memory memory = getMemory(mem_buffer_size, mem_buffer);

    size_t disk_buffer_size = BUFFER_ONE_KB * 2;
    char disk_buffer[disk_buffer_size];
    readFile(PROC_DISK_FILE, disk_buffer_size, disk_buffer);
    Disk disk = getDisk(disk_buffer_size, disk_buffer);

    size_t load_buffer_size = BUFFER_ONE_KB;
    char load_buffer[load_buffer_size];
    readFile(PROC_LOAD_FILE, load_buffer_size, load_buffer);
    Load load = getLoad(load_buffer_size, load_buffer);

    size_t network_buffer_size = BUFFER_ONE_KB * 8;
    char network_buffer[network_buffer_size];
    readFile(PROC_NET_FILE, network_buffer_size, network_buffer);
    Network network = getNetwork(network_buffer_size, network_buffer);

    size_t uptime_buffer_size = BUFFER_ONE_KB * 2;
    char uptime_buffer[uptime_buffer_size];
    readFile(PROC_UPTIME_FILE, uptime_buffer_size, uptime_buffer);
    uint64_t uptime = parseUptime(uptime_buffer_size, uptime_buffer);

    uint16_t temp = parseTemp();

    System system = { 
        .cpu = cpu, 
        .memory = memory, 
        .disk = disk,
        
        .load = load,
        .network = network,
        
        .processes = {},
        .processes_count = cwargs.processes_count,

        .containers = {},
        .containers_count = cwargs.containers_count,

        .uptime = uptime,
        .temp = temp
    };

    system.process_count = getProcesses(cwinfo, cwargs, system.processes, cwargs.processes_count);
    system.container_count = getContainers(cwinfo, cwargs, system.containers, cwargs.containers_count);

    return system;
}


float parseProcessRAMUsage(Process process2, Process process1, Memory ram2, Memory ram1) {
    if (ram2.total <= ram1.total) return 0.0f;
    if (process2.cpu < process1.cpu) return 0.0f;

    float usage = ((float)(process2.cpu - process1.cpu) / (float)(ram2.total - ram1.total))
        * 100.0f;

    if (usage > 100.0f) usage = 100.0f;
    if (usage < 0.0f) usage = 0.0f;

    return usage;
}

float parseProcessCPUUsage(Process process2, Process process1, Cpu cpu2, Cpu cpu1) {
    if (cpu2.total <= cpu1.total) return 0.0f;
    if (process2.cpu < process1.cpu) return 0.0f;

    float usage = ((float)(process2.cpu - process1.cpu) / (float)(cpu2.total - cpu1.total)) * 100.0f;

    if (usage > 100.0f) usage = 100.0f;
    if (usage < 0.0f) usage = 0.0f;

    return usage;
}

void sortProcessesByCpuUsage(System *system) {
    for (uint16_t i = 1; i < system->processes_count; i++) {
        Process key = system->processes[i];
        uint16_t j = i - 1;
        while (system->processes[j].cpu_usage < key.cpu_usage) {
            system->processes[j + 1] = system->processes[j];
            if(j == 0) break;
            j--;
        }
        system->processes[j + 1] = key;
    }

    for (uint16_t i = 1; i < system->containers_count; i++) {
        Container key = system->containers[i];
        uint16_t j = i - 1;
        while (system->containers[j].process.cpu_usage < key.process.cpu_usage) {
            system->containers[j + 1] = system->containers[j];
            if(j == 0) break;
            j--;
        }
        system->containers[j + 1] = key;
    }
}

Metrics getMetrics(System system2, System system1) {
    float cpuUsage = parseCpuUsage(system1.cpu, system2.cpu);

    float memoryTotalFloat = (float)system1.memory.total / 1024.0f / 1024.0f;
    float memoryAvailableFloat = (float)system1.memory.available / 1024.0f / 1024.0f;
    float ramUsage = 100 - (memoryAvailableFloat / memoryTotalFloat) * 100;

    float diskTotalFloat = (float)system1.disk.total / 1024.0f / 1024.0f / 1024.0f;
    float diskAvailableFloat = (float)system1.disk.available / 1024.0f / 1024.0f / 1024.0f;
    float diskUsage = 100 - (diskAvailableFloat / diskTotalFloat) * 100;

    NetworkAverage networkUsage = parseNetworkUsage(system1.network, system2.network);
    IoAverage ioUsage = parseIoUsage(system1.disk, system2.disk);

    for (uint16_t i = 0; i < system1.processes_count; i++) {
        Process *process = &system1.processes[i];
        process->ram_usage = 0.0f;
        if (process->pid == 0) continue;

        // cpu_usage is already computed by getProcesses against its
        // full pid table; only overwrite it when this process also
        // existed in the previous top-N snapshot.
        for (uint16_t j = 0; j < system2.processes_count; j++) {
            if (system2.processes[j].pid != process->pid) continue;

            process->cpu_usage = parseProcessCPUUsage(
                *process,
                system2.processes[j],
                system1.cpu,
                system2.cpu
            );
            process->ram_usage = parseProcessRAMUsage(
                *process,
                system2.processes[j],
                system1.memory,
                system2.memory
            );
            break;
        }
    }

    for (uint16_t i = 0; i < system1.containers_count; i++) {
        Process *process = &system1.containers[i].process;
        process->cpu_usage = 0.0f;
        if (process->pid == 0) continue;

        for (uint16_t j = 0; j < system2.containers_count; j++) {
            if (system2.containers[j].process.pid != process->pid) continue;

            process->cpu_usage = parseProcessCPUUsage(
                *process,
                system2.containers[j].process,
                system1.cpu,
                system2.cpu
            );
            break;
        }
    }

    Metrics metrics = {
        .cpuUsage = cpuUsage,
        .ramUsage = ramUsage,
        .diskUsage = diskUsage,
        .rx = networkUsage.rx, // / 1024.0f,
        .tx = networkUsage.tx, // / 1024.0f,
        .read = (ioUsage.r * 512.0f) / 1024.0f,
        .write = (ioUsage.w * 512.0f) / 1024.0f
    };

    return metrics;
}
