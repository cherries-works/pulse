#include <stdio.h>
#include <time.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <inttypes.h>

#include "http.h"
#include "daemon.h"
#include "log.h"
#include "parse.h"
#include "args.h"
#include "utils.h"

#define STATIC_ROUTE(fnName, filePath) \
void fnName(int socket, char *response, size_t response_size, CWInfo cwinfo, CWData *cwdata, CWArgs cwargs) { \
    routeStatic(socket, filePath, response, response_size); \
}

#define JSON_ROUTE(fnName, body) \
void fnName(int socket, char *response, size_t response_size, CWInfo cwinfo, CWData *cwdata, CWArgs cwargs) body

STATIC_ROUTE(indexHtml, "./src/app/static/index.html");
STATIC_ROUTE(indexStyle, "./src/app/static/css/style.css");
STATIC_ROUTE(indexStyle2, "./src/app/static/css/style2.css");
STATIC_ROUTE(indexStyle3, "./src/app/static/css/style3.css");
STATIC_ROUTE(indexMediaQuery, "./src/app/static/css/media.css");
STATIC_ROUTE(indexMainCss, "./src/app/static/css/main.css");
STATIC_ROUTE(indexJs, "./src/app/static/js/script.js");
STATIC_ROUTE(indexCwCharts, "./src/app/static/js/cw.charts.js");
STATIC_ROUTE(indexFavicon, "./src/app/static/assets/favicon.png");

JSON_ROUTE(APIStyle, {
    char json[BUFFER_ONE_KB * 32];
    size_t json_len = 0;

    json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"style\":%d,"
        "\"timestamp\":%" PRIu64
        "}",
        cwargs.style,
        time(NULL)
    );

    routeJSON(
        socket,
        response,
        response_size,

        json
    );
});

JSON_ROUTE(APIMetrics, {
    System snapshot;
    readDaemonS(cwinfo, cwdata, &snapshot);

    Info info = getInfo();

    char json[BUFFER_ONE_KB * 32];
    size_t json_len = 0;

    json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"cpu\":{\"idle\":%" PRIu64 ",\"total\":%" PRIu64 ",\"processes\":%" PRIu64 "},"
        "\"ip\":{\"ipv4\":\"%s\",\"ipv6\":\"%s\"},"
        "\"process_count\":%u,"
        "\"disk\":{\"available\":%" PRIu64 ",\"total\":%" PRIu64 ",\"reads\":%" PRIu64 ",\"writes\":%" PRIu64 "},"
        "\"memory\":{\"available\":%" PRIu64 ",\"total\":%" PRIu64 "},"
        "\"network\":{\"rx\":%" PRIu64 ",\"tx\":%" PRIu64 "},"
        "\"load\":{\"load1\":%.2f,\"load5\":%.2f,\"load15\":%.2f},"
        "\"hostname\":\"%s\","
        "\"processes\":[",
        time(NULL),

        snapshot.cpu.idle,
        snapshot.cpu.total,
        snapshot.cpu.processes,

        info.ip.ipv4,
        info.ip.ipv6,

        snapshot.process_count,

        snapshot.disk.available,
        snapshot.disk.total,
        snapshot.disk.read,
        snapshot.disk.write,

        snapshot.memory.available,
        snapshot.memory.total,

        snapshot.network.rx,
        snapshot.network.tx,

        snapshot.load.load1,
        snapshot.load.load5,
        snapshot.load.load15,

        info.hostname
    );

    for (uint16_t i = 0; i < snapshot.processes_count; i++) {
        if (i != 0) {
            json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len, ",");
        }

        char name[sizeof(snapshot.processes[i].name) * 6];
        escapeJson(snapshot.processes[i].name, name, sizeof(name));

        json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
            "{\"pid\":%d,\"ram\":%" PRIu64 ",\"cpu\":%" PRIu64 ",\"cpu_usage\":%.2f,\"ram_usage\":%.2f,\"name\":\"%s\"}",
            snapshot.processes[i].pid,
            snapshot.processes[i].ram,
            snapshot.processes[i].cpu,
            snapshot.processes[i].cpu_usage,
            snapshot.processes[i].ram_usage,
            name
        );
    }

    json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
        "],"
        "\"containers\":["
    );

    for (uint16_t i = 0; i < snapshot.containers_count; i++) {
        if (i != 0) {
            json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len, ",");
        }

        char name[sizeof(snapshot.containers[i].process.name) * 6];
        escapeJson(snapshot.containers[i].process.name, name, sizeof(name));

        json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
            "{\"is_root\":%d,\"runtime\":%d,\"pid\":%d,\"ram\":%" PRIu64 ",\"cpu\":%" PRIu64 ",\"cpu_usage\":%.2f,\"ram_usage\":%.2f,\"name\":\"%s\"}",
            snapshot.containers[i].root,
            snapshot.containers[i].runtime,

            snapshot.containers[i].process.pid,
            snapshot.containers[i].process.ram,
            snapshot.containers[i].process.cpu,
            snapshot.containers[i].process.cpu_usage,
            snapshot.containers[i].process.ram_usage,
            name
        );
    }

    json_len += (size_t)snprintf(json + json_len, sizeof(json) - json_len,
        "],"
        "\"uptime\":%" PRIu64 ","
        "\"temp\":%d"
        "}",
        snapshot.uptime,
        snapshot.temp
    );

    routeJSON(
        socket,
        response,
        response_size,

        json
    );
});

