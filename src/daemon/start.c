#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <pthread.h>
#include <time.h>

#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <dirent.h>

#include "utils.h"
#include "daemon.h"
#include "log.h"
#include "setup.h"
#include "args.h"

void setupDaemon(pid_t pid, CWInfo cwinfo) {
    _log(cwinfo, L_INFO, "Preparing Daemon.");

    char path_dir[BUFFER_ONE_KB / 2];
    snprintf(path_dir, BUFFER_ONE_KB / 2, "%s/state", cwinfo.pulse);
    mkdir(path_dir, 0755);

    char daemon_path[BUFFER_ONE_KB];
    snprintf(daemon_path, BUFFER_ONE_KB, "%s/daemon.%d", path_dir, pid);

    FILE *f = fopen(daemon_path, "a");
    fclose(f);

    size_t time_buffer_size = BUFFER_ONE_KB / 8;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    size_t history_path_size = BUFFER_ONE_KB;
    char history_path[history_path_size];
    
    snprintf(history_path, history_path_size, "%s/history/%s", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);

    snprintf(history_path, history_path_size, "%s/archived/%s", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);
    

    snprintf(history_path, history_path_size, "%s/history/%s/system", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);

    snprintf(history_path, history_path_size, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);

    snprintf(history_path, history_path_size, "%s/archived/%s/system", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);

    snprintf(history_path, history_path_size, "%s/archived/%s/metric", cwinfo.pulse, time_buffer);
    mkdir(history_path, 0755);

    shm_unlink(CHERRIES_PULSE_SHM);
    int shm_fd = shm_open(CHERRIES_PULSE_SHM, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (shm_fd == -1) {
        _log(cwinfo, L_ERROR, "Opening SHM failed.");
        return;
    }

    if (ftruncate(shm_fd, sizeof(CWData)) == -1) {
        _log(cwinfo, L_ERROR, "Truncating SHM failed.");
        return;
    }

    CWData *shmp;
    shmp = mmap(NULL, sizeof(*shmp), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
    if (shmp == MAP_FAILED) {
        _log(cwinfo, L_ERROR, "MMAPing SHM failed.");
        return;
    }

    _log(cwinfo, L_INFO, "(Done) Preparing Daemon.");
}

// check if there is already daemon running
pid_t checkDaemon(CWInfo cwinfo) {
    _log(cwinfo, L_INFO, "Checking for Daemon.");

    char path_dir[BUFFER_ONE_KB / 2];
    snprintf(path_dir, BUFFER_ONE_KB / 2, "%s/state", cwinfo.pulse);
    mkdir(path_dir, 0755);

    char file_path[BUFFER_ONE_KB];

    DIR *dir = opendir(path_dir);
    struct dirent *entry;
    while((entry = readdir(dir)) != NULL) {
        char *name = entry->d_name;
        if(strcmp(name, ".") == 0) continue;
        if(strcmp(name, "..") == 0) continue;
        snprintf(file_path, BUFFER_ONE_KB, "%s/%s", path_dir, name);
        
        char *d = strchr(name, '.');
        if(d == NULL) continue;
        *d = '\0';

        if(strcmp(name, "daemon") != 0) continue;
        name = d + 1;
        int pid = atoi(name);

        _log(cwinfo, L_INFO, "(Done) Checking for Daemon [exists].");
        closedir(dir);
        return pid;
    }

    _log(cwinfo, L_INFO, "(Done) Checking for Daemon.");

    closedir(dir);
    return -1;
}

pid_t startDaemon(CWArgs cwargs, CWConfig cwconfig, CWInfo cwinfo) {
    _log(
        cwinfo,
        L_INFO,
        "Starting Daemon"
    );

    pid_t pid = checkDaemon(cwinfo);
    if(pid > 0) {
        _log(cwinfo, L_INFO, "Attached to previous Daemon");
        sem_t *ready_sem = sem_open(CHERRIES_PULSE_READY_SEM, 0);
        if (ready_sem == SEM_FAILED) {
            _log(cwinfo, L_ERROR, "Failed to open ready semaphore");
            exit(EXIT_FAILURE);
        }
        sem_post(ready_sem);
        sem_close(ready_sem);
        _log(
            cwinfo,
            L_INFO,
            "(Done) Starting Daemon"
        );
        return pid;
    }

    pid = fork();
    if (pid == 0) {
        setupDaemon(getpid(), cwinfo);

        sem_t *ready_sem = sem_open(CHERRIES_PULSE_READY_SEM, 0);
        if (ready_sem == SEM_FAILED) {
            _log(cwinfo, L_ERROR, "Failed to open ready semaphore");
            exit(EXIT_FAILURE);
        }
        sem_post(ready_sem);
        sem_close(ready_sem);

        int shm_fd = shm_open(CHERRIES_PULSE_SHM, O_RDWR, 0);
        if(shm_fd == -1) {
            _log(
                cwinfo,
                L_ERROR,
                "SHM open failed"
            );
            exit(EXIT_FAILURE);
        }

        CWData *shmp;
        shmp = mmap(NULL, sizeof(*shmp), PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0);
        if (shmp == MAP_FAILED) {
            _log(
                cwinfo,
                L_ERROR,
                "Mapping object failed"
            );
            exit(EXIT_FAILURE);
        }

        System system_snapshot = getSystem(cwinfo, cwargs);
        System prev_system_snapshot = system_snapshot;

        Metrics metrics = getMetrics(prev_system_snapshot, system_snapshot);
        if(cwargs.sort == CPU) sortProcessesByCpuUsage(&system_snapshot);

        shmp->metrics = metrics;
        shmp->system = system_snapshot;

        memcpy(&shmp->metrics, &metrics, sizeof(Metrics));
        memcpy(&shmp->system, &system_snapshot, sizeof(System));

        pthread_mutexattr_t attr;
        pthread_mutexattr_init(&attr);
        pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED); // cross-process mutex
        pthread_mutex_init(&shmp->lock, &attr);
        pthread_mutexattr_destroy(&attr);


        struct timespec req = {
            .tv_sec = (time_t)cwargs.sleep,
            .tv_nsec = (long)((cwargs.sleep - (time_t)cwargs.sleep) * 1000000000L)
        };

        uint16_t repetition = 0;
        uint16_t archiving = 0;
        uint16_t deletion = 0;
        while(true) {
            if (repetition * cwargs.sleep > cwargs.history_snapshot_interval) {
                writeHistoryM(metrics, cwinfo);
                writeHistoryS(system_snapshot, cwinfo);

                if (archiving * cwargs.sleep > ARCHIVE_INTERVAL) {
                    archiveHistory(cwinfo);
                }

                if (deletion * cwargs.sleep > DELETION_INTERVAL) {
                    deleteHistoryArchives(cwinfo);
                }

                repetition = 0;
            }

            repetition++;
            archiving++;
            deletion++;

            prev_system_snapshot = system_snapshot;
            system_snapshot = getSystem(cwinfo, cwargs);
            metrics = getMetrics(prev_system_snapshot, system_snapshot);
            if(cwargs.sort == CPU) sortProcessesByCpuUsage(&system_snapshot);

            pthread_mutex_lock(&shmp->lock);
            shmp->metrics = metrics;
            shmp->system = system_snapshot;
            pthread_mutex_unlock(&shmp->lock);

            checkAlerts(cwinfo, &metrics, &cwargs, &cwconfig);
            // sleep(cwargs.sleep);
            nanosleep(&req, NULL);
        }

        shm_unlink(CHERRIES_PULSE_SHM);
    }

    _log(
        cwinfo,
        L_INFO,
        "(Done) Starting Daemon"
    );

    return pid;
}
