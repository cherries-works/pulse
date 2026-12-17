#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdbool.h>
#include <sys/mman.h>
#include <sys/time.h>

#include "http.h"
#include "log.h"
#include "args.h"
#include "config.h"

Server serverContsructor(
    RouteHandler *routeHandler,
    sa_family_t domain,
    uint16_t port,
    int service,
    int protocol,
    int backlog,
    uint32_t interface,
    void (*launch)(Server *server, CWInfo cwinfo, CWArgs cwargs)
) {
    Server server;

    server.domain = domain;
    server.port = port;
    server.service = service;
    server.protocol = protocol;
    server.backlog = backlog;

    server.address.sin_family = domain;
    server.address.sin_port = htons(port);
    server.address.sin_addr.s_addr = htonl(interface);

    server.socket = socket(domain, service, protocol);
    if(server.socket < 0) {
        perror("Failed to initialize/connect to socket...\n");
        return server;
    }

    int opt = 1;
    setsockopt(
        server.socket,
        SOL_SOCKET,
        SO_REUSEADDR,
        &opt,
        sizeof(opt)
    );

    if (bind(server.socket, (struct sockaddr*)&server.address, sizeof(server.address)) < 0) {
        perror("Failed to bind socket...\n");
        return server;
    }

    if(listen(server.socket, server.backlog) < 0) {
        perror("Failed to start listening...\n");
        return server;
    }

    server.launch = launch;
    server.routeHandler = *routeHandler;

    return server;
};

void serverLaunch(Server *server, CWInfo cwinfo, CWArgs cwargs) {
    size_t buffer_size = BUFFER_ONE_MB;
    char buffer[buffer_size];

    size_t response_size = BUFFER_ONE_KB * 8;
    char response[response_size];

    CWData *cwdata = openSHM(cwinfo);
    if (cwdata == NULL) {
        _log(
            cwinfo,
            L_ERROR,
            "Failed to open SHM."
        );
        return;
    }
    if (cwdata == MAP_FAILED) {
        _log(
            cwinfo,
            L_ERROR,
            "MMAP failed on SHM."
        );
        return;
    }

    // when api credentials are configured, every route requires basic auth
    CWConfig config = parseToml(cwinfo);
    bool auth_required = config.api_username[0] != '\0';

    while(true) {
        struct sockaddr_in client_address;
        socklen_t address_len = sizeof(client_address);
        int new_socket = accept(
            server->socket, 
            (struct sockaddr*)&client_address,
            (socklen_t*)&address_len
        );
        if(new_socket < 0) continue;

        struct timeval timeout;
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;
        setsockopt(
            new_socket,
            SOL_SOCKET,
            SO_RCVTIMEO,
            &timeout,
            sizeof(timeout)
        );

        ssize_t bytes_read = read(new_socket, buffer, buffer_size);
        
        if(bytes_read == 0) {
            _log(
                cwinfo,
                L_ERROR,
                "Client closed"
            );
            close(new_socket);
            continue;
        } else if(bytes_read < 0) {
            _log(
                cwinfo,
                L_ERROR,
                "Invalid request"
            );
            close(new_socket);
            continue;
        } else if((size_t)bytes_read >= buffer_size) {
            _log(
                cwinfo,
                L_ERROR,
                "Request too large"
            );
            close(new_socket);
            continue;
        }
        buffer[bytes_read] = '\0';

        Request request = parseRequest(buffer);
        if(request.method == INVALID) {
            ssize_t _write = write(new_socket, BAD_REQUEST, sizeof(BAD_REQUEST) - 1);
            int _close = close(new_socket);
            if(_write == -1 || _close == -1) continue;
            continue;
        }

        if(auth_required && !requestAuthorized(buffer, config)) {
            routeUnauthorized(new_socket, response, response_size);
            close(new_socket);
            continue;
        }

        routeHandle(
            server->routeHandler,
            request,
            new_socket,
            response,
            response_size,
            cwinfo,
            cwdata,
            cwargs
        );

        close(new_socket);
    }
}
