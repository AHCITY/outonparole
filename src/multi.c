#include "multi.h"
#include "jobs.h"
#include "ped.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROSTER = 16, PLAYER_STATE, TRAFFIC, PROFILE, ROOM_STATE, SHOT,
       STEP_MS = 50, FRAME_SIZE = 32, PAGE = 24, HISTORY = 6, MEMBER_SIZE = 36, META_HEADER = 86 };
enum { DRIVING = 128, RIDER = 64, HEADLIGHT = 1, BRAKING = 2, SIREN = 4 };

typedef struct {
    Vector3 pos, vel;
    Quaternion rot;
    Color color;
    float phase;
    uint8_t model, flags;
    uint32_t car_id;
} Pose;

typedef struct {
    Pose samples[HISTORY], shown;
    uint32_t stamp[HISTORY], identity;
    unsigned n;
    bool visible;
} Track;

static Track people[NET_PLAYERS], personal[NET_PLAYERS], traffic[ROAD_CARS];
static uint32_t now, send_at, state_seq, roster_seq, page_seq[ROAD_CARS / PAGE];
static double last_roster, skew;
static uint32_t clock_seen;
static bool host_started, trace, have_clock;
static float jitter, interpolation_ms, next_car;
static int summon = -1, last_owned = -1;
static uint32_t last_owned_serial, attached_car;
static unsigned previous_mask;
bool multi_playing, multi_guest;
int multi_port = NET_PORT_PLAY;
MultiProfile multi_profile = {"Player", 0, 3};
RoomRules multi_rules = {NET_PLAYERS, 0, ""};
char multi_relay[16], multi_join_password[17];
static unsigned guest_capacity = NET_PLAYERS;
unsigned multi_room_capacity(void) { return ng_status() == NG_GUEST ? guest_capacity : multi_rules.capacity; }
static char profile_path[768];
static MultiProfile profiles[NET_PLAYERS];
static uint32_t profile_id[NET_PLAYERS], member_id[NET_PLAYERS];
static uint32_t meta_stamp, next_profile;
static uint32_t seat_id[NET_PLAYERS], requested[NET_PLAYERS], wanted_car, wanted_until, granted_car;
static uint32_t damage_total[NET_PLAYERS], damage_seen, awarded[NET_PLAYERS], reward_seen;
static uint32_t shot_id, shot_received[NET_PLAYERS], shot_at[NET_PLAYERS], shot_until;
static uint8_t pending_shot[18];
static int active_room_flags;
static bool meta_valid, reconnect_logged;

