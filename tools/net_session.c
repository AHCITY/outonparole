#include "net_session.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket;
typedef int AddressSize;
#define BAD_SOCKET INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
typedef socklen_t AddressSize;
#define BAD_SOCKET (-1)
#define closesocket close
#endif

enum { HELLO = 1, WELCOME, PING, PONG, BYE, PACKET_SIZE = 20, PROTOCOL = 1 };

struct NetSession {
    Socket socket;
    struct sockaddr_in peer;
    bool host, started, ping_pending;
    enum NetState state;
    uint32_t session, player, last_rx, last_tx, next_ping, ping_sent, rtt;
};

static void put_word(unsigned char *p, uint32_t value)
{
    value = htonl(value);
    memcpy(p, &value, 4);
}

static uint32_t get_word(const unsigned char *p)
{
    uint32_t value;
    memcpy(&value, p, 4);
    return ntohl(value);
}

static void packet_send(NetSession *s, unsigned type, uint32_t stamp)
{
    unsigned char p[PACKET_SIZE] = {'O','O','P','N',PROTOCOL,type,0,0};
    put_word(p+8, type == HELLO ? 0 : s->session);
    put_word(p+12, s->player);
    put_word(p+16, stamp);
    sendto(s->socket, (const char *)p, sizeof p, 0, (const struct sockaddr *)&s->peer, sizeof s->peer);
}

NetSession *net_open(const char *address, const char *peer, uint16_t port, uint32_t id)
{
    if (!address || !port || !id) return NULL;
    NetSession *s = calloc(1, sizeof *s);
    if (!s) return NULL;
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) { free(s); return NULL; }
#endif
    s->socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s->socket == BAD_SOCKET) goto fail;
#ifdef _WIN32
    unsigned long mode = 1;
    if (ioctlsocket(s->socket, FIONBIO, &mode)) goto fail;
#else
    if (fcntl(s->socket, F_SETFL, O_NONBLOCK) < 0) goto fail;
#endif
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_port = htons(peer ? 0 : port);
    if (inet_pton(AF_INET, address, &local.sin_addr) != 1 ||
        bind(s->socket, (const struct sockaddr *)&local, sizeof local) != 0) goto fail;
    s->host = peer == NULL;
    if (s->host) s->session = id;
    else {
        s->peer.sin_family = AF_INET;
        s->peer.sin_port = htons(port);
        if (inet_pton(AF_INET, peer, &s->peer.sin_addr) != 1) goto fail;
        s->player = id;
    }
    return s;
fail:
    net_close(s);
    return NULL;
}

enum NetState net_poll(NetSession *s, uint32_t now)
{
    if (!s || s->state >= NET_TIMED_OUT) return s ? s->state : NET_CLOSED;
    if (!s->started) { s->started = true; s->last_rx = now; s->last_tx = now - 500; }
    for (int budget = 0; budget < 16; budget++) {
        unsigned char p[PACKET_SIZE + 1];
        struct sockaddr_in from = {0};
        AddressSize len = sizeof from;
        int n = recvfrom(s->socket, (char *)p, sizeof p, 0, (struct sockaddr *)&from, &len);
        if (n < 0) break;
        if (n != PACKET_SIZE || len != sizeof from || from.sin_family != AF_INET ||
            memcmp(p, "OOPN", 4) || p[4] != PROTOCOL || p[6] || p[7]) continue;
        uint32_t session = get_word(p+8), player = get_word(p+12), stamp = get_word(p+16);
        bool same = from.sin_addr.s_addr == s->peer.sin_addr.s_addr && from.sin_port == s->peer.sin_port;
        if (s->host && p[5] == HELLO && !session && player && !stamp) {
            if (s->state != NET_WAITING && (!same || player != s->player || now - s->last_tx < 250)) continue;
            s->peer = from;
            s->player = player;
            packet_send(s, WELCOME, 0);
            s->state = NET_CONNECTED;
            s->last_tx = s->last_rx = now;
            continue;
        }
        if (!same || !session || player != s->player) continue;
        if (!s->host && s->state == NET_WAITING && p[5] == WELCOME && !stamp) {
            s->session = session;
            s->state = NET_CONNECTED;
            s->last_rx = now;
            s->next_ping = now;
            continue;
        }
        if (s->state != NET_CONNECTED || session != s->session) continue;
        if (p[5] == BYE && !stamp) return s->state = NET_CLOSED;
        if (s->host && p[5] == PING && now - s->last_tx >= 250) {
            packet_send(s, PONG, stamp);
            s->last_tx = s->last_rx = now;
        } else if (!s->host && p[5] == PONG && s->ping_pending && stamp == s->ping_sent) {
            s->rtt = now - stamp;
            s->ping_pending = false;
            s->last_rx = now;
        }
    }
    if ((s->state == NET_CONNECTED || !s->host) && now - s->last_rx >= 5000)
        return s->state = NET_TIMED_OUT;
    if (!s->host && s->state == NET_WAITING && now - s->last_tx >= 500) {
        packet_send(s, HELLO, 0);
        s->last_tx = now;
    } else if (!s->host && s->state == NET_CONNECTED && (int32_t)(now - s->next_ping) >= 0) {
        packet_send(s, PING, now);
        s->ping_pending = true;
        s->ping_sent = now;
        s->next_ping = now + 1000;
    }
    return s->state;
}

uint32_t net_session_id(const NetSession *s) { return s->session; }
uint32_t net_player_id(const NetSession *s) { return s->player; }
uint32_t net_rtt(const NetSession *s) { return s->rtt; }

void net_close(NetSession *s)
{
    if (!s) return;
    if (s->socket != BAD_SOCKET) {
        if (s->state == NET_CONNECTED) packet_send(s, BYE, 0);
        closesocket(s->socket);
    }
#ifdef _WIN32
    WSACleanup();
#endif
    free(s);
}
