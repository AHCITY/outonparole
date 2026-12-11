#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "netplay.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
static void wait_update(void) { Sleep(3); }
static uint32_t milliseconds(void) { return GetTickCount(); }
#else
#include <time.h>
static void wait_update(void) { nanosleep(&(struct timespec){0, 3000000}, NULL); }
static uint32_t milliseconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)ts.tv_sec * 1000u + (uint32_t)ts.tv_nsec / 1000000u;
}
#endif

static void receive(int slot, int kind, const uint8_t *p, int n)
{
    if (kind == 17 && n == 4) ng_send(slot, 18, p, n);
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 4) return 1;
    if (argc == 4) {
        RoomRules config = {(unsigned)atoi(argv[2]), 0, ""};
        snprintf(config.password, sizeof config.password, "%s", argv[3]);
        ng_rules(&config, NULL);
    }
    if (!ng_open(NULL, atoi(argv[1]), 1)) return 1;
    puts("ready");
    fflush(stdout);
    uint32_t begin = milliseconds(), send = begin;
    for (uint32_t now; (now = milliseconds()) - begin < 20000;) {
        ng_poll(now, receive);
        if (now - send >= 40) {
            const uint8_t state[] = {1, 2, 3, 4};
            for (int i = 1; i < NET_PLAYERS; i++) ng_send(i, 16, state, sizeof state);
            send = now;
        }
        wait_update();
    }
    ng_close();
    return 0;
}