static MultiProfile clean_profile(MultiProfile p)
{
    p.name[MULTI_NAME - 1] = 0;
    for (int i = 0; p.name[i]; i++) {
        unsigned char c = (unsigned char)p.name[i];
        if (!(c == ' ' || c == '-' || c == '_' || (c >= '0' && c <= '9') ||
              (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) p.name[i] = '_';
    }
    if (!p.name[0]) memcpy(p.name, "Player", 7);
    p.outfit %= MULTI_COLORS;
    p.skin %= MULTI_COLORS;
    return p;
}

void multi_profile_path(const char *settings)
{
    const char *relay = getenv("OOP_RELAY");
#ifdef OOP_DEFAULT_RELAY
    if (!relay) relay = OOP_DEFAULT_RELAY;
#endif
    if (settings && snprintf(profile_path, sizeof profile_path, "%s.profile", settings) < (int)sizeof profile_path) {
        FILE *in = fopen(profile_path, "rb");
        MultiProfile p;
        char address[sizeof multi_relay];
        if (in) {
            if (fgetc(in) == 1 && fread(&p, 1, sizeof p, in) == sizeof p &&
                fread(address, 1, sizeof address, in) == sizeof address) {
                multi_profile = clean_profile(p);
                memcpy(multi_relay, address, sizeof multi_relay);
                multi_relay[sizeof multi_relay - 1] = 0;
            }
            fclose(in);
        }
    } else profile_path[0] = 0;
    if (relay) snprintf(multi_relay, sizeof multi_relay, "%s", relay);
}

void multi_profile_save(void)
{
    multi_profile = clean_profile(multi_profile);
    if (!profile_path[0]) return;
    FILE *out = fopen(profile_path, "wb");
    if (!out) return;
    fputc(1, out);
    fwrite(&multi_profile, 1, sizeof multi_profile, out);
    fwrite(multi_relay, 1, sizeof multi_relay, out);
    fclose(out);
}

const MultiProfile *multi_profile_at(int slot)
{
    static const MultiProfile unknown = {"Player", 0, 3};
    if (slot == ng_slot()) return &multi_profile;
    if (slot < 0 || slot >= NET_PLAYERS || !profile_id[slot]) return &unknown;
    uint32_t identity = ng_status() == NG_HOST ? ng_peer_id(slot) : people[slot].identity;
    return identity && identity != profile_id[slot] ? &unknown : &profiles[slot];
}

void multi_palette(const MultiProfile *profile, Color *pal)
{
    static const Color shirts[MULTI_COLORS] = {
        {200,66,44,255}, {78,139,202,255}, {70,156,113,255}, {217,174,56,255},
        {141,88,176,255}, {217,222,222,255}, {52,58,67,255}, {96,150,150,255}
    };
    static const Color skin[MULTI_COLORS] = {
        {244,213,179,255}, {225,185,149,255}, {207,154,113,255}, {185,128,91,255},
        {154,100,73,255}, {126,79,60,255}, {99,63,53,255}, {74,43,34,255}
    };
    pal[R_SHIRT] = shirts[profile->outfit % MULTI_COLORS];
    pal[R_SKIN] = skin[profile->skin % MULTI_COLORS];
}

static void put16(uint8_t *p, unsigned n) { p[0] = n; p[1] = n >> 8; }
static unsigned get16(const uint8_t *p) { return p[0] | ((unsigned)p[1] << 8); }
static void put32(uint8_t *p, uint32_t n) { put16(p, n); put16(p + 2, n >> 16); }
static uint32_t get32(const uint8_t *p) { return get16(p) | ((uint32_t)get16(p + 2) << 16); }

static int quant(float v, float scale)
{
    if (!isfinite(v)) return 0;
    return (int)roundf(Clamp(v * scale, -32767, 32767));
}

static void putvec(uint8_t *p, Vector3 v, float scale)
{
    put16(p, quant(v.x, scale)); put16(p + 2, quant(v.y, scale)); put16(p + 4, quant(v.z, scale));
}

static Vector3 getvec(const uint8_t *p, float step)
{
    return (Vector3){ (int16_t)get16(p) * step, (int16_t)get16(p + 2) * step, (int16_t)get16(p + 4) * step };
}

static void encode(uint8_t *p, const Pose *a)
{
    putvec(p, a->pos, 20);
    putvec(p + 6, a->vel, 100);
    putvec(p + 12, (Vector3){a->rot.x, a->rot.y, a->rot.z}, 32767);
    put16(p + 18, quant(a->rot.w, 32767));
    p[20] = a->color.r; p[21] = a->color.g; p[22] = a->color.b;
    p[23] = a->model; p[24] = a->flags;
    put16(p + 25, quant(a->phase, 1024));
    put32(p + 27, a->car_id);
    p[31] = 0;
}

static bool decode(Pose *a, const uint8_t *p, bool vehicle)
{
    a->pos = getvec(p, .05f);
    a->vel = getvec(p + 6, .01f);
    Vector3 axis = getvec(p + 12, 1.f / 32767);
    a->rot = (Quaternion){axis.x, axis.y, axis.z, (int16_t)get16(p + 18) / 32767.f};
    float len = QuaternionLength(a->rot);
    a->car_id = get32(p + 27);
    a->color = (Color){p[20], p[21], p[22], 255};
    a->model = p[23]; a->flags = p[24]; a->phase = get16(p + 25) / 1024.f;
    return len > .8f && len < 1.2f && fabsf(a->pos.x) < 1100 && fabsf(a->pos.z) < 1100 &&
           fabsf(a->pos.y) < 250 && Vector3LengthSqr(a->vel) < 110 * 110 &&
           (vehicle || (a->flags & DRIVING) ? a->model < CAR_MODELS : a->model < A_COUNT);
}

static Pose car_pose(const Car *c)
{
    return (Pose){c->pos, c->vel, c->rot, c->paint, 0, c->model,
                  (c->lights ? HEADLIGHT : 0) | (c->brake > .1f ? BRAKING : 0) | (c->siren ? SIREN : 0)};
}

static Pose player_pose(void)
{
    const Ped *p = &peds[PLAYER];
    if (p->car >= 0 && cars[p->car].used) {
        Pose a = car_pose(&cars[p->car]);
        a.flags |= DRIVING;
        a.car_id = p->seat == 1 ? granted_car :
            (cars[p->car].serial & UINT32_C(0x0fffffff)) | ((uint32_t)ng_slot() << 28);
        if (p->seat == 1) a.flags |= RIDER;
        return a;
    }
    const Clip *clip = &clips[p->anim];
    float duration = clip->fps > 0 ? clip->frames / clip->fps : 0;
    float phase = duration > 0 ? (clip->loop ? fmodf(p->anim_t, duration) : fminf(p->anim_t, duration)) : 0;
    return (Pose){p->pos, p->vel, QuaternionFromAxisAngle((Vector3){0,1,0}, p->yaw),
                  WHITE, phase, p->anim, 0};
}

static void record(Track *t, const Pose *a, uint32_t stamp, uint32_t identity)
{
    bool same_entity = t->n && t->identity == identity;
    int32_t elapsed = same_entity ? (int32_t)(stamp - t->stamp[t->n - 1]) : 1;
    if (elapsed < 0) return;
    bool continuous = same_entity && t->samples[t->n - 1].car_id == a->car_id &&
                      Vector3DistanceSqr(t->samples[t->n - 1].pos, a->pos) <= 20 * 20;
    if (continuous && elapsed == 0) { t->samples[t->n - 1] = *a; return; }
    if (!continuous) {
        t->n = 0;
        t->shown = *a;
        t->identity = identity;
    }
    if (t->n == HISTORY) {
        memmove(t->samples, t->samples + 1, (HISTORY - 1) * sizeof *t->samples);
        memmove(t->stamp, t->stamp + 1, (HISTORY - 1) * sizeof *t->stamp);
        t->n--;
    }
    t->samples[t->n] = *a;
    t->stamp[t->n++] = stamp;
}

static void playback(Track *t, uint32_t at)
{
    if (!t->n) { t->visible = false; return; }
    unsigned upper = 0;
    while (upper < t->n && (int32_t)(at - t->stamp[upper]) > 0) upper++;
    if (!upper || upper == t->n) {
        unsigned i = upper ? t->n - 1 : 0;
        t->shown = t->samples[i];
        if (upper) {
            float horizon = (uint32_t)(at - t->stamp[i]) * .001f;
            t->shown.pos = Vector3Add(t->shown.pos, Vector3Scale(t->shown.vel, fminf(horizon, .10f)));
            if (horizon >= .10f) t->shown.vel = (Vector3){0};
        }
    } else {
        const Pose *a = &t->samples[upper - 1], *b = &t->samples[upper];
        float mix = (uint32_t)(at - t->stamp[upper - 1]) / (float)(t->stamp[upper] - t->stamp[upper - 1]);
        t->shown = mix < .5f ? *a : *b;
        float t2 = mix * mix, t3 = t2 * mix;
        float seconds = (t->stamp[upper] - t->stamp[upper - 1]) * .001f;
        Vector3 linear = Vector3Lerp(a->pos, b->pos, mix);
        Vector3 tangents = Vector3Add(Vector3Scale(a->vel, (t3 - 2*t2 + mix) * seconds),
                                     Vector3Scale(b->vel, (t3 - t2) * seconds));
        Vector3 spline = Vector3Add(Vector3Lerp(a->pos, b->pos, 3*t2 - 2*t3), tangents);
        t->shown.pos = Vector3DistanceSqr(spline, linear) < .16f ? spline : linear;
        t->shown.vel = Vector3Lerp(a->vel, b->vel, mix);
        t->shown.rot = QuaternionSlerp(a->rot, b->rot, mix);
        if (!(b->flags & DRIVING) && a->model == b->model) {
            const Clip *clip = &clips[b->model];
            float duration = clip->fps > 0 ? clip->frames / clip->fps : 0;
            float end = b->phase;
            if (clip->loop && duration > 0 && end < a->phase) end += duration;
            float phase = Lerp(a->phase, end, mix);
            t->shown.phase = clip->loop && duration > 0 ? fmodf(phase, duration) : phase;
        }
    }
    t->visible = true;
}

// The host owns seat leases. A lease references one vehicle and its current driver.
static bool driver_pose(uint32_t car, Pose *out)
{
    if (!car) return false;
    unsigned slot = car >> 28;
    if (slot >= NET_PLAYERS) return false;
    if (!slot) {
        *out = player_pose();
    } else {
        Track *driver = &people[slot];
        if (!(ng_roster() & (1u << slot)) || !driver->n ||
            driver->identity != ng_peer_id(slot) || now - driver->stamp[driver->n - 1] > 1600) return false;
        *out = driver->samples[driver->n - 1];
    }
    return !(out->flags & RIDER) && (out->flags & DRIVING) && out->car_id == car;
}

static bool seat_available(int slot, uint32_t car, Vector3 from)
{
    Pose driver;
    if (!driver_pose(car, &driver) || (car >> 28) == (unsigned)slot ||
        Vector3DistanceSqr(from, driver.pos) > 5.5f * 5.5f || Vector3LengthSqr(driver.vel) > 100) return false;
    for (int i = 0; i < NET_PLAYERS; i++)
        if (i != slot && seat_id[i] == car) return false;
    return true;
}

static int car_index(uint32_t id)
{
    unsigned owner = id >> 28;
    if (owner && owner < NET_PLAYERS) {
        int i = PEER_CARS + (int)owner;
        return cars[i].used && cars[i].serial == id ? i : -1;
    }
    for (int i = 0; i < ROAD_CARS; i++)
        if (cars[i].used && cars[i].serial == id) return i;
    return -1;
}

static Pose personal_pose(const Pose *player)
{
    const Ped *p = &peds[PLAYER];
    if (p->car >= ROAD_CARS && p->car < PEER_CARS && p->seat == 0 &&
        cars[p->car].used && cars[p->car].driver == PLAYER) {
        last_owned = p->car;
        last_owned_serial = cars[last_owned].serial;
    }
    if (last_owned < 0 || !cars[last_owned].used || cars[last_owned].serial != last_owned_serial) return (Pose){0};
    Pose a = car_pose(&cars[last_owned]);
    a.car_id = (last_owned_serial & UINT32_C(0x0fffffff)) | ((uint32_t)ng_slot() << 28);
    if (player->car_id == a.car_id && (player->flags & DRIVING) && !(player->flags & RIDER))
        a.flags |= DRIVING;
    return a;
}

static void sync_rider(void)
{
    Ped *p = &peds[PLAYER];
    int car = granted_car ? car_index(granted_car) : -1;
    if (car >= 0 && p->health > 0 && (p->car < 0 || p->seat == 1)) {
        if (p->car != car || attached_car != granted_car) {
            p->car = -1;
            ped_board_passenger(car);
        }
        attached_car = granted_car;
    } else if (p->car >= 0 && p->seat == 1) {
        if (cars[p->car].used && cars[p->car].serial == attached_car) ped_exit_car(PLAYER, false);
        else {
            p->car = -1;
            p->state = PS_IDLE;
            p->vel = (Vector3){0};
            world_push(&p->pos, .32f, 1.75f);
        }
        attached_car = 0;
        p->seat = 0;
    }
}

bool multi_ride(void)
{
    if (!multi_playing || ng_reconnecting()) return false;
    Ped *p = &peds[PLAYER];
    int nearest = -1;
    float best = 4.4f * 4.4f;
    for (int i = 0; i < NET_PLAYERS; i++) {
        Track *t = &people[i];
        if (!t->visible || !(t->shown.flags & DRIVING) || (t->shown.flags & RIDER)) continue;
        float d = Vector3DistanceSqr(t->shown.pos, p->pos);
        if (d < best) { best = d; nearest = i; }
    }
    if (nearest < 0) return false;
    uint32_t car = people[nearest].shown.car_id;
    if (!multi_guest) {
        if (!seat_available(0, car, p->pos)) { hud_msg("Passenger seat unavailable", 2); return true; }
        seat_id[0] = granted_car = car;
        sync_rider();
    } else {
        wanted_car = car;
        wanted_until = now + 1800;
        hud_msg("Requesting passenger seat", 1.2f);
    }
    return true;
}

void multi_leave_ride(void)
{
    wanted_car = granted_car = 0;
    if (!multi_guest) seat_id[0] = 0;
    sync_rider();
}

bool multi_collisions(void)
{
    return multi_playing && (active_room_flags & ROOM_COLLISION) != 0;
}

bool multi_player_push(Vector3 *p)
{
    if (!multi_collisions()) return false;
    bool hit = false;
    for (int i = 0; i < NET_PLAYERS; i++) {
        Track *t = &people[i];
        if (!t->visible || (t->shown.flags & DRIVING) || fabsf(p->y - t->shown.pos.y) > 1.25f) continue;
        Vector3 d = Vector3Subtract(*p, t->shown.pos);
        d.y = 0;
        float l2 = Vector3LengthSqr(d);
        if (l2 >= .64f * .64f) continue;
        if (l2 < .00001f) d = (Vector3){ng_slot() > i ? 1 : -1, 0, 0};
        d = Vector3Scale(Vector3Normalize(d), .64f);
        p->x = t->shown.pos.x + d.x;
        p->z = t->shown.pos.z + d.z;
        hit = true;
    }
    return hit;
}

bool multi_mission_near(Vector3 pos, float range)
{
    if (!multi_playing || ng_status() != NG_HOST) return false;
    for (int i = 1; i < NET_PLAYERS; i++)
        if (people[i].visible && Vector3DistanceSqr(pos, people[i].shown.pos) <= range * range) return true;
    return false;
}

void multi_mission_finish(unsigned mission)
{
    if (!multi_playing || ng_status() != NG_HOST || mission >= 5) return;
    uint32_t mission_vehicle = player_pose().car_id;
    for (int i = 1; i < NET_PLAYERS; i++) {
        bool passenger = mission_vehicle && seat_id[i] == mission_vehicle;
        if (people[i].visible && (passenger ||
            Vector3DistanceSqr(people[i].shown.pos, peds[PLAYER].pos) < 100 * 100))
            awarded[i] |= 1u << mission;
    }
}

static void resolve_shot(int slot, const uint8_t *p)
{
    if (!(active_room_flags & ROOM_DAMAGE)) return;
    uint32_t id = get32(p);
    if (!id || (int32_t)(id - shot_received[slot]) <= 0 || now - shot_at[slot] < 70) return;
    Vector3 from = getvec(p + 4, .05f), direction = getvec(p + 10, 1.f / 32767);
    Vector3 feet = slot ? people[slot].shown.pos : peds[PLAYER].pos;
    if ((slot && (!people[slot].visible || (people[slot].shown.flags & DRIVING))) ||
        Vector3DistanceSqr(from, feet) > 12 || Vector3LengthSqr(direction) < .9f) return;
    shot_received[slot] = id;
    shot_at[slot] = now;
    direction = Vector3Normalize(direction);
    float range = fminf(get16(p + 16) * .1f, 100);
    Hit hit;
    if (world_ray(from, direction, range, &hit)) range = hit.t;
    int target = -1;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (i == slot || (i && (!people[i].visible || (people[i].shown.flags & DRIVING))) ||
            (!i && peds[PLAYER].car >= 0)) continue;
        Vector3 aim = i ? people[i].shown.pos : peds[PLAYER].pos;
        aim.y += 1.15f;
        Vector3 delta = Vector3Subtract(aim, from);
        float along = Vector3DotProduct(direction, delta);
        if (along <= 0 || along >= range ||
            Vector3LengthSqr(Vector3Subtract(delta, Vector3Scale(direction, along))) > .55f * .55f) continue;
        range = along;
        target = i;
    }
    if (target == 0) ped_damage(PLAYER, 18, (Vector3){0}, -1, W_FIST);
    else if (target > 0) damage_total[target] += 18;
}

void multi_fire(Vector3 from, Vector3 direction, float range)
{
    if (!multi_playing || !(active_room_flags & ROOM_DAMAGE) || peds[PLAYER].car >= 0) return;
    put32(pending_shot, ++shot_id);
    putvec(pending_shot + 4, from, 20);
    putvec(pending_shot + 10, direction, 32767);
    put16(pending_shot + 16, quant(range, 10));
    if (multi_guest) {
        ng_send(0, SHOT, pending_shot, sizeof pending_shot);
        shot_until = now + 220;
    } else resolve_shot(0, pending_shot);
}

static void ingest(int slot, int type, const uint8_t *p, int n)
{
    if (ng_status() == NG_HOST) {
        uint32_t id = ng_peer_id(slot);
        if (member_id[slot] != id) {
            member_id[slot] = id;
            profile_id[slot] = awarded[slot] = damage_total[slot] = shot_received[slot] = shot_at[slot] = 0;
            seat_id[slot] = requested[slot] = 0;
            personal[slot].n = people[slot].n = 0;
        }
    }
    if (ng_status() == NG_HOST && type == PROFILE && n == sizeof(MultiProfile)) {
        MultiProfile profile;
        memcpy(&profile, p, sizeof profile);
        uint32_t id = ng_peer_id(slot);
        profiles[slot] = clean_profile(profile);
        profile_id[slot] = id;
        return;
    }
    if (ng_status() == NG_HOST && type == SHOT && n == sizeof pending_shot && host_started) {
        if (profile_id[slot] == ng_peer_id(slot)) resolve_shot(slot, p);
        return;
    }
    if (ng_status() == NG_HOST && type == PLAYER_STATE && n == 8 + 2 * FRAME_SIZE && host_started) {
        Pose a;
        unsigned id = ng_peer_id(slot);
        if (!decode(&a, p + 4, false)) return;
        uint32_t seq = get32(p);
        Track *t = &people[slot];
        // Client sequence is kept separate from the host interpolation timestamp.
        static uint32_t old_seq[NET_PLAYERS], old_id[NET_PLAYERS];
        if (old_id[slot] == id && (int32_t)(seq - old_seq[slot]) <= 0) return;
        bool new_peer = old_id[slot] != id;
        old_seq[slot] = seq; old_id[slot] = id;
        if (new_peer) seat_id[slot] = requested[slot] = 0;
        // A guest may publish only its own drive pose. Seats are assigned here.
        if ((a.flags & DRIVING) && !(a.flags & RIDER) &&
            (!a.car_id || a.car_id >> 28 != (unsigned)slot)) return;
        uint32_t want = get32(p + 4 + FRAME_SIZE);
        if (!want || seat_id[slot] != want) seat_id[slot] = 0;
        if (want != requested[slot] && want && !(a.flags & DRIVING) && seat_available(slot, want, a.pos))
            seat_id[slot] = want;
        requested[slot] = want;
        if (seat_id[slot]) {
            if (driver_pose(seat_id[slot], &a)) a.flags |= RIDER;
            else seat_id[slot] = 0;
        } else if (a.flags & RIDER) return;
        record(t, &a, now, id);
        Pose car;
        if (decode(&car, p + 8 + FRAME_SIZE, true) && car.car_id &&
            car.car_id >> 28 == (unsigned)slot)
            record(&personal[slot], &car, now, car.car_id);
        else personal[slot].n = 0;
        return;
    }
    if (ng_status() != NG_GUEST || n < 4) return;
    uint32_t stamp = get32(p);
    if (type == ROOM_STATE && n == META_HEADER + NET_PLAYERS * MEMBER_SIZE) {
        if (meta_valid && (int32_t)(stamp - meta_stamp) <= 0) return;
        meta_stamp = stamp;
        meta_valid = true;
        active_room_flags = p[4] & (ROOM_COLLISION | ROOM_DAMAGE | ROOM_PUBLIC);
        guest_capacity = p[5] >= 2 && p[5] <= NET_PLAYERS ? p[5] : NET_PLAYERS;
        for (int i = 0; i < NET_PLAYERS; i++) {
            const uint8_t *q = p + META_HEADER + i * MEMBER_SIZE;
            profile_id[i] = get32(q);
            MultiProfile profile;
            memcpy(&profile, q + 4, sizeof profile);
            profiles[i] = clean_profile(profile);
            if (i == ng_slot() && multi_playing) {
                uint32_t total = get32(q + 24);
                if (total > damage_seen) ped_damage(PLAYER, fminf(total - damage_seen, 100), (Vector3){0}, -1, W_FIST);
                damage_seen = total;
                unsigned grants = q[28] & ~reward_seen;
                for (unsigned j = 0; j < 5; j++) if (grants & (1u << j)) missions_coop_reward(j);
                reward_seen |= grants;
            }
        }
        if (multi_playing) {
            char objective[72];
            memcpy(objective, p + 14, sizeof objective);
            objective[sizeof objective - 1] = 0;
            missions_coop_view(getvec(p + 8, .05f), p[6], objective);
        }
        return;
    }
    if (type == ROSTER && n == 8 + NET_PLAYERS * (6 + 2 * FRAME_SIZE)) {
        if (last_roster && (int32_t)(stamp - roster_seq) <= 0) return;
        roster_seq = stamp;
        last_roster = GetTime();
        host_started = p[4] != 0;
        ng_set_roster(p[7]);
        int32_t measured = (int32_t)(now - stamp);
        if (!have_clock) { skew = measured; have_clock = true; }
        else {
            float err = measured - (int32_t)skew;
            skew += err < 0 ? err * .44 : err * .028;
            jitter = Lerp(jitter, fminf(fabsf(err), 100), .10f);
        }
        clock_seen = stamp;
        interpolation_ms = Lerp(interpolation_ms, 84 + fminf(jitter * 1.3f, 68), .12f);
        if (multi_playing) {
            float hrs = get16(p + 5) / 2000.f;
            if (hrs < 24) day_hours = hrs;
        }
        for (int i = 0; i < NET_PLAYERS; i++) {
            const uint8_t *q = p + 8 + i * (6 + 2 * FRAME_SIZE);
            Pose a;
            uint32_t id = get32(q);
            bool valid = id && decode(&a, q + 6, false);
            if (i == ng_slot()) {
                granted_car = valid && (a.flags & RIDER) && a.car_id == wanted_car ? a.car_id : 0;
            } else if (valid) record(&people[i], &a, stamp - get16(q + 4), id);
            else people[i].n = 0;
            Pose car;
            if (id && i != ng_slot() && decode(&car, q + 6 + FRAME_SIZE, true) &&
                car.car_id && car.car_id >> 28 == (unsigned)i)
                record(&personal[i], &car, stamp - get16(q + 4), car.car_id);
            else personal[i].n = 0;
        }
    }
    if (type == TRAFFIC && n >= 6 && p[4] < ROAD_CARS / PAGE && p[5] <= PAGE && n == 6 + p[5] * (5 + FRAME_SIZE)) {
        int page = p[4];
        if (page_seq[page] && (int32_t)(stamp - page_seq[page]) <= 0) return;
        page_seq[page] = stamp;
        uint32_t mask = 0;
        for (int i = 0; i < p[5]; i++) {
            const uint8_t *q = p + 6 + i * (5 + FRAME_SIZE);
            int index = q[0];
            Pose a;
            if (index >= PAGE || !get32(q + 1) || !decode(&a, q + 5, true)) continue;
            mask |= 1u << index;
            record(&traffic[page * PAGE + index], &a, stamp, get32(q + 1));
        }
        for (int i = 0; i < PAGE; i++)
            if (!(mask & (1u << i))) traffic[page * PAGE + i].n = 0;
    }
}

static void snapshots(void)
{
    if (ng_status() == NG_GUEST) {
        if ((int32_t)(now - next_profile) >= 0) {
            MultiProfile profile = clean_profile(multi_profile);
            ng_send(0, PROFILE, (const uint8_t *)&profile, sizeof profile);
            next_profile = now + 1200;
        }
        if (!multi_playing) return;
        if (!granted_car && wanted_car && (int32_t)(now - wanted_until) >= 0) {
            wanted_car = 0;
            hud_msg("Passenger seat unavailable", 2);
        }
        if (shot_until && (int32_t)(shot_until - now) > 0)
            ng_send(0, SHOT, pending_shot, sizeof pending_shot);
        uint8_t p[8 + 2 * FRAME_SIZE];
        Pose a = player_pose();
        put32(p, ++state_seq);
        encode(p + 4, &a);
        put32(p + 4 + FRAME_SIZE, wanted_car);
        Pose car = personal_pose(&a);
        encode(p + 8 + FRAME_SIZE, &car);
        ng_send(0, PLAYER_STATE, p, sizeof p);
        return;
    }
    unsigned mask = ng_roster();
    uint8_t roster[8 + NET_PLAYERS * (6 + 2 * FRAME_SIZE)] = {0};
    for (int i = 0; i < NET_PLAYERS; i++) {
        Pose pose;
        if (!(mask & (1u << i)) || !driver_pose(seat_id[i], &pose)) seat_id[i] = 0;
    }
    granted_car = seat_id[0];
    if (mask == 1) return;
    put32(roster, now);
    roster[4] = host_started;
    roster[7] = mask;
    put16(roster + 5, (unsigned)(Clamp(day_hours, 0, 23.999f) * 2000));
    for (int i = 0; host_started && i < NET_PLAYERS; i++) {
        uint32_t id = i ? ng_peer_id(i) : 1;
        if (!id || (i && (!people[i].n || people[i].identity != id))) continue;
        uint8_t *p = roster + 8 + i * (6 + 2 * FRAME_SIZE);
        Pose a = i ? people[i].samples[people[i].n - 1] : player_pose();
        unsigned age = i ? now - people[i].stamp[people[i].n - 1] : 0;
        if (seat_id[i] && driver_pose(seat_id[i], &a)) { a.flags |= RIDER; age = 0; }
        else if (a.flags & RIDER) continue;
        put32(p, id);
        put16(p + 4, age < 1200 ? age : 1200);
        encode(p + 6, &a);
        Track *vehicle = &personal[i];
        if (i && vehicle->n) encode(p + 6 + FRAME_SIZE, &vehicle->samples[vehicle->n - 1]);
    }
    for (int i = 1; i < NET_PLAYERS; i++) if (mask & (1u << i)) ng_send(i, ROSTER, roster, sizeof roster);
    if ((int32_t)(now - next_profile) >= 0) {
        uint8_t meta[META_HEADER + NET_PLAYERS * MEMBER_SIZE] = {0};
        Vector3 target;
        int kind;
        const char *objective = missions_coop_state(&target, &kind);
        put32(meta, now);
        meta[4] = active_room_flags; meta[5] = multi_rules.capacity; meta[6] = kind;
        putvec(meta + 8, target, 20);
        snprintf((char *)meta + 14, 72, "%s", objective);
        for (int i = 0; i < NET_PLAYERS; i++) {
            uint8_t *part = meta + META_HEADER + i * MEMBER_SIZE;
            uint32_t id = i ? ng_peer_id(i) : 1;
            if (!id || (i && profile_id[i] != id)) continue;
            put32(part, id);
            MultiProfile profile = clean_profile(*multi_profile_at(i));
            memcpy(part + 4, &profile, sizeof profile);
            put32(part + 24, damage_total[i]);
            part[28] = awarded[i];
        }
        for (int i = 1; i < NET_PLAYERS; i++) if (mask & (1u << i)) ng_send(i, ROOM_STATE, meta, sizeof meta);
        next_profile = now + (host_started ? 150 : 450);
    }
    static unsigned phase;
    if (!host_started) return;
    // Two of four subsets per send keeps packets small and updates each car at 10 Hz.
    for (int pass = 0; pass < 2; pass++) {
        int page = phase++ & (ROAD_CARS / PAGE - 1);
        uint8_t p[6 + PAGE * (5 + FRAME_SIZE)];
        put32(p, now);
        p[4] = page;
        p[5] = 0;
        for (int c = page * PAGE; c < (page + 1) * PAGE; c++) {
            const Car *car = &cars[c];
            if (!car->used) continue;
            Pose a = car_pose(car);
            if (car->driver == PLAYER) a.flags |= DRIVING;
            uint8_t *q = p + 6 + p[5]++ * (5 + FRAME_SIZE);
            q[0] = c % PAGE;
            put32(q + 1, car->serial);
            encode(q + 5, &a);
        }
        for (int i = 1; i < NET_PLAYERS; i++)
            if (mask & (1u << i)) ng_send(i, TRAFFIC, p, 6 + p[5] * (5 + FRAME_SIZE));
    }
}

static void render_car(int index, const Track *t, bool traffic_car)
{
    Car *c = &cars[index];
    if (!t->visible) {
        c->used = false;
        return;
    }
    const Pose *a = &t->shown;
    uint32_t serial = traffic_car ? t->identity : a->car_id;
    if (!c->used || c->serial != serial)
        *c = (Car){.driver = -1, .lane = -1, .target = -1, .health = 1000, .serial = serial};
    c->used = true;
    c->ai = a->flags & DRIVING ? AI_NET_PLAYER : AI_NET;
    c->model = a->model;
    c->paint = a->color;
    c->pos = a->pos;
    c->vel = a->vel;
    c->rot = QuaternionNormalize(a->rot);
    c->lights = (a->flags & HEADLIGHT) != 0;
    c->brake = (a->flags & BRAKING) != 0;
    c->siren = (a->flags & SIREN) != 0;
    float dt = Clamp(GetFrameTime(), 0, .1f);
    float spin = car_speed(c) * dt / fmaxf(.1f, car_models[c->model].wheel_r);
    for (int w = 0; w < 4; w++) c->wheel_spin[w] = fmodf(c->wheel_spin[w] + spin, 2 * PI);
}

void multi_frame(void)
{
    enum NetGameStatus state = ng_status();
    if (state == NG_OFF || state == NG_ERROR) return;
    now = (uint32_t)(uint64_t)(GetTime() * 1000);
    ng_poll(now, ingest);
    if (trace && reconnect_logged != ng_reconnecting()) {
        reconnect_logged = ng_reconnecting();
        fprintf(stderr, "net reconnecting %d slot %d\n", reconnect_logged, ng_slot());
    }
    state = ng_status();
    if (state == NG_ERROR) return;
    unsigned mask = ng_roster();
    if (mask != previous_mask) {
        previous_mask = mask;
        if (trace) fprintf(stderr, "net roster %02x slot %d\n", mask, ng_slot());
    }
    if ((int32_t)(now - send_at) >= 0) {
        snapshots();
        send_at += STEP_MS;
        if ((int32_t)(now - send_at) >= 0) send_at = now + STEP_MS;
    }
    if (!multi_playing) return;
    if (peds[PLAYER].health <= 0 && wanted_car) multi_leave_ride();
    uint32_t at = state == NG_HOST ? now - (uint32_t)interpolation_ms :
                  clock_seen ? now - (uint32_t)(int32_t)skew - (uint32_t)interpolation_ms : 0;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (!(mask & (1u << i)) || i == ng_slot()) people[i].n = personal[i].n = 0;
        playback(&people[i], at);
        playback(&personal[i], at);
        render_car(PEER_CARS + i, &personal[i], false);
    }
    if (multi_guest) {
        for (int i = 0; i < ROAD_CARS; i++) {
            if ((int32_t)(at - traffic[i].stamp[traffic[i].n ? traffic[i].n - 1 : 0]) > 1000)
                traffic[i].n = 0;
            playback(&traffic[i], at - 33);
            render_car(i, &traffic[i], true);
        }
    }
    sync_rider();
    multi_palette(&multi_profile, peds[PLAYER].pal);
    if (trace) {
        static uint32_t printed;
        if (now - printed >= 1000) {
            int pc = 0, tc = 0;
            for (int i = 0; i < NET_PLAYERS; i++) pc += people[i].visible;
            for (int i = 0; i < ROAD_CARS; i++) tc += cars[i].used;
            fprintf(stderr, "net scene peers %d traffic %d rtt %u buffer %.0f\n", pc, tc, ng_rtt(), interpolation_ms);
            printed = now;
        }
    }
}

