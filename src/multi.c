#include "multi.h"
#include "jobs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ROSTER = 16, PLAYER_STATE, TRAFFIC, STEP_MS = 50, FRAME_SIZE = 32, PAGE = 24, HISTORY = 6 };
enum { DRIVING = 128, HEADLIGHT = 1, BRAKING = 2, SIREN = 4 };

typedef struct {
    Vector3 pos, vel;
    Quaternion rot;
    Color color;
    float phase;
    uint8_t model, flags;
} Pose;

typedef struct {
    Pose samples[HISTORY], shown;
    uint32_t stamp[HISTORY], identity;
    unsigned n;
    bool visible;
} Track;

static Track people[NET_PLAYERS], traffic[ROAD_CARS];
static uint32_t now, send_at, state_seq, roster_seq, page_seq[ROAD_CARS / PAGE];
static double last_roster, skew;
static uint32_t clock_seen;
static bool host_started, trace, have_clock;
static float jitter, interpolation_ms, next_car;
static int summon = -1;
static unsigned previous_mask;
bool multi_playing, multi_guest;
int multi_port = NET_PORT_PLAY;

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
    memset(p + 27, 0, FRAME_SIZE - 27);
}

static bool decode(Pose *a, const uint8_t *p, bool vehicle)
{
    a->pos = getvec(p, .05f);
    a->vel = getvec(p + 6, .01f);
    Vector3 axis = getvec(p + 12, 1.f / 32767);
    a->rot = (Quaternion){axis.x, axis.y, axis.z, (int16_t)get16(p + 18) / 32767.f};
    float len = QuaternionLength(a->rot);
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
    if (t->n && t->identity == identity && (int32_t)(stamp - t->stamp[t->n - 1]) <= 0) return;
    if (!t->n || t->identity != identity ||
        Vector3DistanceSqr(t->samples[t->n - 1].pos, a->pos) > 20 * 20 ||
        ((t->samples[t->n - 1].flags ^ a->flags) & DRIVING)) {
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
        }
    } else {
        const Pose *a = &t->samples[upper - 1], *b = &t->samples[upper];
        float mix = (uint32_t)(at - t->stamp[upper - 1]) / (float)(t->stamp[upper] - t->stamp[upper - 1]);
        t->shown = mix < .5f ? *a : *b;
        t->shown.pos = Vector3Lerp(a->pos, b->pos, mix);
        t->shown.vel = Vector3Lerp(a->vel, b->vel, mix);
        t->shown.rot = QuaternionSlerp(a->rot, b->rot, mix);
        if (a->model == b->model && b->phase >= a->phase) t->shown.phase = Lerp(a->phase, b->phase, mix);
    }
    t->visible = true;
}

