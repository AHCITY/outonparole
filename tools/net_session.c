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
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
typedef socklen_t AddressSize;
#define BAD_SOCKET (-1)
#define closesocket close
#endif

enum { HELLO = 1, WELCOME, PING, PONG, BYE, REJECT, PACKET_SIZE = 20, PROTOCOL = 2 };
enum { RX_BUDGET = 16, HELLO_MS = 500, PING_MS = 1000, TIMEOUT_MS = 5000 };

struct NetSession {
    Socket socket;
    struct sockaddr_in peer;
    bool host, started, ping_pending, received_ping;
    enum NetState state;
    enum NetError error;
    uint32_t session, player, last_rx, last_tx, next_ping, ping_sent, rtt;
    uint32_t last_ping, last_reject;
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

static void packet_to(NetSession *s, struct sockaddr_in to, unsigned type, uint32_t player, uint32_t stamp)
{
    unsigned char p[PACKET_SIZE] = {'O','O','P','N',PROTOCOL,type,0,0};
    put_word(p+8, type == HELLO || type == REJECT ? 0 : s->session);
    put_word(p+12, player);
    put_word(p+16, stamp);
    sendto(s->socket, (const char *)p, sizeof p, 0, (const struct sockaddr *)&to, sizeof to);
}

static void packet_send(NetSession *s, unsigned type, uint32_t stamp)
{
    packet_to(s, s->peer, type, s->player, stamp);
}

NetSession *net_open(const char *address, const char *peer, uint16_t port, uint32_t id, enum NetError *error)
{
    if (error) *error = NET_BAD_ADDRESS;
    struct sockaddr_in local = {0}, remote = {0};
    local.sin_family = remote.sin_family = AF_INET;
    local.sin_port = htons(peer ? 0 : port);
    remote.sin_port = htons(port);
    if (!address || !port || !id || inet_pton(AF_INET, address, &local.sin_addr) != 1 ||
        (peer && (inet_pton(AF_INET, peer, &remote.sin_addr) != 1 ||
                  remote.sin_addr.s_addr == INADDR_ANY || remote.sin_addr.s_addr == INADDR_BROADCAST)))
        return NULL;
    if (error) *error = NET_SOCKET;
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
    if (bind(s->socket, (const struct sockaddr *)&local, sizeof local) != 0) {
#ifdef _WIN32
        if (error && WSAGetLastError() == WSAEADDRINUSE) *error = NET_PORT;
#else
        if (error && errno == EADDRINUSE) *error = NET_PORT;
#endif
        goto fail;
    }
    s->host = peer == NULL;
    if (s->host) s->session = id;
    else { s->peer = remote; s->player = id; }
    if (error) *error = NET_OK;
    return s;
fail:
    net_close(s);
    return NULL;
}

static enum NetError receive_error(void)
{
#ifdef _WIN32
    int e = WSAGetLastError();
    if (e == WSAEWOULDBLOCK || e == WSAEINTR || e == WSAEMSGSIZE) return NET_OK;
    if (e == WSAECONNRESET || e == WSAECONNREFUSED || e == WSAEHOSTUNREACH || e == WSAENETUNREACH)
        return NET_UNREACHABLE;
#else
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR || errno == EMSGSIZE) return NET_OK;
    if (errno == ECONNREFUSED || errno == EHOSTUNREACH || errno == ENETUNREACH) return NET_UNREACHABLE;
#endif
    return NET_SOCKET;
}