void multi_close(void)
{
    if (multi_playing && peds[PLAYER].car >= 0 && peds[PLAYER].seat == 1) multi_leave_ride();
    ng_close();
    memset(profile_id, 0, sizeof profile_id);
    memset(member_id, 0, sizeof member_id);
    memset(personal, 0, sizeof personal);
    attached_car = 0;
    last_owned = -1;
    memset(seat_id, 0, sizeof seat_id);
    memset(requested, 0, sizeof requested);
    memset(shot_received, 0, sizeof shot_received);
    memset(shot_at, 0, sizeof shot_at);
    memset(damage_total, 0, sizeof damage_total);
    memset(awarded, 0, sizeof awarded);
    meta_valid = reconnect_logged = false;
    meta_stamp = next_profile = wanted_car = granted_car = damage_seen = reward_seen = shot_until = 0;
    active_room_flags = multi_rules.flags;
    for (int i = 0; i < MAX_CARS; i++) {
        if (cars[i].ai >= AI_NET) cars[i].used = false;
        else if (multi_guest && i >= ROAD_CARS && i < PEER_CARS) car_remove(i);
    }
    multi_playing = multi_guest = host_started = have_clock = false;
    memset(people, 0, sizeof people);
    memset(traffic, 0, sizeof traffic);
    memset(page_seq, 0, sizeof page_seq);
    send_at = state_seq = roster_seq = previous_mask = clock_seen = 0;
    last_roster = skew = jitter = 0;
    interpolation_ms = 90;
    summon = -1;
    next_car = 0;
}