JSON_ROUTE(APIHistoryCPU, {
    size_t path_size = BUFFER_ONE_KB;
    char path[path_size];

    size_t time_buffer_size = BUFFER_ONE_KB;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    int _snprintf = snprintf(path, path_size - 1, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "snprintf failed for APIHistoryCPU");
        return;
    }

    size_t entry_storer_size = BUFFER_ONE_KB * 2;
    char entry_storer[entry_storer_size];
    entry_storer[0] = '\0';

    readHistoryM(
        cwinfo,
        0,  // CPU
        entry_storer,
        entry_storer_size
    );

    char json[BUFFER_ONE_KB * 32];
    _snprintf = snprintf(
        json,
        sizeof(json),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"data\": [%s]"
        "}",
        time(NULL),
        entry_storer
    );

    if (_snprintf == -1 || (size_t)_snprintf >= sizeof(json)) {
        _log(cwinfo, L_ERROR, "Finalizing snprintf failed or response was truncated [APIHistoryCPU].");
        return;
    }

    routeJSON(
        socket,
        response,
        response_size,
        json
    );
});

JSON_ROUTE(APIHistoryNetworkRX, {
    size_t path_size = BUFFER_ONE_KB;
    char path[path_size];

    size_t time_buffer_size = BUFFER_ONE_KB;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    int _snprintf = snprintf(path, path_size - 1, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "snprintf failed for APIHistoryNetworkRX");
        return;
    }

    size_t entry_storer_size = BUFFER_ONE_KB * 2;
    char entry_storer[entry_storer_size];
    entry_storer[0] = '\0';

    readHistoryM(
        cwinfo,
        5,  // RX
        entry_storer,
        entry_storer_size
    );

    char json[BUFFER_ONE_KB * 32];
    _snprintf = snprintf(
        json,
        sizeof(json),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"data\": [%s]"
        "}",
        time(NULL),
        entry_storer
    );

    if (_snprintf == -1 || (size_t)_snprintf >= sizeof(json)) {
        _log(cwinfo, L_ERROR, "Finalizing snprintf failed or response was truncated [APIHistoryCPU].");
        return;
    }

    routeJSON(
        socket,
        response,
        response_size,
        json
    );
});

