#include "netplay.h"
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket;
typedef int SockLen;
#define BAD_SOCKET INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
typedef socklen_t SockLen;
#define BAD_SOCKET (-1)
#define closesocket close
#endif

enum { HELLO = 1, WELCOME, REJECT, LEAVE, PING, PONG, HEADER = 20, VERSION = 3 };
enum { RELAY_REGISTER = 1, RELAY_ACK, RELAY_DATA, RELAY_HOST_DATA, RELAY_BYE, RELAY_HEADER = 24 };
enum { HELLO_MS = 350, TIMEOUT_MS = 6000, RECEIVE_BUDGET = 64 };

typedef struct {
    struct sockaddr_in address;
    uint32_t id, heard, hello;
} Peer;

static struct {
    Socket fd;
    Peer peers[NET_PLAYERS];
    struct sockaddr_in endpoint;
    enum NetGameStatus state;
    const char *status;
    uint32_t seed, token, session, begun, last_tx, heard, last_reject, ping, rtt;
    unsigned roster;
    int mine;
    bool visited, discovery, relayed, relay_host;
    uint8_t room_key[16];
    uint32_t relay_tx, relay_heard;
} net = {.fd = BAD_SOCKET};

static bool same(struct sockaddr_in a, struct sockaddr_in b)
{
    return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port;
}

static void relay_packet(int kind, int channel, const uint8_t *payload, int size)
{
    uint8_t p[RELAY_HEADER + HEADER + NET_PAYLOAD] = {'O','O','P','R',(uint8_t)kind,(uint8_t)channel,0,0};
    memcpy(p + 8, net.room_key, sizeof net.room_key);
    if (size) memcpy(p + RELAY_HEADER, payload, size);
    sendto(net.fd, (const char *)p, RELAY_HEADER + size, 0,
           (const struct sockaddr *)&net.endpoint, sizeof net.endpoint);
}

static void send_packet(struct sockaddr_in to, int type, int slot, uint32_t session,
                        uint32_t token, uint32_t value, const uint8_t *payload, int size)
{
    uint8_t packet[HEADER + NET_PAYLOAD] = {'O','O','P','N',VERSION,(uint8_t)type,(uint8_t)slot,0};
    uint32_t words[] = {htonl(session), htonl(token), htonl(value)};
    memcpy(packet + 8, words, sizeof words);
    if (size) memcpy(packet + HEADER, payload, size);
    if (net.relayed)
        relay_packet(net.relay_host ? RELAY_HOST_DATA : RELAY_DATA,
                     net.relay_host ? ntohs(to.sin_port) : 0, packet, HEADER + size);
    else sendto(net.fd, (const char *)packet, HEADER + size, 0, (const struct sockaddr *)&to, sizeof to);
}

static void shutdown_socket(void)
{
    if (net.fd == BAD_SOCKET) return;
    closesocket(net.fd);
    net.fd = BAD_SOCKET;
#ifdef _WIN32
    WSACleanup();
#endif
}

void ng_close(void)
{
    if (net.state == NG_GUEST)
        send_packet(net.endpoint, LEAVE, net.mine, net.session, net.token, 0, NULL, 0);
    if (net.state == NG_HOST)
        for (int i = 1; i < NET_PLAYERS; i++)
            if (net.peers[i].id)
                send_packet(net.peers[i].address, LEAVE, i, net.session, net.peers[i].id, 0, NULL, 0);
    if (net.relay_host && net.state == NG_HOST) relay_packet(RELAY_BYE, 0, NULL, 0);
    shutdown_socket();
    memset(&net, 0, sizeof net);
    net.fd = BAD_SOCKET;
}

static void fail(const char *reason)
{
    shutdown_socket();
    net.state = NG_ERROR;
    net.status = reason;
    net.roster = 0;
}

bool ng_open(const char *address, int port, uint32_t seed)
{
    ng_close();
    net.seed = seed;
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) { fail("Network setup failed"); return false; }
#endif
    net.fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (net.fd == BAD_SOCKET) {
#ifdef _WIN32
        WSACleanup();
#endif
        fail("Could not open UDP socket");
        return false;
    }
#ifdef _WIN32
    unsigned long nonblocking = 1;
    if (ioctlsocket(net.fd, FIONBIO, &nonblocking) != 0) { fail("Network setup failed"); return false; }
#else
    if (fcntl(net.fd, F_SETFL, O_NONBLOCK) != 0) { fail("Network setup failed"); return false; }
