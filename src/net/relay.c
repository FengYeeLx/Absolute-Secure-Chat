/* Fixed-route byte relay. No client-selected upstream, disk queue or crypto library. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET fd;
#define NONE INVALID_SOCKET
#define drop closesocket
#define clean(p, n) SecureZeroMemory(p, n)
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <unistd.h>
#include <signal.h>
typedef int fd;
#define NONE (-1)
#define drop close

static void clean(volatile char* p, int n) {
    while (n--) {
        *p++ = 0;
    }
}
#endif
#include <stdlib.h>
#include <stdio.h>

static int endpoint(struct sockaddr_in* sa, char* ip, char* port) {
    char* end = NULL;
    unsigned long p = strtoul(port, &end, 10);
    if (!p || p > 65535 || *end) {
        return 0;
    }
    sa->sin_family = AF_INET;
    sa->sin_port = htons((unsigned short)p);
    return inet_pton(AF_INET, ip, &sa->sin_addr) == 1;
}

static int transfer(fd from, fd to) {
    char block[4096];
    int used = recv(from, block, sizeof block, 0);
    int offset = 0;
    while (offset < used) {
        int n = send(to, block + offset, used - offset, 0);
        if (n <= 0) {
            break;
        }
        offset += n;
    }
    clean(block, sizeof block);
    return used > 0 && offset == used;
}

static void bridge(fd a, fd b) {
#ifdef _WIN32
    DWORD wait = 4000;
#else
    struct timeval wait = {4, 0};
    if (a >= FD_SETSIZE || b >= FD_SETSIZE) {
        return;
    }
#endif
    if (setsockopt(a, SOL_SOCKET, SO_SNDTIMEO, (const char*)&wait, sizeof wait) ||
        setsockopt(b, SOL_SOCKET, SO_SNDTIMEO, (const char*)&wait, sizeof wait)) {
        return;
    }
    for (;;) {
        struct timeval tv = {120, 0};
        fd_set set;
        FD_ZERO(&set);
        FD_SET(a, &set);
        FD_SET(b, &set);
        if (select((int)(a > b ? a : b) + 1, &set, NULL, NULL, &tv) <= 0) {
            break;
        }
        if (FD_ISSET(a, &set) && !transfer(a, b)) {
            break;
        }
        if (FD_ISSET(b, &set) && !transfer(b, a)) {
            break;
        }
    }
}

int main(int argc, char** argv) {
    struct sockaddr_in here = {0}, there = {0};
#ifdef _WIN32
    WSADATA ws;
    if (WSAStartup(MAKEWORD(2, 2), &ws)) {
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    if ((argc != 3 && argc != 5) || !endpoint(&here, argv[1], argv[2]) ||
        (argc == 5 && !endpoint(&there, argv[3], argv[4]))) {
        fputs("asc-relay BIND_IPV4 PORT [FIXED_UPSTREAM_IPV4 PORT]\n", stderr);
        return 2;
    }
    fd server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == NONE || bind(server, (struct sockaddr*)&here, sizeof here) || listen(server, 2)) {
        return 1;
    }
#ifndef _WIN32
    if (server >= FD_SETSIZE) {
        return 1;
    }
#endif
    for (;;) {
#ifdef _WIN32
        /* No session or buffered data survives the transition back to accept.
           Relinquish resident pages once per idle transition, never while relaying. */
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
#endif
        fd a = accept(server, NULL, NULL), b = NONE;
        if (a == NONE) {
            break;
        }
        if (argc == 3) {
            struct timeval tv = {60, 0};
            fd_set pending;
            FD_ZERO(&pending);
            FD_SET(server, &pending);
            if (select((int)server + 1, &pending, NULL, NULL, &tv) > 0) {
                b = accept(server, NULL, NULL);
            }
        } else {
            b = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (b != NONE && connect(b, (struct sockaddr*)&there, sizeof there)) {
                drop(b);
                b = NONE;
            }
        }
        if (b != NONE) {
            bridge(a, b);
            drop(b);
        }
        drop(a);
    }
    drop(server);
    return 0;
}
