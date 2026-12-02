#ifndef MULTI_H
#define MULTI_H

#include "game.h"
#include "netplay.h"

extern bool multi_playing;
extern bool multi_guest;
extern int multi_port;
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