static void ingest(int slot, int type, const uint8_t *p, int n)
{
    if (ng_status() == NG_HOST && type == PLAYER_STATE && n == 4 + FRAME_SIZE && host_started) {
        Pose a;
        unsigned id = ng_peer_id(slot);
        if (!decode(&a, p + 4, false)) return;
        uint32_t seq = get32(p);
        Track *t = &people[slot];
        // Client sequence is kept separate from the host interpolation timestamp.
        static uint32_t old_seq[NET_PLAYERS], old_id[NET_PLAYERS];
        if (old_id[slot] == id && (int32_t)(seq - old_seq[slot]) <= 0) return;
        old_seq[slot] = seq; old_id[slot] = id;
        record(t, &a, now, id);
        return;
    }
    if (ng_status() != NG_GUEST || n < 4) return;
    uint32_t stamp = get32(p);
    if (type == ROSTER && n == 8 + NET_PLAYERS * (4 + FRAME_SIZE)) {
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
            const uint8_t *q = p + 8 + i * (4 + FRAME_SIZE);
            Pose a;
            uint32_t id = get32(q);
            if (id && i != ng_slot() && decode(&a, q + 4, false)) record(&people[i], &a, stamp, id);
            else people[i].n = 0;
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
        if (!multi_playing) return;
        uint8_t p[4 + FRAME_SIZE];
        Pose a = player_pose();
        put32(p, ++state_seq);
        encode(p + 4, &a);
        ng_send(0, PLAYER_STATE, p, sizeof p);
        return;
    }
    unsigned mask = ng_roster();
    if (mask == 1) return;
    uint8_t roster[8 + NET_PLAYERS * (4 + FRAME_SIZE)] = {0};
    put32(roster, now);
    roster[4] = host_started;
    roster[7] = mask;
    put16(roster + 5, (unsigned)(Clamp(day_hours, 0, 23.999f) * 2000));
    for (int i = 0; host_started && i < NET_PLAYERS; i++) {
        uint32_t id = i ? ng_peer_id(i) : 1;
        if (!id || (i && (!people[i].n || people[i].identity != id))) continue;
        uint8_t *p = roster + 8 + i * (4 + FRAME_SIZE);
        Pose a = i ? people[i].samples[people[i].n - 1] : player_pose();
        put32(p, id);
        encode(p + 4, &a);
    }
    for (int i = 1; i < NET_PLAYERS; i++) if (mask & (1u << i)) ng_send(i, ROSTER, roster, sizeof roster);
    static int phase;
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
            if (!car->used || car->driver == PLAYER) continue;
            Pose a = car_pose(car);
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
    if (!t->visible || (!traffic_car && !(t->shown.flags & DRIVING))) {
        c->used = false;
        return;
    }
    const Pose *a = &t->shown;
    if (!c->used || c->serial != t->identity)
        *c = (Car){.driver = -1, .lane = -1, .target = -1, .health = 1000, .serial = t->identity};
    c->used = true;
    c->ai = traffic_car ? AI_NET : AI_NET_PLAYER;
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
    state = ng_status();
    if (state == NG_ERROR) return;
    unsigned mask = ng_roster();
    if (mask != previous_mask) {
        previous_mask = mask;
        if (trace) fprintf(stderr, "net roster %02x slot %d\n", mask, ng_slot());
    }
    if ((int32_t)(now - send_at) >= 0) {
        snapshots();
        send_at = now + STEP_MS;
    }
    if (!multi_playing) return;
    uint32_t at = state == NG_HOST ? now - (uint32_t)interpolation_ms :
                  clock_seen ? now - (uint32_t)(int32_t)skew - (uint32_t)interpolation_ms : 0;
    for (int i = 0; i < NET_PLAYERS; i++) {
        if (!(mask & (1u << i)) || i == ng_slot()) people[i].n = 0;
        playback(&people[i], at);
        render_car(PEER_CARS + i, &people[i], false);
    }
    if (multi_guest) {
        for (int i = 0; i < ROAD_CARS; i++) {
            if ((int32_t)(at - traffic[i].stamp[traffic[i].n ? traffic[i].n - 1 : 0]) > 1000)
                traffic[i].n = 0;
            playback(&traffic[i], at - 33);
            render_car(i, &traffic[i], true);
        }
    }
    if (trace) {
        static uint32_t printed;
        if (now - printed >= 1000) {
            int pc = 0, tc = 0;
            for (int i = 0; i < NET_PLAYERS; i++) pc += people[i].visible;
            for (int i = 0; i < ROAD_CARS; i++) tc += cars[i].used && cars[i].driver != PLAYER;
            fprintf(stderr, "net scene peers %d traffic %d rtt %u buffer %.0f\n", pc, tc, ng_rtt(), interpolation_ms);
            printed = now;
        }
    }
}

void multi_close(void)
{
    ng_close();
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
    return ng_open(address, multi_port, seed);
}

bool multi_open_relay(const char *invite, bool host, uint32_t seed)
{
    multi_close();
    trace = getenv("OOP_NET_STATS") != NULL;
    return ng_open_relay(invite, host, multi_port, seed);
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