bool multi_open(const char *address, uint32_t seed)
{
    multi_close();
    trace = getenv("OOP_NET_STATS") != NULL;
    ng_rules(&multi_rules, address ? multi_join_password : "");
    return ng_open(address, multi_port, seed);
}

bool multi_open_relay(const char *invite, bool host, uint32_t seed)
{
    multi_close();
    trace = getenv("OOP_NET_STATS") != NULL;
    ng_rules(&multi_rules, host ? "" : multi_join_password);
    return ng_open_relay(invite, host, multi_port, seed);
}

bool multi_create_room(uint32_t seed)
{
    multi_close();
    trace = getenv("OOP_NET_STATS") != NULL;
    ng_rules(&multi_rules, "");
    return ng_host_room(multi_relay, multi_port, seed);
}

bool multi_find_room(uint32_t seed)
{
    multi_close();
    trace = getenv("OOP_NET_STATS") != NULL;
    ng_rules(&multi_rules, multi_join_password);
    return ng_find_room(multi_relay, multi_port, seed);
}

bool multi_ready(void) { return ng_status() == NG_HOST || (ng_status() == NG_GUEST && host_started); }

void multi_enter(void)
{
    multi_playing = true;
    multi_guest = ng_status() == NG_GUEST;
    host_started = true;
    if (multi_guest) for (int i = 0; i < ROAD_CARS; i++) car_remove(i);
}

