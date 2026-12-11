#ifndef NETPLAY_H
#define NETPLAY_H

#include <stdbool.h>
#include <stdint.h>

enum { NET_PLAYERS = 8, NET_PORT_PLAY = 39721, NET_PAYLOAD = 1024 };
enum NetGameStatus { NG_OFF, NG_JOINING, NG_HOST, NG_GUEST, NG_ERROR };
enum { ROOM_COLLISION = 1, ROOM_DAMAGE = 2, ROOM_PUBLIC = 4 };
typedef struct { unsigned capacity, flags; char password[17]; } RoomRules;

bool ng_open(const char *address, int port, uint32_t seed);
bool ng_open_relay(const char *invite, bool host, int port, uint32_t seed);
bool ng_host_room(const char *relay, int port, uint32_t seed);
bool ng_find_room(const char *relay, int port, uint32_t seed);
void ng_rules(const RoomRules *rules, const char *password);
bool ng_reconnecting(void);
const char *ng_invite(void);
void ng_poll(uint32_t now, void (*receive)(int, int, const uint8_t *, int));
void ng_send(int peer, int type, const uint8_t *data, int size);
void ng_close(void);
enum NetGameStatus ng_status(void);
const char *ng_message(void);
unsigned ng_roster(void);
int ng_slot(void);
uint32_t ng_rtt(void);
uint32_t ng_peer_id(int slot);
void ng_set_roster(unsigned roster);

#endif
