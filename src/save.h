#ifndef OOP_SAVE_H
#define OOP_SAVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool save_path_default(char *path, size_t capacity);
bool save_load(const char *path, uint32_t seed);
bool save_exists(const char *path, uint32_t seed);
bool save_write(const char *path, uint32_t seed);
bool save_incident(const char *path, uint32_t seed, int outcome, int balance);
bool save_recovery(const char *path, uint32_t seed, int *outcome, int *balance);
bool settings_load(const char *path, bool legacy, int *w, int *h, bool *fullscreen);
void settings_write(const char *path, int w, int h, bool fullscreen);
bool garage_read(const char *path, uint32_t seed, uint32_t data[6]);
bool garage_write(const char *path, uint32_t seed, const uint32_t data[6]);
void save_new_session(void);
int export_cooldown(const char *path, bool start);

#endif
