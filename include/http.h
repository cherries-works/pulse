#ifndef HTTP_H
#define HTTP_H

#include <netinet/in.h>
#include <stdint.h>

#include "setup.h"
#include "daemon.h"
#include "utils.h"
#include "args.h"
#include "config.h"

typedef enum {
    GET,
    POST,
    PUT,
    DELETE,
    PATCH,
    INVALID,
} REQUEST_METHOD;

typedef struct {
    REQUEST_METHOD method;
    char *path;
} Request;

extern Request parseRequest(char *buffer);

typedef void (*RouteFn)(
    int socket,
    char *response,
    size_t response_size,
    CWInfo cwinfo,
    CWData *cwdata,
    CWArgs args
);

typedef struct {
    char *path;
    REQUEST_METHOD method;
    RouteFn handler;
} Route;

typedef struct {
    uint16_t routesAmount;
    Route *routes;
} RouteHandler;

extern void route(
    char *path, 
    RouteFn handler,
    REQUEST_METHOD method, 
    RouteHandler *h
);

extern void routeJSON(int new_socket, char *response, size_t response_size, char *json);
extern void routeStatic(int new_socket, char *file_path, char *response, size_t response_size);
extern bool requestAuthorized(char *request, CWConfig config);
extern void routeUnauthorized(int new_socket, char *response, size_t response_size);
extern void routeHandle(
    RouteHandler handler, 
    Request request, 
    int new_socket, 
    char *response, 
    size_t response_size,
    
    CWInfo cwinfo,
    CWData *cwdata,
    CWArgs cwargs
);

typedef struct Server {
    int domain;
    int port;
    int service;
    int protocol;
    int backlog;
    int64_t interface;

    int socket;
    struct sockaddr_in address;
    RouteHandler routeHandler;

    void (*launch)(struct Server *server, CWInfo cwinfo, CWArgs cwargs);
} Server;

extern Server serverContsructor(
    RouteHandler *routeHandler,
    sa_family_t domain,
    uint16_t port,
    int service,
    int protocol,
    int backlog,
    uint32_t interface,
    void (*launch)(Server *server, CWInfo cwinfo, CWArgs cwargs)
);

extern void serverLaunch(Server *server, CWInfo cwinfo, CWArgs cwargs);

#endif
