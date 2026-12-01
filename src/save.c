#include "save.h"
#include "combat.h"
#include "jobs.h"
#include "ped.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOGDI
#define NOUSER
#include <windows.h>
#else
#include <unistd.h>
#endif

// Little-endian words. Floats use IEEE binary32 and the last word checks the payload.
enum { FORMAT, SEED, POS_X, POS_Z, HEADING, HOURS, CASH, HEALTH, ARMOR, MISSIONS, STASHES,
       CAMERA, EQUIPPED, GEAR, SAVE_ID = GEAR + W_COUNT - 1, OLD_WORDS = SAVE_ID + 1,
       GARAGE = SAVE_ID + 1, CHECKSUM = GARAGE + 6, WORDS };
static const uint32_t format_v1 = 0x01504f4f; // "OOP", version 1
static const uint32_t format_v2 = 0x02504f4f;
static const uint32_t format_v3 = 0x03504f4f;
static uint32_t save_id;
static bool new_session = true;
_Static_assert(sizeof(float) == sizeof(uint32_t), "Save format requires 32-bit floats");

bool save_path_default(char *path, size_t capacity)
{
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    const char *suffix = "";
#else
    const char *base = getenv("XDG_DATA_HOME");
    const char *suffix = "";
    if (!base || !*base) { base = getenv("HOME"); suffix = "/.local/share"; }
#endif
    if (!base || !*base) return false;
    char dir[512];
    int n = snprintf(dir, sizeof dir, "%s%s/OutOnParole", base, suffix);
    if (n < 0 || (size_t)n >= sizeof dir || MakeDirectory(dir) != 0) return false;
    n = snprintf(path, capacity, "%s/progress.sav", dir);
    return n >= 0 && (size_t)n < capacity;
}

static uint32_t hash(const unsigned char *p, int size)
{
    uint32_t value = 2166136261u;
    for (int i = 0; i < size; i++) value = (value ^ p[i]) * 16777619u;
    return value;
}

