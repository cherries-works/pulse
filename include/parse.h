#ifndef PARSE_H
#define PARSE_H

#include <netinet/in.h>
#include <fcntl.h>

#include "utils.h"
#include "os.h"
#include "args.h"

typedef struct {
    uint64_t idle;
    uint64_t total;
    uint64_t processes;
} Cpu;

typedef struct {
    uint64_t total;
    uint64_t available;
} Memory;

typedef struct {
    uint64_t total;
    uint64_t available;
    uint64_t read;
    uint64_t write;
} Disk;

typedef struct {
    float r;
    float w;
} IoAverage;

typedef struct {
    float load1;
    float load5;
    float load15;
} Load;

typedef struct {
    uint64_t rx;
    uint64_t tx;
} Network;

typedef struct {
    float rx;
    float tx;
} NetworkAverage;

typedef enum {
    S_RUNNING,
    S_SLEEPING,
    S_ZOMBIE,
    S_STOPPED,
    S_DISK_SLEEP,
    S_UNKNOWN
} Status;

typedef struct {
    pid_t pid;
    pid_t parent_pid;

    uint64_t uptime;
    uint64_t ram;
    uint64_t cpu;
    uint64_t threads;
    
    Status status;

    float ram_usage;
    float cpu_usage;

    char name[64];
} Process;

typedef struct {
    char release[256];
    char machine[256];
    char sysname[256];
} Kernel;

typedef struct {
    char name[256];
    OsType type;
} OS;


typedef struct {
    char ipv4[INET_ADDRSTRLEN];
    char ipv6[INET6_ADDRSTRLEN];
} IP;

typedef struct {
    char hostname[256];
    char cpu_model[256];
    char desktop[256];
    char session[256];
    uint8_t cores;

    OS os;
    Kernel kernel;
    IP ip;
} Info;

typedef enum {
    R_DOCKER,
    R_PODMAN,
    R_SYSTEMD,
    R_K8S,
    R_LXC,
    R_OTHER
} Runtime;

typedef struct {
    bool root;
    Process process;
    Runtime runtime;
} Container;

#define MAX_PROCESSES 100
#define MAX_CONTAINERS 10

typedef struct {
    Cpu cpu;
    Memory memory;
    Disk disk;
    
    Load load;
    Network network;

    Process processes[MAX_PROCESSES];
    uint16_t processes_count;

    Container containers[MAX_CONTAINERS];
    uint16_t containers_count;


    uint16_t process_count;
    uint16_t container_count;

    uint64_t uptime;
    uint16_t temp;
} System;

typedef struct {
    float cpuUsage;
    float ramUsage;
    float diskUsage;
    float rx;
    float tx;
    float read;
    float write;
} Metrics;


extern NetworkAverage parseNetworkUsage(Network snapshot2, Network snapshot1);
extern IoAverage parseIoUsage(Disk snapshot2, Disk snapshot1);

extern Cpu getCpu(size_t size, char *buffer);
extern Memory getMemory(size_t size, char *buffer);
extern Network getNetwork(size_t size, char *buffer);
extern Load getLoad(size_t size, char *buffer);
extern Disk getDisk(size_t size, char *buffer);
extern System getSystem(CWInfo cwinfo, CWArgs args);
extern Metrics getMetrics(System system2, System system1);
extern Info getInfo();
extern IP parseIp(char *hostname);

extern uint64_t parseMemoryKey(char *buffer, char *target_key);
extern uint64_t parseUptime(size_t size, char *buffer);
extern uint16_t parseTemp();
extern uint16_t getProcesses(CWInfo cwinfo, CWArgs args, Process *processes, size_t processes_size);
extern uint16_t getContainers(CWInfo cwinfo, CWArgs cwargs, Container *containers, size_t containers_size);
extern int getProcess(CWInfo cwinfo, Process *process, pid_t pid);

extern float parseCpuUsage(Cpu snapshot2, Cpu snapshot1);
extern float parseProcessCPUUsage(Process process2, Process process1, Cpu cpu2, Cpu cpu1);
extern float parseProcessRAMUsage(Process process2, Process process1, Memory ram2, Memory ram1);
extern void sortProcessesByCpuUsage(System *system);
extern pid_t getPidByName(char *name);

#endif