#endif
    struct sockaddr_in local = {0};
    local.sin_family = AF_INET;
    local.sin_port = htons(address ? 0 : port);
    if (bind(net.fd, (const struct sockaddr *)&local, sizeof local) != 0) {
        fail(address ? "Could not bind network socket" : "Port unavailable");
        return false;
    }
    SockLen len = sizeof local;
    if (getsockname(net.fd, (struct sockaddr *)&local, &len) != 0) { fail("Network setup failed"); return false; }
    net.token = ((uint32_t)time(NULL) * UINT32_C(2654435761) ^
                 (uint32_t)(uintptr_t)&local ^ (uint32_t)clock() ^ ntohs(local.sin_port)) | 1u;
    if (!address) {
        net.session = net.token;
        net.state = NG_HOST;
        net.roster = 1;
        net.status = "Waiting for friends";
        return true;
    }
    net.discovery = !*address;
    net.endpoint.sin_family = AF_INET;
    net.endpoint.sin_port = htons(port);
    if (net.discovery) {
        int yes = 1;
        if (setsockopt(net.fd, SOL_SOCKET, SO_BROADCAST, (const char *)&yes, sizeof yes) != 0) {
            fail("LAN discovery unavailable");
            return false;
        }
        net.endpoint.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    } else if (inet_pton(AF_INET, address, &net.endpoint.sin_addr) != 1 ||
               net.endpoint.sin_addr.s_addr == INADDR_ANY || net.endpoint.sin_addr.s_addr == INADDR_BROADCAST) {
        fail("Enter a valid IPv4 address");
        return false;
    }
    net.state = NG_JOINING;
    net.status = net.discovery ? "Looking for a LAN lobby" : "Connecting to host";
    return true;
}

bool ng_open_relay(const char *invite, bool host, int port, uint32_t seed)
{
    char ip[16];
    uint8_t key[16];
    const char *slash = strchr(invite, '/');
    if (!slash || slash == invite || slash - invite >= (int)sizeof ip || strlen(slash + 1) != 32) {
        ng_close(); fail("Paste the complete relay invite"); return false;
    }
    size_t count = (size_t)(slash - invite);
    memcpy(ip, invite, count);
    ip[count] = 0;
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        int a = (unsigned char)slash[1 + i * 2], b = (unsigned char)slash[2 + i * 2];
        const char *hi = strchr(hex, a >= 'A' && a <= 'F' ? a + 32 : a);
        const char *lo = strchr(hex, b >= 'A' && b <= 'F' ? b + 32 : b);
        if (!hi || !lo) { ng_close(); fail("Invalid relay invite key"); return false; }
        key[i] = (uint8_t)((hi - hex) * 16 + (lo - hex));
    }
    if (!ng_open(ip, port, seed)) return false;
    net.relayed = true;
    net.relay_host = host;
    net.status = host ? "Opening internet lobby" : "Connecting through relay";
    memcpy(net.room_key, key, sizeof key);
    return true;
}

static void accept_peer(struct sockaddr_in from, unsigned version, uint32_t token, uint32_t seed, uint32_t now)
{
    int slot = -1;
    for (int i = NET_PLAYERS - 1; i > 0; i--) {
        if (!net.peers[i].id) slot = i;
        else if (same(from, net.peers[i].address)) { slot = i; break; }
    }
    int reason = version != VERSION ? 1 : seed != net.seed ? 2 : slot < 0 ? 3 : 0;
    if (reason) {
        if (now - net.last_reject >= 120) {
            send_packet(from, REJECT, 0, 0, token, reason, NULL, 0);
            net.last_reject = now;
        }
        return;
    }
    Peer *p = &net.peers[slot];
    if (p->id == token && now - p->hello < HELLO_MS / 2) return;
    if (p->id != token) *p = (Peer){.address = from, .id = token, .heard = now};
    p->hello = now;
    net.roster |= 1u << slot;
    send_packet(from, WELCOME, slot, net.session, token, net.roster, NULL, 0);
}