JSON_ROUTE(APIHistoryNetworkTX, {
    size_t path_size = BUFFER_ONE_KB;
    char path[path_size];

    size_t time_buffer_size = BUFFER_ONE_KB;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    int _snprintf = snprintf(path, path_size - 1, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "snprintf failed for APIHistoryNetworkTX");
        return;
    }

    size_t entry_storer_size = BUFFER_ONE_KB * 2;
    char entry_storer[entry_storer_size];
    entry_storer[0] = '\0';

    readHistoryM(
        cwinfo,
        6,  // TX
        entry_storer,
        entry_storer_size
    );

    char json[BUFFER_ONE_KB * 32];
    _snprintf = snprintf(
        json,
        sizeof(json),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"data\": [%s]"
        "}",
        time(NULL),
        entry_storer
    );

    if (_snprintf == -1 || (size_t)_snprintf >= sizeof(json)) {
        _log(cwinfo, L_ERROR, "Finalizing snprintf failed or response was truncated [APIHistoryCPU].");
        return;
    }

    routeJSON(
        socket,
        response,
        response_size,
        json
    );
});

JSON_ROUTE(APIHistoryRAM, {
    size_t path_size = BUFFER_ONE_KB;
    char path[path_size];

    size_t time_buffer_size = BUFFER_ONE_KB;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    int _snprintf = snprintf(path, path_size - 1, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "snprintf failed for APIHistoryRAM");
        return;
    }

    size_t entry_storer_size = BUFFER_ONE_KB * 2;
    char entry_storer[entry_storer_size];
    entry_storer[0] = '\0';

    readHistoryM(
        cwinfo,
        2,  // RAM
        entry_storer,
        entry_storer_size
    );

    char json[BUFFER_ONE_KB * 32];
    _snprintf = snprintf(
        json,
        sizeof(json),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"data\": [%s]"
        "}",
        time(NULL),
        entry_storer
    );

    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "Finalizing snprintf failed for APIHistoryRAM");
        return;
    }

    routeJSON(
        socket,
        response,
        response_size,
        json
    );
});

JSON_ROUTE(APIHistoryDisk, {
    size_t path_size = BUFFER_ONE_KB;
    char path[path_size];

    size_t time_buffer_size = BUFFER_ONE_KB;
    char time_buffer[time_buffer_size];
    formatTime(cwinfo.started_at, time_buffer, time_buffer_size);

    int _snprintf = snprintf(path, path_size - 1, "%s/history/%s/metric", cwinfo.pulse, time_buffer);
    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "snprintf failed for APIHistoryDisk");
        return;
    }

    size_t entry_storer_size = BUFFER_ONE_KB * 2;
    char entry_storer[entry_storer_size];
    entry_storer[0] = '\0';

    readHistoryM(
        cwinfo,
        1,  // Disk
        entry_storer,
        entry_storer_size
    );


    char json[BUFFER_ONE_KB * 32];
    _snprintf = snprintf(
        json,
        sizeof(json),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json; charset=UTF-8\r\n\r\n"
        "{"
        "\"error\":null,"
        "\"success\":true,"
        "\"timestamp\":%" PRIu64 ","
        "\"data\": [%s]"
        "}",
        time(NULL),
        entry_storer
    );

    if(_snprintf < 0) {
        _log(cwinfo, L_ERROR, "Finalizing snprintf failed for APIHistoryDisk");
        return;
    }

    routeJSON(
        socket,
        response,
        response_size,

        json
    );
});

void initRoutes(RouteHandler *rh) {
    route("/", indexHtml, GET, rh);
    route("/css/style.css", indexStyle, GET, rh);
    route("/css/style2.css", indexStyle2, GET, rh);
    route("/css/style3.css", indexStyle3, GET, rh);
    route("/css/media.css", indexMediaQuery, GET, rh);
    route("/css/main.css", indexMainCss, GET, rh);
    route("/js/script.js", indexJs, GET, rh);
    route("/js/cw.charts.js", indexCwCharts, GET, rh);
    route("/assets/favicon.png", indexFavicon, GET, rh);

    route("/api/style", APIStyle, GET, rh);
    route("/api/metrics", APIMetrics, GET, rh);
    route("/api/history/cpu", APIHistoryCPU, GET, rh);
    route("/api/history/ram", APIHistoryRAM, GET, rh);
    route("/api/history/disk", APIHistoryDisk, GET, rh);
    route("/api/history/network/rx", APIHistoryNetworkRX, GET, rh);
    route("/api/history/network/tx", APIHistoryNetworkTX, GET, rh);
}
