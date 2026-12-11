#ifndef MULTI_H
#define MULTI_H

#include "game.h"
#include "netplay.h"

extern bool multi_playing;
extern bool multi_guest;
extern int multi_port;
enum { MULTI_NAME = 16, MULTI_COLORS = 8 };
typedef struct {
    char name[MULTI_NAME];
    uint8_t outfit, skin;
} MultiProfile;
extern MultiProfile multi_profile;
extern RoomRules multi_rules;
extern char multi_relay[16], multi_join_password[17];
unsigned multi_room_capacity(void);
void multi_profile_path(const char *settings);
void multi_profile_save(void);
const MultiProfile *multi_profile_at(int slot);
void multi_palette(const MultiProfile *profile, Color *palette);
bool multi_create_room(uint32_t seed);
bool multi_find_room(uint32_t seed);
bool multi_ride(void);
void multi_leave_ride(void);
bool multi_player_push(Vector3 *p);
bool multi_collisions(void);
bool multi_mission_near(Vector3 pos, float range);
void multi_mission_finish(unsigned mission);
void multi_fire(Vector3 from, Vector3 direction, float range);
bool hud_character_preview(void);
bool multi_open(const char *address, uint32_t seed);
bool multi_open_relay(const char *invite, bool host, uint32_t seed);
void multi_close(void);
void multi_frame(void);
bool multi_ready(void);
void multi_enter(void);
void multi_vehicle(void);
bool multi_pose(int slot, Vector3 *pos, float *yaw, int *anim, float *phase, bool *driving);
Vector3 multi_traffic_focus(Vector3 self, unsigned tick);
bool multi_traffic_near(Vector3 pos);

#endif