static uint32_t float_bits(float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static float bits_float(uint32_t bits)
{
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static bool valid_garage(const uint32_t *data)
{
    for (int i = 0; i < 6; i += 3)
        if (data[i] && (data[i] > CAR_MODELS || data[i+1] >> 24 > 2 ||
            !isfinite(bits_float(data[i+2])) || bits_float(data[i+2]) <= 0 ||
            bits_float(data[i+2]) > 1000)) return false;
    return true;
}

static bool read_words(const char *path, uint32_t *data, int count)
{
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    unsigned char bytes[WORDS * 4];
    int size = count * 4;
    bool ok = fread(bytes, 1, size, file) == (size_t)size && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    if (!ok) return false;

    memset(data, 0, size);
    for (int i = 0; i < count; i++)
        for (int b = 0; b < 4; b++) data[i] |= (uint32_t)bytes[4*i+b] << (8*b);
    return data[count - 1] == hash(bytes, size - 4);
}

static bool save_read(const char *path, uint32_t seed, uint32_t *data)
{
    memset(data, 0, WORDS * sizeof *data);
    bool modern = read_words(path, data, WORDS) && data[FORMAT] == format_v3 && data[SAVE_ID];
    if (!modern && (!read_words(path, data, OLD_WORDS) || data[FORMAT] == format_v3)) return false;
    if (modern && !valid_garage(data + GARAGE)) return false;
    unsigned cam_mode = data[CAMERA] & 255u;
    unsigned volume = data[FORMAT] == format_v1 ? 10 : data[CAMERA] >> 8;
    if ((!modern && data[FORMAT] != format_v1 && data[FORMAT] != format_v2) ||
        data[SEED] != seed ||
        data[CASH] > INT_MAX || data[HEALTH] == 0 || data[HEALTH] > 100 ||
        data[ARMOR] > 100 || cam_mode >= 3 || volume > 10 ||
        (data[FORMAT] == format_v1 && data[CAMERA] != cam_mode) || data[EQUIPPED] >= W_COUNT) return false;

    float x = bits_float(data[POS_X]), z = bits_float(data[POS_Z]);
    float yaw = bits_float(data[HEADING]), hours = bits_float(data[HOURS]);
    return fabsf(x) <= WORLD_HALF && fabsf(z) <= WORLD_HALF && fabsf(yaw) <= 2 * PI &&
           hours >= 0 && hours < 24;
}

bool save_exists(const char *path, uint32_t seed)
{
    uint32_t data[WORDS];
    return save_read(path, seed, data);
}

bool save_load(const char *path, uint32_t seed)
{
    uint32_t data[WORDS];
    if (!save_read(path, seed, data)) return false;
    new_session = false;
    uint32_t garage[6] = {0};
    save_id = data[FORMAT] == format_v3 ? data[SAVE_ID] : 0;
    if (save_id) memcpy(garage, data + GARAGE, sizeof garage);
    else garage_read(path, seed, garage); // migrate the original per-path record
    garage_restore(garage);
    float x = bits_float(data[POS_X]), z = bits_float(data[POS_Z]);
    float yaw = bits_float(data[HEADING]), hours = bits_float(data[HOURS]);
    Vector3 pos = { x, ground_y(x, z), z };
    if (pos.y < -1) pos = police_pos;
    else world_push(&pos, 0.33f, 1.7f);

    Ped *p = &peds[PLAYER];
    p->pos = pos;
    p->yaw = cam_yaw = yaw;
    p->health = (float)data[HEALTH];
    p->armor = (float)data[ARMOR];
    cash = (int)data[CASH];
    day_hours = hours;
    camera_distance_mode = (int)(data[CAMERA] & 255u);
    audio_volume = data[FORMAT] == format_v1 ? 10 : (int)(data[CAMERA] >> 8);
    missions_restore(data[MISSIONS]);
    stash_restore(data[STASHES]);
    gear_restore(&data[GEAR], data[EQUIPPED]);
    return true;
}

static bool write_words(const char *path, const uint32_t *data, int count)
{
    unsigned char bytes[WORDS * 4];
    int check = count - 1;
    for (int i = 0; i < check; i++)
        for (int b = 0; b < 4; b++) bytes[4*i+b] = (unsigned char)(data[i] >> (8*b));
    uint32_t checksum = hash(bytes, check * 4);
    for (int b = 0; b < 4; b++) bytes[check*4+b] = (unsigned char)(checksum >> (8*b));
    char tmp[1024];
#ifdef _WIN32
    unsigned long pid = GetCurrentProcessId();
#else
    unsigned long pid = (unsigned long)getpid();
#endif
    int len = snprintf(tmp, sizeof tmp, "%s.%lu.tmp", path, pid);
    if (len < 0 || (size_t)len >= sizeof tmp) return false;
    FILE *file = fopen(tmp, "wb");
    if (!file) return false;
    int size = count * 4;
    bool ok = fwrite(bytes, 1, size, file) == (size_t)size;
    ok = fclose(file) == 0 && ok;
#ifdef _WIN32
    if (ok) ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
#else
    if (ok) ok = rename(tmp, path) == 0;
#endif
    if (!ok) remove(tmp);
    return ok;
}

static bool sibling(char out[768], const char *path, const char *ext)
{
    if (!path) return false;
    int n = snprintf(out, 768, "%s.%s", path, ext);
    return n > 0 && n < 768;
}

bool save_write(const char *path, uint32_t seed)
{
    Ped *p = &peds[PLAYER];
    if (!p->used || !isfinite(p->health) || p->health <= 0 || mode == MODE_BUSTED) return false;
    Vector3 pos = p->pos;
    if (!(fabsf(pos.x) <= WORLD_HALF && fabsf(pos.z) <= WORLD_HALF) ||
        ground_y(pos.x, pos.z) < -1) pos = police_pos;
    uint32_t data[WORDS] = {
        [FORMAT] = format_v3, [SEED] = seed, [POS_X] = float_bits(pos.x), [POS_Z] = float_bits(pos.z),
        [HEADING] = float_bits(isfinite(p->yaw) ? remainderf(p->yaw, 2 * PI) : 0),
        [HOURS] = float_bits(Clamp(day_hours, 0, 23.999f)), [CASH] = cash > 0 ? (uint32_t)cash : 0,
        [HEALTH] = (uint32_t)Clamp(ceilf(p->health), 1, 100),
        [ARMOR] = isfinite(p->armor) ? (uint32_t)Clamp(p->armor, 0, 100) : 0,
        [MISSIONS] = missions_completed(), [STASHES] = stash_mask(),
        [CAMERA] = (uint32_t)camera_distance_mode | (uint32_t)audio_volume << 8, [EQUIPPED] = (uint32_t)p->weapon,
    };
    data[SAVE_ID] = save_id;
    if (!data[SAVE_ID]) {
        data[SAVE_ID] = (uint32_t)time(NULL) ^ (uint32_t)(GetTime() * 1000000) ^ rnd();
        if (!data[SAVE_ID]) data[SAVE_ID] = 1;
    }
    gear_snapshot(&data[GEAR]);
    garage_snapshot(data + GARAGE);
    if (!write_words(path, data, WORDS)) return false;
    save_id = data[SAVE_ID];
    new_session = false;
    char marker[768];
    if (sibling(marker, path, "respawn")) remove(marker);
    return true;
}

static uint32_t checkpoint(const char *path)
{
    uint32_t data[WORDS];
    return read_words(path, data, WORDS) || read_words(path, data, OLD_WORDS) ? data[SAVE_ID] : 0;
}

void save_new_session(void)
{
    save_id = 0;
    new_session = true;
    garage_restore((uint32_t[6]){0});
}

bool save_incident(const char *path, uint32_t seed, int outcome, int balance)
{
    char marker[768];
    uint32_t data[6] = {0x3152534f, seed, (uint32_t)outcome, (uint32_t)balance, 0};
    if (!sibling(marker, path, "respawn")) return false;
    if (new_session && save_exists(path, seed)) return false;
    data[4] = checkpoint(path);
    return write_words(marker, data, 6);
}

bool save_recovery(const char *path, uint32_t seed, int *outcome, int *balance)
{
    char marker[768];
    uint32_t data[6];
    if (!sibling(marker, path, "respawn") || !read_words(marker, data, 6) ||
        data[0] != 0x3152534f || data[1] != seed ||
        (data[2] != MODE_DEAD && data[2] != MODE_BUSTED) ||
        data[3] > INT_MAX || data[4] != checkpoint(path)) return false;
    *outcome = (int)data[2];
    *balance = (int)data[3];
    return true;
}

bool settings_load(const char *path, bool legacy, int *w, int *h, bool *fullscreen)
{
    char name[768];
    uint32_t data[11];
    if (!sibling(name, path, "cfg") ||
        !((read_words(name, data, 11) && data[0] == 0x3243464f) ||
          (legacy && read_words(name, data, 7) && data[0] == 0x3143464f)) ||
        data[1] > 10 || data[2] > 10 ||
        data[3] > 10 || data[4] > 2 || data[5] > 2) return false;
    audio_volume = (int)data[1];
    vehicle_volume = (int)data[2];
    effects_volume = (int)data[3];
    render_quality = (int)data[4];
    camera_distance_mode = (int)data[5];
    if (data[0] == 0x3243464f && data[6] >= 480 && data[6] <= 7680 &&
        data[7] >= 270 && data[7] <= 4320 && data[8] <= 1 && data[9] <= 1) {
        *w = (int)data[6]; *h = (int)data[7];
        *fullscreen = data[8];
        show_fps = data[9];
    }
    return true;
}

void settings_write(const char *path, int w, int h, bool fullscreen)
{
    char name[768];
    uint32_t old[11], data[11] = {0x3243464f, audio_volume, vehicle_volume, effects_volume,
                                render_quality, camera_distance_mode, w, h, fullscreen, show_fps};
    static uint32_t last[10];
    if (!memcmp(last, data, sizeof last)) return;
    if (sibling(name, path, "cfg") &&
        ((read_words(name, old, 11) && !memcmp(old, data, sizeof last)) || write_words(name, data, 11)))
        memcpy(last, data, sizeof last);
}

bool garage_read(const char *path, uint32_t seed, uint32_t data[6])
{
    char name[768];
    uint32_t record[9];
    if (!sibling(name, path, "garage")) return false;
    FILE *file = fopen(name, "rb");
    if (!file) return !FileExists(name);
    fclose(file);
    if (!read_words(name, record, 9) || record[0] != 0x3147524f || record[1] != seed) return false;
    if (!valid_garage(record + 2)) return false;
    memcpy(data, record + 2, 6 * sizeof(uint32_t));
    return true;
}

bool garage_write(const char *path, uint32_t seed, const uint32_t data[6])
{
    // An unsaved game owns its inventory in memory until the first checkpoint.
    if (new_session) return true;
    uint32_t record[WORDS];
    if (!path || !save_read(path, seed, record)) return false;
    if (record[FORMAT] == format_v3) {
        if (record[SAVE_ID] != save_id) return false;
    } else {
        if (save_id) return false;
        record[FORMAT] = format_v3;
        // Keep legacy recovery linked when migrating the checkpoint.
        if (!record[SAVE_ID]) record[SAVE_ID] = 1;
    }
    memcpy(record + GARAGE, data, 6 * sizeof(uint32_t));
    if (!write_words(path, record, WORDS)) return false;
    save_id = record[SAVE_ID];
    return true;
}

int export_cooldown(const char *path, bool start)
{
    char name[768];
    uint32_t data[3], now = (uint32_t)time(NULL);
    if (!sibling(name, path, "export")) return start ? -1 : 0;
    if (start) return write_words(name, (uint32_t[3]){0x3158504f, now + 45}, 3) ? 45 : -1;
    if (!read_words(name, data, 3) || data[0] != 0x3158504f || data[1] <= now) return 0;
    return (int)fminf(45, data[1] - now);
}