void multi_vehicle(void)
{
    if (!multi_playing || peds[PLAYER].car >= 0 || game_s < next_car) return;
    next_car = game_s + 2;
    Vector3 p = peds[PLAYER].pos, at;
    float yaw;
    Vector3 f = {sinf(peds[PLAYER].yaw), 0, cosf(peds[PLAYER].yaw)};
    for (int i = 0; i < 4; i++) {
        Vector3 target = Vector3Add(p, Vector3Scale(f, 7 + 5 * i));
        if (!curb_spot(target, &at, &yaw) || Vector3DistanceSqr(at, p) < 9 ||
            is_water(at.x, at.z) || !car_parking_clear(at, yaw, CAR_COMPACT)) continue;
        int id = car_spawn(CAR_COMPACT, at, yaw, AI_PARKED);
        if (id < 0) break;
        static uint32_t serial;
        if (summon >= 0 && cars[summon].used && cars[summon].serial == serial) car_remove(summon);
        summon = id;
        serial = cars[id].serial;
        if (multi_guest) { last_owned = id; last_owned_serial = serial; }
        hud_msg("Personal car parked nearby", 3);
        return;
    }
    hud_msg("No clear curb nearby", 3);
}

bool multi_pose(int slot, Vector3 *pos, float *yaw, int *anim, float *phase, bool *driving)
{
    const Track *t = &people[slot];
    if (!multi_playing || !t->visible) return false;
    const Pose *p = &t->shown;
    *pos = p->pos;
    *driving = (p->flags & DRIVING) != 0;
    Vector3 f = Vector3RotateByQuaternion((Vector3){0, 0, 1}, p->rot);
    *yaw = atan2f(f.x, f.z);
    *anim = p->model;
    *phase = p->phase;
    return true;
}

Vector3 multi_traffic_focus(Vector3 self, unsigned tick)
{
    if (!multi_playing || multi_guest) return self;
    Vector3 centers[NET_PLAYERS] = {self};
    unsigned n = 1;
    for (int i = 1; i < NET_PLAYERS; i++)
        if (people[i].visible && Vector3DistanceSqr(people[i].shown.pos, self) > 75 * 75)
            centers[n++] = people[i].shown.pos;
    return centers[tick % n];
}

bool multi_traffic_near(Vector3 pos)
{
    if (!multi_playing || multi_guest) return false;
    for (int i = 1; i < NET_PLAYERS; i++)
        if (people[i].visible && Vector3DistanceSqr(people[i].shown.pos, pos) < 200 * 200) return true;
    return false;
}
