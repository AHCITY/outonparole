#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "net_session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static uint32_t now_ms(void) { return GetTickCount(); }
static void wait_poll(void) { Sleep(10); }
#else
#include <time.h>
#include <unistd.h>
static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void wait_poll(void) { nanosleep(&(struct timespec){0, 10000000}, NULL); }
#endif

int main(int argc, char **argv)
{
    bool host = argc >= 2 && !strcmp(argv[1], "host");
    bool client = argc >= 2 && !strcmp(argv[1], "join");
    if ((!host && !client) || (host ? argc != 3 : argc != 4)) {
        fprintf(stderr, "usage: net_probe host PORT | net_probe join IP PORT\n");
        return 2;
    }
    char *end;
    long port = strtol(argv[argc-1], &end, 10);
    if (*end || port < 1024 || port > 65535) return 2;
#ifdef _WIN32
    uint32_t pid = GetCurrentProcessId();
#else
    uint32_t pid = getpid();
#endif
    uint32_t start = now_ms();
    enum NetError error;
    NetSession *s = net_open("127.0.0.1", host ? NULL : argv[2], (uint16_t)port,
                             ((pid * 2654435761u) ^ start) | 1u, &error);
    if (!s) { fprintf(stderr, "%s\n", net_error_text(error)); return 1; }
    enum NetState state = NET_WAITING;
    int result = 1;
    for (uint32_t now; (now = now_ms()) - start < 9000;) {
        enum NetState next = net_poll(s, now);
        if (next == NET_CONNECTED && state != next) {
            printf("Connected session=%lu player=%lu\n", (unsigned long)net_session_id(s),
                   (unsigned long)net_player_id(s));
            fflush(stdout);
        }
        state = next;
        if (!host && state == NET_CONNECTED && net_rtt(s)) {
            printf("RTT %lu ms\n", (unsigned long)net_rtt(s));
            result = 0;
            break;
        }
        if (state >= NET_TIMED_OUT) {
            puts(state == NET_CLOSED ? "Disconnected" :
                 state == NET_TIMED_OUT ? "Timed out" : net_error_text(net_error(s)));
            result = state == NET_CLOSED ? 0 : 1;
            break;
        }
        wait_poll();
    }
    net_close(s);
    return result;
}