enum NetState net_poll(NetSession *s, uint32_t now)
{
    if (!s || s->state >= NET_TIMED_OUT) return s ? s->state : NET_CLOSED;
    if (!s->started) {
        s->started = true;
        s->last_rx = now;
        s->last_tx = s->last_reject = now - HELLO_MS;
    }
    for (int budget = 0; budget < RX_BUDGET; budget++) {
        unsigned char p[PACKET_SIZE + 1];
        struct sockaddr_in from = {0};
        AddressSize len = sizeof from;
        int n = recvfrom(s->socket, (char *)p, sizeof p, 0, (struct sockaddr *)&from, &len);
        if (n < 0) {
#ifdef _WIN32
            if (WSAGetLastError() == WSAEMSGSIZE) continue;
#endif
            enum NetError e = receive_error();
            if (e == NET_SOCKET || (e == NET_UNREACHABLE && !s->host)) {
                s->error = e;
                return s->state = NET_FAILED;
            }
            break;
        }
        if (n != PACKET_SIZE || len != sizeof from || from.sin_family != AF_INET ||
            memcmp(p, "OOPN", 4) || p[6] || p[7]) continue;
        uint32_t session = get_word(p+8), player = get_word(p+12), stamp = get_word(p+16);
        bool same = from.sin_addr.s_addr == s->peer.sin_addr.s_addr && from.sin_port == s->peer.sin_port;
        if (s->host && p[5] == HELLO && !session && player && !stamp) {
            enum NetError failure = p[4] != PROTOCOL ? NET_VERSION :
                s->state == NET_CONNECTED && (!same || player != s->player) ? NET_BUSY : NET_OK;
            if (failure) {
                if (now - s->last_reject >= HELLO_MS) {
                    packet_to(s, from, REJECT, player, failure);
                    s->last_reject = now;
                }
                continue;
            }
            if (s->state == NET_CONNECTED && now - s->last_tx < HELLO_MS / 2) continue;
            s->peer = from;
            s->player = player;
            packet_send(s, WELCOME, 0);
            s->last_tx = now;
            if (s->state == NET_WAITING) s->last_rx = now;
            s->state = NET_CONNECTED;
            continue;
        }
        if (!same || player != s->player) continue;
        if (!s->host && s->state == NET_WAITING && p[5] == REJECT && !session &&
            (stamp == NET_VERSION || (p[4] == PROTOCOL && stamp == NET_BUSY))) {
            s->error = (enum NetError)stamp;
            return s->state = NET_REJECTED;
        }
        if (p[4] != PROTOCOL || !session) continue;
        if (!s->host && s->state == NET_WAITING && p[5] == WELCOME && !stamp) {
            s->session = session;
            s->state = NET_CONNECTED;
            s->last_rx = now;
            s->next_ping = now;
            continue;
        }
        if (s->state != NET_CONNECTED || session != s->session) continue;
        if (p[5] == BYE && !stamp) return s->state = NET_CLOSED;
        if (s->host && p[5] == PING && now - s->last_tx >= HELLO_MS / 2 &&
            (!s->received_ping || (int32_t)(stamp - s->last_ping) > 0)) {
            s->received_ping = true;
            s->last_ping = stamp;
            packet_send(s, PONG, stamp);
            s->last_tx = s->last_rx = now;
        } else if (!s->host && p[5] == PONG && s->ping_pending && stamp == s->ping_sent) {
            s->rtt = now - stamp;
            s->ping_pending = false;
            s->last_rx = now;
        }
    }
    if ((s->state == NET_CONNECTED || !s->host) && now - s->last_rx >= TIMEOUT_MS)
        return s->state = NET_TIMED_OUT;
    if (!s->host && s->state == NET_WAITING && now - s->last_tx >= HELLO_MS) {
        packet_send(s, HELLO, 0);
        s->last_tx = now;
    } else if (!s->host && s->state == NET_CONNECTED && (int32_t)(now - s->next_ping) >= 0) {
        packet_send(s, PING, now);
        s->ping_pending = true;
        s->ping_sent = now;
        s->next_ping = now + PING_MS;
    }
    return s->state;
}

bool net_rearm(NetSession *s, uint32_t fresh_id)
{
    if (!s || !fresh_id || s->state < NET_TIMED_OUT || s->state == NET_FAILED ||
        (s->host ? s->session : s->player) == fresh_id) return false;
    if (s->host) {
        s->peer = (struct sockaddr_in){0};
        s->session = fresh_id;
        s->player = 0;
    } else {
        s->session = 0;
        s->player = fresh_id;
    }
    s->state = NET_WAITING;
    s->error = NET_OK;
    s->started = s->ping_pending = s->received_ping = false;
    s->rtt = 0;
    return true;
}

enum NetError net_error(const NetSession *s) { return s->error; }

const char *net_error_text(enum NetError error)
{
    static const char *const message[] = {
        "No error", "Invalid IPv4 address or session ID", "Could not initialize or use the UDP socket",
        "Port already in use", "Incompatible protocol version", "Host already has a client",
        "Host unreachable"
    };
    return (unsigned)error < sizeof message / sizeof *message ? message[error] : "Unknown network error";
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
