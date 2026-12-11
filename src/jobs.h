#ifndef JOBS_H
#define JOBS_H

// shared between jobs.c and missions.c

#include "game.h"

Vector3 export_pos(void);
Vector3 walt_pos(void);
bool curb_spot(Vector3 near, Vector3 *spot, float *yaw);   // a parking spot on the kerb of the nearest street
bool mission_owns_car(int ci);                              // missions.c: the export yard leaves these alone
unsigned missions_completed(void);
void missions_restore(unsigned completed);
const char *missions_coop_state(Vector3 *point, int *kind);
void missions_coop_view(Vector3 point, int kind, const char *objective);
void missions_coop_reward(unsigned mission);
uint32_t stash_mask(void);
void stash_restore(uint32_t mask);
void jobs_reset(void);
void garage_init(const char *path, uint32_t seed);
void garage_restore(const uint32_t data[6]);
void garage_snapshot(uint32_t data[6]);
bool garage_tick(const Input *in);
bool garage_open(void);
int garage_view(int *row, bool *listing, Color paints[2], char entries[2][32]);

#endif