void ng_poll(uint32_t now, void (*receive)(int, int, const uint8_t *, int))
{
    if (net.fd == BAD_SOCKET) return;
    if (!net.visited) {
        net.visited = true;
        net.begun = net.heard = now;
        net.last_tx = now - HELLO_MS;
        net.last_reject = now - 120;
    }
    if (net.relay_host) {
        if (!net.relay_tx || (int32_t)(now - net.relay_tx) >= 1000) {
            relay_packet(RELAY_REGISTER, 0, NULL, 0);
            net.relay_tx = now | 1u;
        }
        if (net.state == NG_HOST && now - net.relay_heard > TIMEOUT_MS) {
            fail("Lost connection to relay");
            return;
        }
    }
    for (int budget = 0; budget < RECEIVE_BUDGET; budget++) {
        uint8_t packet[RELAY_HEADER + HEADER + NET_PAYLOAD + 1];
        uint8_t *p = packet;
        struct sockaddr_in from = {0};
        SockLen len = sizeof from;
        int n = recvfrom(net.fd, (char *)packet, sizeof packet, 0, (struct sockaddr *)&from, &len);
        if (n < 0) break;
        if (net.relayed) {
            if (n < RELAY_HEADER || !same(from, net.endpoint) || memcmp(p, "OOPR", 4) ||
                p[6] || p[7] || memcmp(p + 8, net.room_key, sizeof net.room_key)) continue;
            if (p[4] == RELAY_ACK && n == RELAY_HEADER && p[5] == 0 && net.relay_host) {
                net.relay_heard = now;
                if (net.state == NG_JOINING) {
                    net.session = net.token;
                    net.state = NG_HOST;
                    net.roster = 1;
                    net.status = "Internet lobby open";
                }
                continue;
            }
            if (p[4] != RELAY_DATA || (net.relay_host ? p[5] < 1 || p[5] > 8 : p[5] != 0)) continue;
            if (net.relay_host) {
                from.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                from.sin_port = htons(p[5]);
            }
            n -= RELAY_HEADER;
            p += RELAY_HEADER;
        }
        if (n < HEADER || n > HEADER + NET_PAYLOAD || len != sizeof from ||
            from.sin_family != AF_INET || memcmp(p, "OOPN", 4) || p[7]) continue;
        uint32_t words[3];
        memcpy(words, p + 8, sizeof words);
        uint32_t session = ntohl(words[0]), token = ntohl(words[1]), value = ntohl(words[2]);
        int type = p[5], slot = p[6];
        if (net.state == NG_HOST && type == HELLO && !session && token && n == HEADER) {
            accept_peer(from, p[4], token, value, now);
            continue;
        }
        if (net.state == NG_JOINING && n == HEADER && token == net.token &&
            (net.discovery ? from.sin_port == net.endpoint.sin_port : same(net.endpoint, from))) {
            if (type == REJECT) {
                fail(value == 1 ? "Different game version" : value == 2 ? "Different city seed" : "Lobby is full");
                return;
            }
            if (type == WELCOME && p[4] == VERSION && session && slot > 0 && slot < NET_PLAYERS) {
                net.mine = slot;
                net.session = session;
                net.roster = value & 255;
                net.endpoint = from;
                net.heard = now;
                net.state = NG_GUEST;
                net.status = "Connected";
            }
            continue;
        }
        if (p[4] != VERSION || session != net.session || !token || slot < 0 || slot >= NET_PLAYERS) continue;
        if (net.state == NG_HOST) {
            if (!slot || net.peers[slot].id != token || !same(net.peers[slot].address, from)) continue;
            if (type == LEAVE && n == HEADER) { net.peers[slot].id = 0; net.roster &= ~(1u << slot); continue; }
            net.peers[slot].heard = now;
            if (type == PING && n == HEADER && now - net.peers[slot].hello > 100) {
                send_packet(from, PONG, slot, net.session, token, value, NULL, 0);
                net.peers[slot].hello = now;
            }
        } else if (net.state == NG_GUEST) {
            if (token != net.token || slot != net.mine || !same(net.endpoint, from)) continue;
            if (type == LEAVE && n == HEADER) { fail("Host closed the lobby"); return; }
            net.heard = now;
            if (type == PONG && n == HEADER && value == net.ping && now - value < TIMEOUT_MS) {
                uint32_t sample = now - value;
                net.rtt = net.rtt ? (net.rtt * 3 + sample) / 4 : sample;
            }
        }
        if (type >= 16) receive(slot, type, p + HEADER, n - HEADER);
    }
    if (net.state == NG_HOST) {
        for (int i = 1; i < NET_PLAYERS; i++)
            if (net.peers[i].id && now - net.peers[i].heard > TIMEOUT_MS) {
                net.peers[i].id = 0;
                net.roster &= ~(1u << i);
            }
    } else if (now - net.heard > TIMEOUT_MS) {
        fail(net.relay_host ? "Relay did not accept this invite" : net.state == NG_JOINING ?
             "No host replied. Check invite and UDP access." : "Lost connection to host");
    } else if (net.state == NG_JOINING && !net.relay_host && now - net.last_tx >= HELLO_MS) {
        send_packet(net.endpoint, HELLO, 0, 0, net.token, net.seed, NULL, 0);
        net.last_tx = now;
    } else if (net.state == NG_GUEST && now - net.last_tx >= 1000) {
        net.ping = now;
        send_packet(net.endpoint, PING, net.mine, net.session, net.token, now, NULL, 0);
        net.last_tx = now;
    }
}

void ng_send(int peer, int type, const uint8_t *data, int size)
{
    if (size < 0 || size > NET_PAYLOAD) return;
    if (net.state == NG_HOST && peer > 0 && peer < NET_PLAYERS && net.peers[peer].id)
        send_packet(net.peers[peer].address, type, peer, net.session, net.peers[peer].id, net.roster, data, size);
    if (net.state == NG_GUEST)
        send_packet(net.endpoint, type, net.mine, net.session, net.token, 0, data, size);
}

enum NetGameStatus ng_status(void) { return net.state; }
const char *ng_message(void) { return net.status ? net.status : ""; }
unsigned ng_roster(void) { return net.roster; }
int ng_slot(void) { return net.mine; }
uint32_t ng_rtt(void) { return net.rtt; }
uint32_t ng_peer_id(int slot) { return net.peers[slot].id; }
void ng_set_roster(unsigned roster) { if (net.state == NG_GUEST) net.roster = roster & 255; }
