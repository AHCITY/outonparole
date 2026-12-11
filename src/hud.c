#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ped.h"
#include "rlgl.h"
#include "combat.h"
#include "cops.h"
#include "jobs.h"
#include "multi.h"

#define MAP_PX 2048
#define MAP_M 1280.0f

static const Color INK = { 238, 240, 244, 255 };
static const Color DIM = { 150, 156, 168, 255 };
static const Color ACCENT = { 255, 153, 51, 255 };
static const Color DANGER = { 232, 64, 56, 255 };
static const Color COPBLUE = { 72, 132, 255, 255 };
static const Color STEEL = { 140, 176, 214, 255 };

static Color alpha(Color c, float a) { c.a = (unsigned char)(c.a * Clamp(a, 0, 1)); return c; }

// ---- a stroke font, drawn with lines so it scales cleanly. glyph points are x y on a 5 by 9 grid, y up

typedef struct { const char *s; int w; } Glyph;

static const Glyph glyphs[128] = {
    ['A'] = { "00 28 40/13 33", 4 },
    ['B'] = { "00 08 38 47 45 34 04/34 43 41 30 00", 4 },
    ['C'] = { "46 38 18 07 01 10 30 42", 4 },
    ['D'] = { "00 08 28 46 42 20 00", 4 },
    ['E'] = { "48 08 00 40/04 34", 4 },
    ['F'] = { "48 08 00/04 34", 4 },
    ['G'] = { "46 38 18 07 01 10 30 41 44 24", 4 },
    ['H'] = { "00 08/40 48/04 44", 4 },
    ['I'] = { "00 20/10 18/08 28", 2 },
    ['J'] = { "48 41 30 10 02", 4 },
    ['K'] = { "00 08/48 04 40", 4 },
    ['L'] = { "08 00 40", 4 },
    ['M'] = { "00 08 24 48 40", 4 },
    ['N'] = { "00 08 40 48", 4 },
    ['O'] = { "10 01 07 18 38 47 41 30 10", 4 },
    ['P'] = { "00 08 38 47 45 34 04", 4 },
    ['Q'] = { "10 01 07 18 38 47 41 30 10/22 40", 4 },
    ['R'] = { "00 08 38 47 45 34 04/24 40", 4 },
    ['S'] = { "47 38 18 07 05 14 34 43 41 30 10 01", 4 },
    ['T'] = { "08 48/28 20", 4 },
    ['U'] = { "08 01 10 30 41 48", 4 },
    ['V'] = { "08 20 48", 4 },
    ['W'] = { "08 10 25 30 48", 4 },
    ['X'] = { "00 48/08 40", 4 },
    ['Y'] = { "08 24 48/24 20", 4 },
    ['Z'] = { "08 48 00 40", 4 },
    ['0'] = { "10 01 07 18 38 47 41 30 10/13 35", 4 },
    ['1'] = { "16 28 20/00 40", 4 },
    ['2'] = { "07 18 38 47 45 00 40", 4 },
    ['3'] = { "07 18 38 47 45 34 14/34 43 41 30 10 01", 4 },
    ['4'] = { "30 38 03 43", 4 },
    ['5'] = { "48 08 05 35 44 41 30 10 01", 4 },
    ['6'] = { "47 38 18 07 01 10 30 41 43 34 04", 4 },
    ['7'] = { "08 48 20", 4 },
    ['8'] = { "14 03 01 10 30 41 43 34 14 05 07 18 38 47 45 34", 4 },
    ['9'] = { "01 10 30 41 47 38 18 07 05 14 44", 4 },
    ['.'] = { "00 00", 1 },
    [','] = { "10 01", 2 },
    [':'] = { "01 01/06 06", 1 },
    ['!'] = { "00 00/02 08", 1 },
    ['?'] = { "07 18 38 47 45 24 23/20 20", 4 },
    ['-'] = { "03 33", 3 },
    ['+'] = { "04 44/22 26", 4 },
    ['/'] = { "00 48", 4 },
    ['%'] = { "06 07 17 16 06/33 34 44 43 33/00 48", 4 },
    ['$'] = { "46 37 17 06 05 14 34 43 42 31 11 02/20 21/27 28", 4 },
    ['('] = { "20 11 17 28", 2 },
    [')'] = { "00 11 17 08", 2 },
    ['\''] = { "06 08", 1 },
    ['"'] = { "06 08/26 28", 3 },
    ['='] = { "03 43/05 45", 4 },
    ['<'] = { "42 04 46", 4 },
    ['>'] = { "02 44 06", 4 },
    ['_'] = { "00 40", 4 },
    [' '] = { "", 3 },
};

static float glyph_adv(unsigned char ch, float sc)
{
    const Glyph *g = &glyphs[ch & 127];
    return ((g->s ? g->w : 3) + 2.0f) * sc;
}

static float text_w(const char *s, float size)
{
    float sc = size / 8, w = 0;
    for (; *s; s++) w += glyph_adv(toupper((unsigned char)*s), sc);
    return w - 2.0f * sc;
}

static void draw_glyph(const Glyph *g, float x, float y, float sc, float th, Color c)
{
    if (!g->s) return;
    bool round = th >= 3 && c.a == 255;
    const char *p = g->s;
    Vector2 prev = { 0 };
    bool have = false;
    while (*p) {
        if (*p == '/') { have = false; p++; continue; }
        if (*p == ' ') { p++; continue; }
        float gx = p[0] - '0', gy = p[1] - '0';
        p += 2;
        Vector2 q = { x + gx * sc, y + (8 - gy) * sc };
        if (have) {
            if (q.x == prev.x && q.y == prev.y) DrawPoly(q, 8, th * 0.55f, 0, c);
            else DrawLineEx(prev, q, th, c);
            if (round) DrawPoly(q, 8, th * 0.5f, 0, c);
        } else if (round) DrawPoly(q, 8, th * 0.5f, 0, c);
        prev = q;
        have = true;
    }
}

// y is the top of the capitals. align: 0 left, 1 centre, 2 right
static void text(const char *s, float x, float y, float size, Color c, int align)
{
    float sc = size / 8, th = fmaxf(1.15f, size * 0.115f);
    float w = text_w(s, size);
    if (align == 1) x -= w / 2; else if (align == 2) x -= w;
    for (int pass = 0; pass < 2; pass++) {
        float ox = pass == 0 ? fmaxf(1, size * 0.07f) : 0, oy = ox;
        Color col = pass == 0 ? (Color){ 0, 0, 0, (unsigned char)(c.a * 0.55f) } : c;
        float cx = x + ox;
        for (const char *q = s; *q; q++) {
            unsigned char ch = (unsigned char)toupper((unsigned char)*q);
            draw_glyph(&glyphs[ch & 127], cx, y + oy, sc, th, col);
            cx += glyph_adv(ch, sc);
        }
    }
}

// ---- messages

typedef struct { char t[56]; float born, until; } Msg;
static Msg msgs[4];
static int nmsg;
static char big_t[40];
static float big_until, big_born;

void hud_msg(const char *t, float secs)
{
    if (!t || !*t) return;
    if (nmsg > 0 && strncmp(msgs[nmsg - 1].t, t, 6) == 0 && game_s - msgs[nmsg - 1].born < 2.5f) {
        snprintf(msgs[nmsg - 1].t, sizeof msgs[0].t, "%s", t);
        msgs[nmsg - 1].until = game_s + secs;
        return;
    }
    if (nmsg == 4) { memmove(msgs, msgs + 1, 3 * sizeof msgs[0]); nmsg = 3; }
    snprintf(msgs[nmsg].t, sizeof msgs[0].t, "%s", t);
    msgs[nmsg].born = game_s;
    msgs[nmsg].until = game_s + secs;
    nmsg++;
}

void hud_big(const char *t, float secs)
{
    snprintf(big_t, sizeof big_t, "%s", t);
    big_born = game_s;
    big_until = game_s + secs;
}

// ---- the map: roads, buildings and water baked once into a texture

static Texture2D map_tex;
static bool map_ok;

static void build_map(void)
{
    Color land = { 31, 35, 43, 255 }, water = { 17, 30, 46, 255 }, bld = { 54, 59, 71, 255 };
    Color road = { 92, 99, 112, 255 }, casing = { 14, 16, 21, 255 };
    Image img = GenImageColor(MAP_PX, MAP_PX, land);
    Color *px = img.data;
    float k = MAP_PX / MAP_M;
    for (int y = 0; y < MAP_PX; y += 2)
        for (int x = 0; x < MAP_PX; x += 2) {
            if (!is_water((x + 1) / k - MAP_M / 2, (y + 1) / k - MAP_M / 2)) continue;
            px[y * MAP_PX + x] = px[y * MAP_PX + x + 1] = px[(y + 1) * MAP_PX + x] = px[(y + 1) * MAP_PX + x + 1] = water;
        }
    static BoundingBox bb[200];
    for (float gz = -MAP_M / 2; gz < MAP_M / 2; gz += 28)
        for (float gx = -MAP_M / 2; gx < MAP_M / 2; gx += 28) {
            int n = world_boxes((Vector3){ gx + 14, 0, gz + 14 }, 22, bb, 200);
            for (int i = 0; i < n; i++) {
                float dx = bb[i].max.x - bb[i].min.x, dz = bb[i].max.z - bb[i].min.z;
                if (bb[i].max.y < 3.2f || dx * dz < 20) continue;
                ImageDrawRectangle(&img, (int)((bb[i].min.x + MAP_M / 2) * k), (int)((bb[i].min.z + MAP_M / 2) * k),
                                   (int)(dx * k) + 1, (int)(dz * k) + 1, bld);
            }
        }
    for (int pass = 0; pass < 2; pass++)
        for (int l = 0; l < nlanes; l++) {
            Vector2 a = { (lanes[l].a.x + MAP_M / 2) * k, (lanes[l].a.z + MAP_M / 2) * k };
            Vector2 b = { (lanes[l].b.x + MAP_M / 2) * k, (lanes[l].b.z + MAP_M / 2) * k };
            ImageDrawLineEx(&img, a, b, pass ? 8 : 12, pass ? road : casing);
        }
    map_tex = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&map_tex);
    SetTextureFilter(map_tex, TEXTURE_FILTER_TRILINEAR);
    map_ok = true;
}

void hud_prepare(void)
{
    if (!map_ok && nlanes > 0) build_map();
}

typedef struct { Vector2 c; float s; Vector3 w0, fwd, right; } View;   // s is pixels per metre

static Vector2 to_screen(const View *v, Vector3 p)
{
    Vector3 d = Vector3Subtract(p, v->w0);
    return (Vector2){ v->c.x + (d.x * v->right.x + d.z * v->right.z) * v->s, v->c.y - (d.x * v->fwd.x + d.z * v->fwd.z) * v->s };
}

static Vector2 map_uv(const View *v, Vector2 s)
{
    float f = (v->c.y - s.y) / v->s, r = (s.x - v->c.x) / v->s;
    Vector3 w = Vector3Add(v->w0, Vector3Add(Vector3Scale(v->fwd, f), Vector3Scale(v->right, r)));
    return (Vector2){ (w.x + MAP_M / 2) / MAP_M, (w.z + MAP_M / 2) / MAP_M };
}

static void map_vertex(const View *v, Vector2 s)
{
    Vector2 uv = map_uv(v, s);
    rlTexCoord2f(uv.x, uv.y);
    rlVertex2f(s.x, s.y);
}

static void map_disc(const View *v, float r)
{
    rlSetTexture(map_tex.id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);
    int n = 72;
    for (int i = 0; i < n; i++) {
        float a0 = i * 2 * PI / n, a1 = (i + 1) * 2 * PI / n;
        map_vertex(v, v->c);
        map_vertex(v, (Vector2){ v->c.x + sinf(a1) * r, v->c.y - cosf(a1) * r });
        map_vertex(v, (Vector2){ v->c.x + sinf(a0) * r, v->c.y - cosf(a0) * r });
    }
    rlEnd();
    rlSetTexture(rlGetTextureIdDefault());
}

static void map_rect(const View *v, Rectangle r)
{
    rlSetTexture(map_tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);
    map_vertex(v, (Vector2){ r.x, r.y });
    map_vertex(v, (Vector2){ r.x, r.y + r.height });
    map_vertex(v, (Vector2){ r.x + r.width, r.y + r.height });
    map_vertex(v, (Vector2){ r.x + r.width, r.y });
    rlEnd();
    rlSetTexture(rlGetTextureIdDefault());
}

// ---- shapes

static void shield(Vector2 c, float w, float h, Color fill, Color line, bool filled)
{
    Vector2 p[5] = { { c.x - w, c.y - h }, { c.x + w, c.y - h }, { c.x + w, c.y + h * 0.1f }, { c.x, c.y + h }, { c.x - w, c.y + h * 0.1f } };
    if (filled) {
        for (int i = 0; i < 5; i++) DrawTriangle(c, p[(i + 1) % 5], p[i], fill);
        DrawTriangle(p[0], p[1], p[4], fill);
    }
    float th = fmaxf(1.2f, h * 0.1f);
    for (int i = 0; i < 5; i++) DrawLineEx(p[i], p[(i + 1) % 5], th, line);
}

static void cross(Vector2 c, float r, float th, Color col)
{
    DrawLineEx((Vector2){ c.x - r, c.y }, (Vector2){ c.x + r, c.y }, th, col);
    DrawLineEx((Vector2){ c.x, c.y - r }, (Vector2){ c.x, c.y + r }, th, col);
}

static void diamond(Vector2 c, float r, Color col)
{
    DrawTriangle((Vector2){ c.x - r, c.y }, (Vector2){ c.x, c.y + r }, (Vector2){ c.x, c.y - r }, col);
    DrawTriangle((Vector2){ c.x + r, c.y }, (Vector2){ c.x, c.y - r }, (Vector2){ c.x, c.y + r }, col);
}

static void bar(Rectangle r, float v, Color fill)
{
    DrawRectangleRec(r, (Color){ 8, 10, 14, 150 });
    float w = r.width * Clamp(v, 0, 1);
    if (w > 0) DrawRectangle((int)r.x, (int)r.y, (int)w, (int)r.height, fill);
    DrawRectangleLinesEx(r, 1, (Color){ 255, 255, 255, 50 });
}

static void thousands(int v, char *out, size_t n)
{
    char t[24];
    snprintf(t, sizeof t, "%d", v < 0 ? -v : v);
    int len = (int)strlen(t), o = 0;
    char buf[40];
    if (v < 0) buf[o++] = '-';
    for (int i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0) buf[o++] = ',';
        buf[o++] = t[i];
    }
    buf[o] = 0;
    snprintf(out, n, "$%s", buf);
}

// ---- districts, by block of the city

static const char *district(Vector3 p)
{
    static const char *layout[9] = {
        "RRRRRRRRB", "RRRRRRRRB", "RPSSRRRRB", "RRSDDDHSB", "RRXDDDSRB", "SSSDDDSSB", "SSSSSSSSB", "IIRRPRRRB", "IIIIIIBBB",
    };
    if (is_water(p.x, p.z)) return "Palmera Bay";
    int i = (int)floorf((p.x + 608) / 114.7f), j = (int)floorf((p.z + 608) / 114.7f);
    i = i < 0 ? 0 : i > 8 ? 8 : i;
    j = j < 0 ? 0 : j > 8 ? 8 : j;
    switch (layout[j][i]) {
    case 'B': return "Palmera Beach";
    case 'I': return "Harbor Row";
    case 'D': return "Downtown";
    case 'H': return "Mercy Heights";
    case 'X': return "Civic Center";
    case 'P': return "Fairmount Park";
    case 'S': return i < 3 ? "Old Quarter" : "Market Row";
    default: return j < 2 ? "Cedar Hollow" : j >= 7 ? "Sunset Terrace" : i < 2 ? "Westgate" : "Orchard Hill";
    }
}


// ---- markers and the objective line

static struct { Vector3 p; int kind; } marks[MAX_MARKERS];   // kind is stored plus one, 0 is empty
static char objective[72];
enum { MK_POLICE = MK_COUNT, MK_HOSPITAL, MK_STORE, MK_STORE_CLOSED };
static const Color mk_col[] = {
    { 255, 153, 51, 255 }, { 255, 214, 64, 255 }, { 120, 200, 140, 255 },
    { 190, 120, 230, 255 }, { 80, 190, 230, 255 }, { 238, 240, 244, 255 }, { 112, 217, 204, 255 },
    { 115, 165, 255, 255 }, { 246, 242, 232, 255 }, { 255, 179, 86, 255 }, { 143, 137, 123, 255 },
};

// Shared by both maps. Lane links include the curved connectors across intersections.
#define ROUTE_LANES 30000
#define ROUTE_POINTS 512
static Vector3 route[ROUTE_POINTS], route_goal, waypoint;
static int route_n, route_first, route_marker = -1;
static bool waypoint_set;
static float route_check;
static const Color ROUTE_INK = { 255, 183, 37, 255 };

static void route_pin(Vector2 p, float r)
{
    diamond(p, r + 2, (Color){17, 13, 11, 255});
    diamond(p, r, ROUTE_INK);
    DrawCircleV(p, r * .3f, INK);
}

static Vector3 map_player(void)
{
    const Ped *p = &peds[PLAYER];
    return p->car >= 0 && cars[p->car].used ? cars[p->car].pos : p->pos;
}

static Vector3 road_projection(Vector3 p, Vector3 a, Vector3 b)
{
    p.y = a.y = b.y = 0;
    Vector3 d = Vector3Subtract(b, a);
    float t = Vector3DotProduct(Vector3Subtract(p, a), d) / fmaxf(Vector3LengthSqr(d), 0.01f);
    return Vector3Add(a, Vector3Scale(d, Clamp(t, 0, 1)));
}

static void route_build(Vector3 start, Vector3 goal)
{
    static float cost[ROUTE_LANES];
    static int parent[ROUTE_LANES], open[ROUTE_LANES];
    int from = nearest_lane(start, 200), to = nearest_lane(goal, 200);
    route_n = route_first = 0;
    if (from < 0 || to < 0 || nlanes > ROUTE_LANES) return;
    for (int i = 0; i < nlanes; i++) parent[i] = -2;
    int count = 1;
    open[0] = from;
    parent[from] = -1;
    cost[from] = 0;
    while (count) {
        int best = 0;
        float score = 1e30f;
        for (int i = 0; i < count; i++) {
            int id = open[i];
            float f = cost[id] + Vector3Distance(lanes[id].b, lanes[to].b);
            if (f < score) { score = f; best = i; }
        }
        int id = open[best];
        open[best] = open[--count];
        if (id == to) break;
        const Lane *l = &lanes[id];
        for (int i = 0; i < l->nnext; i++) {
            int next = l->next[i];
            float g = cost[id] + lanes[next].len;
            if (parent[next] == -2) open[count++] = next;
            else if (g >= cost[next]) continue;
            cost[next] = g;
            parent[next] = id;
        }
    }
    if (parent[to] == -2) return;
    route[route_n++] = road_projection(goal, lanes[to].a, lanes[to].b);
    for (int id = parent[to]; id >= 0; id = parent[id]) {
        if (route_n >= ROUTE_POINTS - 1) { route_n = 0; return; }
        route[route_n++] = lanes[id].b;
    }
    route[route_n++] = road_projection(start, lanes[from].a, lanes[from].b);
    for (int i = 0; i < route_n / 2; i++) {
        Vector3 v = route[i];
        route[i] = route[route_n - 1 - i];
        route[route_n - 1 - i] = v;
    }
}

void hud_navigation_tick(void)
{
    int marker = -1;
    Vector3 goal = waypoint, pl = map_player();
    pl.y = goal.y = 0;
    if (waypoint_set && Vector3DistanceSqr(pl, goal) < 100) waypoint_set = false;
    if (waypoint_set) marker = MAX_MARKERS;
    else for (int i = 0; i < MAX_MARKERS; i++) {
        if (marks[i].kind != MK_TARGET + 1) continue;
        marker = i;
        goal = marks[i].p;
        goal.y = 0;
        break;
    }
    if (marker < 0 || Vector3DistanceSqr(pl, goal) < 100) {
        route_n = 0;
        route_marker = -1;
        return;
    }
    if (marker != route_marker || game_s + 1 < route_check || game_s >= route_check) {
        float off = 1e30f;
        int first = route_first;
        for (int i = route_first; i + 1 < route_n && i < route_first + 14; i++) {
            float d = Vector3DistanceSqr(pl, road_projection(pl, route[i], route[i + 1]));
            if (d < off) { off = d; first = i; }
        }
        if (marker != route_marker || Vector3DistanceSqr(goal, route_goal) > 144 || off > 196) {
            route_build(pl, goal);
            route_marker = marker;
            route_goal = goal;
        } else route_first = first;
        route_check = game_s + (route_n ? 0.4f : 1.0f);
    }
}

void hud_navigation_reset(void)
{
    waypoint_set = false;
    route_marker = -1;
    route_n = 0;
}

static void route_draw(const View *v, float radius, float scale)
{
    for (int i = route_first; i + 1 < route_n; i++) {
        Vector3 start = i == route_first ? road_projection(v->w0, route[i], route[i + 1]) : route[i];
        if (radius == 0) start = route[i];
        Vector2 a = to_screen(v, start), b = to_screen(v, route[i + 1]);
        if (radius > 0) {
            Vector2 d = Vector2Subtract(b, a), ac = Vector2Subtract(a, v->c);
            float len = Vector2LengthSqr(d);
            if (len < 0.001f) continue;
            float t = -Vector2DotProduct(ac, d) / len;
            float room = radius * radius - Vector2LengthSqr(Vector2Add(ac, Vector2Scale(d, t)));
            if (room <= 0) continue;
            float r = sqrtf(room / len), lo = fmaxf(0, t - r), hi = fminf(1, t + r);
            if (lo >= hi) continue;
            b = Vector2Add(a, Vector2Scale(d, hi));
            a = Vector2Add(a, Vector2Scale(d, lo));
        }
        float width = fmaxf(3.2f, 4.8f * scale);
        DrawLineEx(a, b, width + 2, (Color){24, 17, 9, 240});
        DrawLineEx(a, b, width, ROUTE_INK);
    }
    if (waypoint_set) {
        Vector2 p = to_screen(v, waypoint);
        if (radius == 0 || Vector2Distance(p, v->c) < radius - 6)
            route_pin(p, fmaxf(5, 8 * scale));
    }
}

void marker_set(int slot, Vector3 p, int kind)
{
    if (slot < 0 || slot >= MAX_MARKERS) return;
    marks[slot].p = p;
    marks[slot].kind = kind >= 0 && kind < MK_COUNT ? kind + 1 : 0;
}

void hud_objective(const char *t)
{
    snprintf(objective, sizeof objective, "%s", t ? t : "");
}

static void blip(Vector2 p, int kind, float r, float S)
{
    Color ink = mk_col[kind], dark = {12, 16, 24, 255};
    DrawCircleV(p, r + 1.3f * S, dark);
    if (kind == MK_TARGET) { route_pin(p, r * 1.16f); return; }
    if (kind == MK_GARAGE) {
        DrawRectangleV((Vector2){p.x-r, p.y-r*.52f}, (Vector2){2*r, 1.45f*r}, ink);
        DrawTriangle((Vector2){p.x-r, p.y-r*.52f}, (Vector2){p.x+r, p.y-r*.52f},
                     (Vector2){p.x, p.y-r*1.13f}, ink);
        DrawRectangleV((Vector2){p.x-r*.50f, p.y-r*.15f}, (Vector2){r, r}, dark);
        return;
    }
    DrawCircleV(p, r, ink);
    switch (kind) {
    case MK_POLICE: shield(p, .50f*r, .60f*r, dark, dark, true); break;
    case MK_HOSPITAL: cross(p, .56f*r, .29f*r, dark); break;
    case MK_MISSION:
        DrawLineEx((Vector2){p.x-.42f*r,p.y+.54f*r}, (Vector2){p.x-.42f*r,p.y-.56f*r}, .21f*r, dark);
        DrawTriangle((Vector2){p.x-.42f*r,p.y-.56f*r}, (Vector2){p.x-.42f*r,p.y+.09f*r},
                     (Vector2){p.x+.54f*r,p.y-.29f*r}, dark);
        break;
    case MK_RESPRAY:
        DrawRectangleV((Vector2){p.x-.49f*r,p.y-.45f*r}, (Vector2){.71f*r,.33f*r}, dark);
        DrawLineEx((Vector2){p.x-.27f*r,p.y-.2f*r}, (Vector2){p.x-.45f*r,p.y+.50f*r}, .24f*r, dark);
        DrawCircleV((Vector2){p.x+.46f*r,p.y-.12f*r}, .13f*r, dark);
        DrawCircleV((Vector2){p.x+.54f*r,p.y+.26f*r}, .12f*r, dark);
        break;
    case MK_EXPORT:
        DrawRectangleLinesEx((Rectangle){p.x-.54f*r,p.y-.34f*r,1.08f*r,.78f*r}, .17f*r, dark);
        DrawLineEx((Vector2){p.x,p.y-.34f*r}, (Vector2){p.x,p.y+.32f*r}, .18f*r, dark);
        break;
    case MK_STASH:
        diamond(p, .48f*r, dark);
        break;
    case MK_STORE: case MK_STORE_CLOSED:
        DrawRectangleV((Vector2){p.x-.48f*r,p.y-.14f*r}, (Vector2){.96f*r,.58f*r}, dark);
        DrawRectangleV((Vector2){p.x-.58f*r,p.y-.50f*r}, (Vector2){1.16f*r,.24f*r}, dark);
        DrawRectangleV((Vector2){p.x+.09f*r,p.y+.02f*r}, (Vector2){.19f*r,.37f*r}, ink);
        break;
    default:
        DrawRectangleLinesEx((Rectangle){p.x-.59f*r,p.y-.34f*r,1.18f*r,.75f*r}, .15f*r, dark);
        cross(p, .29f*r, .15f*r, dark);
        break;
    }
}

static void beacons(int w, int h, float S)
{
    Ped *pl = &peds[PLAYER];
    Vector3 pp = pl->car >= 0 && cars[pl->car].used ? cars[pl->car].pos : pl->pos;
    Vector3 f = Vector3Subtract(cam.target, cam.position);
    for (int i = 0; i < MAX_MARKERS; i++) {
        int kind = marks[i].kind - 1;
        if (kind < 0) continue;
        float d = Vector3Distance(pp, marks[i].p);
        if (kind >= MK_SHOP && kind != MK_STASH && d > (kind == MK_GARAGE ? 110 : 220)) continue;
        if (kind == MK_STASH && d > 12) continue;
        Vector3 top = Vector3Add(marks[i].p, (Vector3){ 0, 3.2f + 0.25f * sinf(game_s * 3 + i), 0 });
        if (Vector3DotProduct(Vector3Subtract(top, cam.position), f) < 1) continue;
        Vector2 s = GetWorldToScreenEx(top, cam, w, h);
        if (s.x < 0 || s.x > w || s.y < 0 || s.y > h) continue;
        float r = Clamp(14 * S * 60 / fmaxf(d, 30), 6 * S, 14 * S);
        Color c = mk_col[kind];
        diamond(s, r + 2 * S, (Color){ 8, 10, 14, 220 });
        diamond(s, r, c);
        char n[16];
        if (kind == MK_GARAGE) snprintf(n, sizeof n, "Garage %d M", (int)d);
        else snprintf(n, sizeof n, "%d M", (int)d);
        text(n, s.x, s.y + r + 6 * S, 13 * S, c, 1);
    }
}

static void shop_panel(int w, int h, float S)
{
    int sel;
    const char *name[8];
    int price[8];
    int n = shop_view(&sel, name, price, 8);
    if (!n) return;
    float pw = 330 * S, row = 38 * S, ph = (n + 2) * row + 20 * S;
    float x = w * 0.5f - pw / 2, y = h * 0.5f - ph / 2;
    DrawRectangle((int)x, (int)y, (int)pw, (int)ph, (Color){ 6, 8, 12, 215 });
    DrawRectangle((int)x, (int)y, (int)(3 * S), (int)ph, ACCENT);
    text("PAWN KINGS", x + 18 * S, y + 14 * S, 20 * S, INK, 0);
    for (int i = 0; i < n; i++) {
        float ry = y + 10 * S + (i + 1) * row + 8 * S;
        bool on = i == sel, can = cash >= price[i];
        if (on) DrawRectangle((int)(x + 8 * S), (int)(ry - 6 * S), (int)(pw - 16 * S), (int)(row - 4 * S), (Color){ 255, 153, 51, 50 });
        char p[16];
        snprintf(p, sizeof p, "$%d", price[i]);
        text(name[i], x + 22 * S, ry, 17 * S, on ? INK : DIM, 0);
        text(p, x + pw - 20 * S, ry, 17 * S, can ? (on ? INK : DIM) : DANGER, 2);
    }
    text("NEXT PREV PICK. ENTER BUYS", x + pw / 2, y + ph - 30 * S, 11 * S, DIM, 1);
}

static void objective_line(int w, int h, float S)
{
    if (!objective[0]) return;
    float M = fmaxf(18, 30 * S), sz = 20 * S;
    float tw = text_w(objective, sz);
    DrawRectangle((int)(w / 2 - tw / 2 - 14 * S), (int)(M - 4 * S), (int)(tw + 28 * S), (int)(sz + 14 * S), (Color){ 6, 8, 12, 150 });
    text(objective, w / 2.0f, M + 2 * S, sz, INK, 1);
}

static void garage_panel(int w, int h, float s)
{
    int row;
    bool listing;
    Color colors[2];
    char entries[2][32];
    int show = garage_view(&row, &listing, colors, entries);
    if (!show) return;
    if (show == 1) {
        text("G  Open garage", w * .5f, h * .79f, 19*s, ACCENT, 1);
        return;
    }
    float x = w*.5f - 150*s, y = h*.42f;
    DrawRectangleRec((Rectangle){x, y, 300*s, 153*s}, (Color){11,16,24,239});
    text(listing ? "Stored cars" : "Garage", x+16*s, y+15*s, 22*s, INK, 0);
    for (int i = 0; i < 2; i++) {
        float sy = y + (51+31*i)*s;
        if (row == i) DrawRectangleRec((Rectangle){x+10*s, sy-4*s, 280*s, 27*s}, (Color){48,53,64,240});
        text(listing ? entries[i] : i ? "Cars" : "Store", x+19*s, sy, 16*s, i == row ? ACCENT : DIM, 0);
        if (listing && strcmp(entries[i], "Empty"))
            DrawRectangleRec((Rectangle){x+255*s, sy, 20*s, 17*s}, colors[i]);
    }
    text("UP / DOWN   ENTER SELECT   G CLOSE", x+16*s, y+125*s, 11*s, DIM, 0);
}

// ---- the radar

static float zoom_m = 90;

static void radar(int w, int h, float S)
{
    if (!map_ok && nlanes > 0) build_map();
    Ped *pl = &peds[PLAYER];
    Vector3 pp = pl->car >= 0 && cars[pl->car].used ? cars[pl->car].pos : pl->pos;
    float R = 132 * S, M = fmaxf(18, 30 * S);
    Vector2 c = { M + R + 4 * S, h - M - R - 2 * S };
    Vector3 f = Vector3Subtract(cam.target, cam.position);
    f.y = 0;
    f = Vector3Length(f) > 0.01f ? Vector3Normalize(f) : (Vector3){ 0, 0, 1 };
    float spd = pl->car >= 0 ? fabsf(car_speed(&cars[pl->car])) : 0;
    zoom_m += (100 + Clamp(spd, 0, 36) * 1.6f - zoom_m) * 0.06f;
    View v = { c, R / zoom_m, pp, f, { -f.z, 0, f.x } };

    DrawCircleV(c, R + 3 * S, (Color){ 6, 8, 12, 200 });
    if (map_ok) map_disc(&v, R);
    else DrawCircleV(c, R, (Color){ 31, 35, 43, 255 });
    route_draw(&v, R - 2, S);

    // everything below is clipped to the disc by hand
    #define INSIDE(p, slack) (Vector2Distance(p, c) < R - (slack))
    float t = game_s;

    for (int i = 0; i < nshops; i++) {
        Vector2 p = to_screen(&v, shops[i].door);
        if (!INSIDE(p, 10 * S)) continue;
        bool cool = game_s - shops[i].robbed_at < 300;
        blip(p, cool ? MK_STORE_CLOSED : MK_STORE, 6.6f * S, S);
    }
    PickView pk[96];
    int np = pickups_view(pk, 96);
    for (int i = 0; i < np; i++) {
        Vector2 p = to_screen(&v, pk[i].pos);
        if (!INSIDE(p, 6 * S) || pk[i].type == PK_CASH) continue;
        if (pk[i].type == PK_HEALTH) cross(p, 3.2f * S, 1.8f * S, INK);
        else if (pk[i].type == PK_ARMOR) cross(p, 3.2f * S, 1.8f * S, STEEL);
        else diamond(p, 3.2f * S, alpha(INK, 0.85f));
    }
    // places that matter hug the rim when they are off the radar
    Vector3 places[2] = { police_pos, hospital_pos };
    for (int i = 0; i < 2; i++) {
        Vector2 p = to_screen(&v, places[i]);
        float d = Vector2Distance(p, c);
        if (d > R - 10 * S) p = Vector2Add(c, Vector2Scale(Vector2Subtract(p, c), (R - 10 * S) / d));
        blip(p, MK_POLICE + i, 6.6f * S, S);
    }

    for (int i = 0; i < MAX_MARKERS; i++) {
        int kind = marks[i].kind - 1;
        if (kind < 0 || (kind == MK_STASH && Vector3Distance(pp, marks[i].p) > 30)) continue;
        Vector2 p = to_screen(&v, marks[i].p);
        float d = Vector2Distance(p, c);
        if (d > R - 10 * S) p = Vector2Add(c, Vector2Scale(Vector2Subtract(p, c), (R - 10 * S) / d));
        blip(p, kind, 6.6f * S, S);
    }

    CopView cv[40];
    int nc = cops_view(cv, 40);
    if (heat_search > 0) {
        Vector2 sc = to_screen(&v, last_seen);
        float rad = (30 + heat_search * 2.5f) * v.s;
        float d = Vector2Distance(sc, c);
        if (d < R + rad) {
            // draw the zone as a ring of short arcs that stay inside the disc
            for (int i = 0; i < 48; i++) {
                float a = i * 2 * PI / 48;
                Vector2 p = { sc.x + sinf(a) * rad, sc.y - cosf(a) * rad };
                if (INSIDE(p, 3 * S)) DrawCircleV(p, 1.6f * S, alpha(ACCENT, 0.8f));
            }
        }
        for (int i = 0; i < nc; i++) {
            if (!cv[i].searching) continue;
            Vector2 o = to_screen(&v, cv[i].pos);
            Color col = alpha(i % 2 ? COPBLUE : DANGER, 0.22f);
            float yaw = cv[i].yaw;
            Vector2 pts[6];
            for (int k = 0; k < 6; k++) {
                float a = yaw + (k - 2.5f) / 2.5f * 0.9f;
                Vector3 wp = Vector3Add(cv[i].pos, (Vector3){ sinf(a) * 38, 0, cosf(a) * 38 });
                pts[k] = to_screen(&v, wp);
                float dd = Vector2Distance(pts[k], c);
                if (dd > R - 2 * S) pts[k] = Vector2Add(c, Vector2Scale(Vector2Subtract(pts[k], c), (R - 2 * S) / dd));
            }
            if (!INSIDE(o, 0)) continue;
            for (int k = 0; k < 5; k++) DrawTriangle(o, pts[k + 1], pts[k], col);
        }
    }
    for (int i = 0; i < nc; i++) {
        Vector2 p = to_screen(&v, cv[i].pos);
        if (!INSIDE(p, 3 * S)) continue;
        bool on = fmodf(t * 3 + i * 0.37f, 1) < 0.55f;
        Color col = (i + (int)(t * 3)) % 2 ? DANGER : COPBLUE;
        DrawCircleV(p, 4.6f * S, (Color){ 6, 8, 12, 220 });
        DrawCircleV(p, 3.2f * S, on ? col : alpha(col, 0.45f));
    }

    // the player, pointing where the body points
    float yaw = pl->car >= 0 && cars[pl->car].used ? atan2f(car_fwd(&cars[pl->car]).x, car_fwd(&cars[pl->car]).z) : pl->yaw;
    float rel = atan2f(f.x, f.z) - yaw;
    Vector2 a = { c.x + sinf(rel) * 9 * S, c.y - cosf(rel) * 9 * S };
    Vector2 b = { c.x + sinf(rel + 2.5f) * 7 * S, c.y - cosf(rel + 2.5f) * 7 * S };
    Vector2 d = { c.x + sinf(rel - 2.5f) * 7 * S, c.y - cosf(rel - 2.5f) * 7 * S };
    DrawTriangle(a, d, b, INK);
    DrawTriangleLines(a, d, b, (Color){ 0, 0, 0, 200 });

    DrawRing(c, R - 1, R + 2.5f * S, 0, 360, 72, (Color){ 238, 240, 244, 200 });
    // north
    Vector2 np_ = to_screen(&v, (Vector3){ pp.x, 0, pp.z + 1000 });
    Vector2 dir = Vector2Normalize(Vector2Subtract(np_, c));
    Vector2 npos = Vector2Add(c, Vector2Scale(dir, R + 11 * S));
    text("N", npos.x, npos.y - 5 * S, 10 * S, alpha(INK, 0.8f), 1);

    // health and armour to the right of the radar
    float bx = c.x + R + 18 * S, bw = 190 * S, bh = 9 * S;
    float hp = pl->health / 100, ar = pl->armor / 100;
    float hy = c.y + R * 0.18f, ay = hy + 38 * S;
    bool low = pl->health < 30;
    Color hc = low && fmodf(game_s * 3, 1) < 0.5f ? DANGER : ACCENT;
    char num[16];
    text("HEALTH", bx, hy - 17 * S, 11 * S, DIM, 0);
    snprintf(num, sizeof num, "%d", (int)ceilf(fmaxf(pl->health, 0)));
    text(num, bx + bw, hy - 17 * S, 11 * S, INK, 2);
    bar((Rectangle){ bx, hy, bw, bh }, hp, hc);
    text("ARMOR", bx, ay - 17 * S, 11 * S, DIM, 0);
    snprintf(num, sizeof num, "%d", (int)ceilf(pl->armor));
    text(num, bx + bw, ay - 17 * S, 11 * S, pl->armor > 0 ? INK : DIM, 2);
    bar((Rectangle){ bx, ay, bw, bh }, ar, STEEL);
    #undef INSIDE
}

// ---- top right: heat, money, weapon

static int shown_cash = -1, last_cash, gain;
static float shown_cash_f;
static float gain_t;

static void status(int w, int h, float S)
{
    Ped *pl = &peds[PLAYER];
    float M = fmaxf(18, 30 * S), x = w - M, y = M;
    // heat shields
    float sw = 12 * S, sh = 14 * S, gap = 8 * S;
    bool flash = heat_search > 0 && fmodf(game_s * 2.5f, 1) < 0.5f;
    for (int i = 0; i < 5; i++) {
        Vector2 c = { x - sw - (4 - i) * (2 * sw + gap), y + sh };
        bool on = i < heat;
        if (on && flash) shield(c, sw, sh, ACCENT, ACCENT, false);
        else if (on) shield(c, sw, sh, ACCENT, ACCENT, true);
        else shield(c, sw, sh, ACCENT, (Color){ 255, 255, 255, 70 }, false);
    }
    y += 2 * sh + 18 * S;

    // money
    if (shown_cash < 0) { shown_cash = last_cash = cash; shown_cash_f = cash; }
    if (cash != last_cash) {
        if (cash > last_cash) { gain = game_s - gain_t < 1.6f ? gain + cash - last_cash : cash - last_cash; gain_t = game_s; }
        last_cash = cash;
    }
    // exponential catch-up off game_s, about 0.8 s to settle
    static float cash_t = -1;
    float cdt = cash_t < 0 ? 0 : Clamp(game_s - cash_t, 0, 0.25f);
    cash_t = game_s;
    float cdiff = cash - shown_cash_f;
    shown_cash_f += cdiff * (1 - expf(-cdt * 6));
    if (fabsf(cash - shown_cash_f) < 0.5f) shown_cash_f = cash;
    shown_cash = (int)roundf(shown_cash_f);
    char buf[32];
    thousands(shown_cash, buf, sizeof buf);
    float msize = 38 * S;
    text(buf, x, y, msize, INK, 2);
    if (game_s - gain_t < 1.6f && gain > 0) {
        char g[32];
        thousands(gain, g + 1, sizeof g - 1);
        g[0] = '+';
        float a = Clamp((1.6f - (game_s - gain_t)) / 0.5f, 0, 1);
        text(g, x, y + msize + 6 * S, 17 * S, alpha(ACCENT, a), 2);
    }
    y += msize + 34 * S;

    // weapon
    const Weapon *wp = &weapons[pl->weapon];
    float tw = 0;
    char ammo[32] = "";
    if (pl->weapon != W_FIST) {
        snprintf(ammo, sizeof ammo, "%d", pl->clip_ammo);
        char res[16];
        snprintf(res, sizeof res, "/%d", pl->ammo[pl->weapon]);
        float rs = 17 * S;
        text(res, x, y + 8 * S, rs, DIM, 2);
        tw = text_w(res, rs) + 6 * S;
        text(ammo, x - tw, y, 26 * S, pl->clip_ammo == 0 ? DANGER : INK, 2);
        tw += text_w(ammo, 26 * S) + 14 * S;
    }
    text(wp->name, x - tw, y + 8 * S, 15 * S, DIM, 2);
    if (pl->reload_s > 0) {
        float k = 1 - pl->reload_s / wp->reload_s;
        bar((Rectangle){ x - 120 * S, y + 36 * S, 120 * S, 4 * S }, k, ACCENT);
    }
}

// ---- messages, district, crosshair, speedometer

static char dist_name[24];
static float dist_t = -10;

static void messages(int w, int h, float S)
{
    for (int i = nmsg - 1; i >= 0; i--) {
        Msg *m = &msgs[i];
        float left = m->until - game_s;
        if (left <= 0) { memmove(m, m + 1, (nmsg - i - 1) * sizeof *m); nmsg--; continue; }
    }
    float base = h - 190 * S;
    for (int i = nmsg - 1, k = 0; i >= 0; i--, k++) {
        Msg *m = &msgs[i];
        float left = m->until - game_s, age = game_s - m->born;
        float a = Clamp(fminf(left / 0.4f, age / 0.12f + 0.3f), 0, 1) * (k ? 0.65f : 1);
        float size = 26 * S;
        text(m->t, w * 0.5f, base - k * 34 * S + (1 - Clamp(age / 0.15f, 0, 1)) * 6 * S, size, alpha(INK, a), 1);
    }
}

static void district_banner(int w, int h, float S)
{
    Ped *pl = &peds[PLAYER];
    Vector3 pp = pl->car >= 0 && cars[pl->car].used ? cars[pl->car].pos : pl->pos;
    const char *n = district(pp);
    if (strcmp(n, dist_name)) {
        if (game_s - dist_t > 0.5f || !dist_name[0]) dist_t = game_s;
        if (dist_name[0] || game_s > 1) dist_t = game_s;
        snprintf(dist_name, sizeof dist_name, "%s", n);
    }
    float age = game_s - dist_t;
    if (age > 4.5f || age < 0) return;
    float a = Clamp(fminf(age / 0.35f, (4.5f - age) / 0.8f), 0, 1);
    float M = fmaxf(18, 30 * S);
    float xo = (1 - Clamp(age / 0.35f, 0, 1)) * -18 * S;
    DrawRectangle((int)(M + xo), (int)(M + 2 * S), (int)(3 * S), (int)(34 * S), alpha(ACCENT, a));
    text(dist_name, M + 14 * S + xo, M + 4 * S, 30 * S, alpha(INK, a), 0);
}

static void crosshair(int w, int h, float S)
{
    Ped *pl = &peds[PLAYER];
    if (mode != MODE_PLAY || !pl->aiming || pl->car >= 0) return;
    float rf; int rcash;
    if (rob_view(&rf, &rcash)) {
        float bw = 90 * S, by = h / 2.0f + 36 * S;
        char b[24];
        snprintf(b, sizeof b, "$%d", rcash);
        bar((Rectangle){ w / 2.0f - bw / 2, by, bw, 6 * S }, rf, ACCENT);
        text(b, w / 2.0f, by + 12 * S, 16 * S, INK, 1);
    }
    bool over = aim_target >= 0 && peds[aim_target].used && peds[aim_target].state != PS_DEAD;
    Color c = over ? DANGER : INK;
    float cx = w / 2.0f, cy = h / 2.0f, g = 7 * S, l = 8 * S, th = fmaxf(1.5f, 2 * S);
    Color shadow = { 0, 0, 0, 120 };
    for (int pass = 0; pass < 2; pass++) {
        float o = pass == 0 ? 1.2f : 0;
        Color col = pass == 0 ? shadow : c;
        DrawLineEx((Vector2){ cx - g - l + o, cy + o }, (Vector2){ cx - g + o, cy + o }, th, col);
        DrawLineEx((Vector2){ cx + g + o, cy + o }, (Vector2){ cx + g + l + o, cy + o }, th, col);
        DrawLineEx((Vector2){ cx + o, cy - g - l + o }, (Vector2){ cx + o, cy - g + o }, th, col);
        DrawLineEx((Vector2){ cx + o, cy + g + o }, (Vector2){ cx + o, cy + g + l + o }, th, col);
        DrawCircleV((Vector2){ cx + o, cy + o }, fmaxf(1.4f, 1.6f * S), col);
    }
}

static void speedo(int w, int h, float S)
{
    Ped *pl = &peds[PLAYER];
    if (pl->car < 0 || !cars[pl->car].used) return;
    Car *c = &cars[pl->car];
    S = fmaxf(0.35f, S);
    float M = fmaxf(12, 26 * S), x = w - M, y = h - M;
    int kmh = (int)(fabsf(car_speed(c)) * 3.6f + 0.5f);
    char b[16];
    snprintf(b, sizeof b, "%d", kmh);
    float size = 46 * S, unit = fmaxf(7, 12 * S), bottom = y - 15 * S;
    text("KM/H", x, bottom - unit, unit, INK, 2);
    text(b, x - text_w("KM/H", unit) - 11 * S, bottom - size, size, INK, 2);
    float hk = Clamp(c->health / 1000, 0, 1);
    Color col = hk < 0.35f ? (fmodf(game_s * 4, 1) < 0.5f ? DANGER : alpha(DANGER, 0.5f)) : ACCENT;
    bar((Rectangle){ x - 122 * S, y - 4 * S, 122 * S, 4 * S }, hk, col);
    if (c->health < 150) text("ENGINE FIRE", x, bottom - size - 20 * S, 13 * S, DANGER, 2);
}

// ---- full-screen states

static float mode_t;

static void end_card(int w, int h, float S)
{
    float age = game_s - mode_t;
    float a = Clamp(age / 1.2f, 0, 1);
    DrawRectangle(0, 0, w, h, (Color){ 4, 5, 8, (unsigned char)(170 * a) });
    bool dead = mode == MODE_DEAD;
    const char *title = dead ? "FLATLINED" : "ARRESTED";
    float k = Clamp((age - 0.35f) / 0.5f, 0, 1);
    float size = 120 * S;
    float ty = h * 0.42f - size / 2;
    text(title, w / 2.0f, ty + (1 - k) * 14 * S, size, alpha(INK, k), 1);
    float lw = text_w(title, size);
    DrawRectangle((int)(w / 2 - lw / 2), (int)(ty + size + 18 * S), (int)(lw * k), (int)(4 * S), alpha(ACCENT, k));
    char fee[32];
    snprintf(fee, sizeof fee, "-$%d", dead ? 500 : 250);
    float k2 = Clamp((age - 0.9f) / 0.5f, 0, 1);
    text(fee, w / 2.0f, ty + size + 44 * S, 38 * S, alpha(ACCENT, k2), 1);
    text(dead ? "Patched up at Mercy General" : "Released from the Civic Center", w / 2.0f, ty + size + 96 * S, 17 * S, alpha(DIM, k2), 1);
}

enum { MENU_ROOT, MENU_SETTINGS, MENU_CONTROLS, MENU_CREDITS, MENU_MAP, MENU_CHEAT, MENU_MULTI };
static int menu_page, menu_row, map_back;
static float map_zoom = 1;
static float map_zoom_goal = 1;
static Vector3 map_pan;
static Vector2 map_press, map_click;
static bool map_drag, map_pressed;
static double map_clicked;
static int map_hover = -1, map_leaving = -1;
static float hover_scale, leaving_scale;
bool show_fps;
static char cheat_code[12];
static int cheat_len;
static const char *const title_rows[] = { "Continue", "New game", "Settings", "Controls", "Credits", "Multiplayer", "Quit game" };
static const char *const pause_rows[] = { "Resume", "Save game", "Map", "Settings", "Controls", "Return to main menu" };
static const char *const setting_rows[] = { "Graphics", "Master volume", "Vehicle volume", "Sound effects",
                                            "Camera distance", "Display", "Show FPS", "Map", "Back" };
static int *const volumes[] = { &audio_volume, &vehicle_volume, &effects_volume };

static Rectangle map_area(int w, int h)
{
    float side = fminf(h * 0.79f, w * 0.90f);
    return (Rectangle){ (w - side) / 2, (h - side) / 2, side, side };
}

static float menu_scale(int w, int h)
{
    return Clamp(fminf(w / 690.0f, h / 510.0f), 0.24f, 1.45f);
}

static Rectangle menu_item(int w, int h, int row)
{
    float s = menu_scale(w, h);
    return (Rectangle){ 34*s, h * 0.375f + row * 32*s, 326*s, 29*s };
}

void hud_menu_reset(void) { menu_page = MENU_ROOT; menu_row = mode == MODE_TITLE && !continue_available; }

void hud_cheat_open(void)
{
    menu_page = MENU_CHEAT;
    cheat_code[0] = '\0';
    cheat_len = 0;
    while (GetCharPressed()) {}
}

static void open_map(void)
{
    map_back = menu_page;
    menu_page = MENU_MAP;
    map_zoom = map_zoom_goal = 1.6f;
    map_pan = map_player();
    map_drag = map_pressed = false;
    map_clicked = -1;
    map_hover = map_leaving = -1;
    hover_scale = leaving_scale = 0;
}

static View map_view(int w, int h, Rectangle area, bool interactive)
{
    return (View){ {w * .5f, h * .5f}, area.width * (interactive ? map_zoom : 1) / MAP_M,
                   interactive ? map_pan : (Vector3){0}, {0,0,1}, {-1,0,0} };
}

static bool map_icon(int i, Vector3 *at)
{
    if (i < MAX_MARKERS) {
        if (!marks[i].kind || marks[i].kind == MK_STASH + 1) return false;
        *at = marks[i].p;
    } else if (i < MAX_MARKERS + 2) *at = i == MAX_MARKERS ? police_pos : hospital_pos;
    else *at = shops[i - MAX_MARKERS - 2].door;
    return true;
}

static float map_icon_radius(int i, float S, bool interactive)
{
    float scale = !interactive ? 0 : i == map_hover ? hover_scale : i == map_leaving ? leaving_scale : 0;
    return (9.6f + 1.62f * scale) * S;
}

static void map_input(int w, int h)
{
    Rectangle r = map_area(w, h);
    Vector2 m = GetMousePosition();
    bool inside = CheckCollisionPointRec(m, r);
    float zoom = (inside ? GetMouseWheelMove() : 0) + IsKeyPressed(KEY_EQUAL) - IsKeyPressed(KEY_MINUS);
    map_zoom_goal = Clamp(map_zoom_goal * powf(1.25f, zoom), 1, 4);
    float old_zoom = map_zoom;
    map_zoom = Lerp(map_zoom, map_zoom_goal, 1 - expf(-18 * GetFrameTime()));
    float scale = r.width * map_zoom / MAP_M;
    Vector2 offset = {m.x - w * .5f, m.y - h * .5f};
    if (inside) {
        float change = (1 - map_zoom / old_zoom) / scale;
        map_pan.x += change * offset.x;
        map_pan.z += change * offset.y;
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !map_pressed) map_drag = false;
    if (inside && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        map_pressed = true;
        map_drag = false;
        map_press = m;
    }
    if (map_pressed && Vector2DistanceSqr(m, map_press) > 16) map_drag = true;
    Vector2 pan = map_pressed && map_drag && IsMouseButtonDown(MOUSE_BUTTON_LEFT) ? GetMouseDelta() : (Vector2){0};
    pan.x += (IsKeyDown(KEY_LEFT) - IsKeyDown(KEY_RIGHT)) * GetFrameTime() * 340;
    pan.y += (IsKeyDown(KEY_UP) - IsKeyDown(KEY_DOWN)) * GetFrameTime() * 340;
    float range = MAP_M * (0.5f - 0.28f / map_zoom);
    map_pan.x = Clamp(map_pan.x + pan.x / scale, -range, range);
    map_pan.z = Clamp(map_pan.z + pan.y / scale, -range, range);
    float ui_scale = Clamp(fminf(h / 1080.0f, w / 1250.0f), .40f, 1.45f);
    View v = map_view(w, h, r, true);
    int next = -1;
    float best = 0;
    if (inside && !map_drag) {
        for (int i = 0; i < MAX_MARKERS + 2 + nshops; i++) {
            Vector3 at;
            if (!map_icon(i, &at)) continue;
            Vector2 pos = to_screen(&v, at);
            float d2 = Vector2DistanceSqr(pos, m);
            float radius = (i == map_hover ? 15.6f : 12) * ui_scale;
            if (!CheckCollisionPointRec(pos, r) || d2 > radius * radius) continue;
            if (i == map_hover) { next = i; break; }
            if (next < 0 || d2 < best) { next = i; best = d2; }
        }
    }
    if (next != map_hover) {
        float next_scale = next == map_leaving ? leaving_scale : 0;
        map_leaving = map_hover;
        leaving_scale = hover_scale;
        map_hover = next;
        hover_scale = next_scale;
    }
    float step = 1 - expf(-15 * GetFrameTime());
    hover_scale = Lerp(hover_scale, 1, step);
    leaving_scale = Lerp(leaving_scale, 0, step);
    bool double_click = false;
    if (map_pressed && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        double now = GetTime();
        if (!map_drag && inside) {
            double_click = now - map_clicked < .35 && Vector2DistanceSqr(m, map_click) < 64;
            map_clicked = double_click ? -1 : now;
            map_click = m;
        }
        map_pressed = false;
    }
    if (double_click) {
        Vector3 at = {map_pan.x - (m.x - w * .5f) / scale, 0, map_pan.z - (m.y - h * .5f) / scale};
        if (map_hover >= 0) map_icon(map_hover, &at);
        int lane = nearest_lane(at, 60);
        if (lane >= 0) {
            waypoint = road_projection(at, lanes[lane].a, lanes[lane].b);
            waypoint_set = true;
            route_marker = -1;
            hud_navigation_tick();
        }
    } else if (inside && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        waypoint_set = false;
        route_marker = -1;
        hud_navigation_tick();
    }
}

enum { MP_HOME, MP_HOST, MP_JOIN, MP_LAN, MP_CHARACTER, MP_SETTINGS };
enum { EDIT_NONE, EDIT_RELAY, EDIT_CODE, EDIT_ADDRESS, EDIT_NAME, EDIT_ROOM_PASSWORD, EDIT_JOIN_PASSWORD };
static int lobby_page, editing_address;
static char address[49], net_notice[96];

bool hud_character_preview(void)
{
    return mode == MODE_TITLE && menu_page == MENU_MULTI && lobby_page == MP_CHARACTER;
}

void hud_multiplayer_return(const char *notice)
{
    snprintf(net_notice, sizeof net_notice, "%s", notice);
    menu_page = MENU_MULTI;
    menu_row = lobby_page = editing_address = 0;
}

static bool lobby_active(void)
{
    enum NetGameStatus state = ng_status();
    return state == NG_HOST || state == NG_JOINING || state == NG_GUEST;
}

static bool lobby_has_share_code(void)
{
    return ng_status() == NG_HOST && ng_invite()[0];
}

static int lobby_rows(void)
{
    static const int rows[] = {6, 3, 5, 5, 4, 6};
    return lobby_active() ? 2 + lobby_has_share_code() : rows[lobby_page];
}

static Rectangle lobby_item(int w, int h, int row)
{
    float s = menu_scale(w, h);
    return (Rectangle){.06f*w, .29f*h + row*30*s, .39f*w, 26*s};
}

static void edit_lobby_field(int field, const char *value)
{
    editing_address = field;
    snprintf(address, sizeof address, "%s", value);
    while (GetCharPressed()) {}
}

static void submit_lobby_field(uint32_t seed)
{
    switch (editing_address) {
    case EDIT_RELAY:
        memcpy(multi_relay, address, strlen(address) + 1);
        multi_profile_save();
        break;
    case EDIT_CODE: if (address[0]) multi_open_relay(address, false, seed); break;
    case EDIT_ADDRESS: if (address[0]) multi_open(address, seed); break;
    case EDIT_NAME:
        memcpy(multi_profile.name, address, strlen(address) + 1);
        multi_profile_save();
        break;
    case EDIT_ROOM_PASSWORD: memcpy(multi_rules.password, address, strlen(address) + 1); break;
    case EDIT_JOIN_PASSWORD: memcpy(multi_join_password, address, strlen(address) + 1); break;
    }
    editing_address = 0;
    if (lobby_active()) menu_row = 0;
}

static bool lobby_char(int c)
{
    if (c < 32 || c >= 127) return false;
    if (editing_address == EDIT_CODE) return isxdigit(c) || c == '/' || c == '.';
    if (editing_address <= EDIT_ADDRESS) return isdigit(c) || c == '.';
    return isalnum(c) || c == ' ' || c == '-' || c == '_';
}

static int lobby_menu(int w, int h, uint32_t seed, bool back)
{
    if (editing_address) {
        if (back) { editing_address = 0; return MENU_NONE; }
        size_t n = strlen(address);
        unsigned max = editing_address == EDIT_CODE ? 48 : editing_address >= EDIT_ROOM_PASSWORD ? 16 : 15;
        if ((IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) && IsKeyPressed(KEY_V)) {
            const char *paste = GetClipboardText();
            if (paste && strlen(paste) <= max) {
                n = 0;
                for (; *paste; paste++) if (lobby_char((unsigned char)*paste)) address[n++] = *paste;
                address[n] = 0;
            }
        }
        for (int c; (c = GetCharPressed()) != 0;)
            if (n < max && lobby_char(c)) { address[n++] = (char)c; address[n] = 0; }
        if (IsKeyPressed(KEY_BACKSPACE) && n) address[--n] = 0;
        if (IsKeyPressed(KEY_ENTER)) submit_lobby_field(seed);
        return MENU_NONE;
    }
    if (back) {
        if (lobby_active() || ng_status() == NG_ERROR) multi_close();
        else if (lobby_page == MP_HOME) { hud_menu_reset(); return MENU_NONE; }
        lobby_page = menu_row = 0;
        return MENU_NONE;
    }
    int count = lobby_rows();
    if (menu_row >= count) menu_row = 0;
    bool pad = IsGamepadAvailable(0);
    if (IsKeyPressed(KEY_UP) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_UP)))
        menu_row = (menu_row + count - 1) % count;
    if (IsKeyPressed(KEY_DOWN) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)))
        menu_row = (menu_row + 1) % count;
    bool click = false;
    for (int i = 0; i < count; i++) {
        if (!CheckCollisionPointRec(GetMousePosition(), lobby_item(w, h, i))) continue;
        click = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        if (click || Vector2LengthSqr(GetMouseDelta()) > .01f) menu_row = i;
        break;
    }
    bool adjust = !lobby_active() && ((lobby_page == MP_CHARACTER && (menu_row == 1 || menu_row == 2)) ||
                                      (lobby_page == MP_SETTINGS && menu_row < 4));
    bool left = adjust && (IsKeyPressed(KEY_LEFT) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT)));
    bool right = adjust && (IsKeyPressed(KEY_RIGHT) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)));
    if (!click && !left && !right && !IsKeyPressed(KEY_ENTER) &&
        !(pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) return MENU_NONE;
    int direction = left ? -1 : 1;
    net_notice[0] = 0;
    if (lobby_active()) {
        if (menu_row == 0 && multi_ready()) return MENU_ONLINE;
        if (menu_row == 1 && lobby_has_share_code()) {
            SetClipboardText(ng_invite());
            snprintf(net_notice, sizeof net_notice, "Room code copied");
        }
        if (menu_row == count - 1) { multi_close(); menu_row = 0; }
        return MENU_NONE;
    }
    if (lobby_page == MP_HOME) {
        if (menu_row == 5) { hud_menu_reset(); return MENU_NONE; }
        lobby_page = menu_row + 1;
        menu_row = 0;
    } else if (lobby_page == MP_HOST) {
        if (menu_row == 0 && multi_relay[0]) multi_create_room(seed);
        else if (menu_row < 2) edit_lobby_field(EDIT_RELAY, multi_relay);
        else lobby_page = menu_row = 0;
    } else if (lobby_page == MP_JOIN) {
        if (menu_row == 0) edit_lobby_field(EDIT_CODE, "");
        if (menu_row == 1 && multi_relay[0]) { multi_find_room(seed); menu_row = 0; }
        else if (menu_row == 1 || menu_row == 3) edit_lobby_field(EDIT_RELAY, multi_relay);
        if (menu_row == 2) edit_lobby_field(EDIT_JOIN_PASSWORD, multi_join_password);
        if (menu_row == 4) lobby_page = menu_row = 0;
    } else if (lobby_page == MP_LAN) {
        if (menu_row < 2) { multi_open(menu_row == 0 ? NULL : "", seed); menu_row = 0; }
        else if (menu_row == 2) edit_lobby_field(EDIT_ADDRESS, "");
        else if (menu_row == 3) edit_lobby_field(EDIT_JOIN_PASSWORD, multi_join_password);
        else lobby_page = menu_row = 0;
    } else if (lobby_page == MP_CHARACTER) {
        if (menu_row == 0) edit_lobby_field(EDIT_NAME, multi_profile.name);
        else if (menu_row == 1) multi_profile.outfit = (multi_profile.outfit + MULTI_COLORS + direction) % MULTI_COLORS;
        else if (menu_row == 2) multi_profile.skin = (multi_profile.skin + MULTI_COLORS + direction) % MULTI_COLORS;
        else lobby_page = menu_row = 0;
        multi_profile_save();
    } else {
        if (menu_row == 0) multi_rules.flags ^= ROOM_COLLISION;
        if (menu_row == 1) multi_rules.flags ^= ROOM_DAMAGE;
        if (menu_row == 2) multi_rules.capacity = 2 + (multi_rules.capacity - 2 + 7 + direction) % 7;
        if (menu_row == 3) multi_rules.flags ^= ROOM_PUBLIC;
        if (menu_row == 4) edit_lobby_field(EDIT_ROOM_PASSWORD, multi_rules.password);
        if (menu_row == 5) lobby_page = menu_row = 0;
    }
    return MENU_NONE;
}

static void draw_lobby(int w, int h, float s)
{
    static const char *const headings[] = {"Multiplayer", "Host game", "Join game", "LAN multiplayer",
                                          "Character customization", "Room settings"};
    static const char *const rows[][6] = {
        {"Host game", "Join game", "LAN multiplayer", "Character customization", "Room settings", "Back"},
        {"Create internet room", "Relay address", "Back"},
        {"Enter room code", "Find public room", "Join password", "Relay address", "Back"},
        {"Host LAN game", "Find LAN game", "Join by IP", "Join password", "Back"},
        {"Character name", "Outfit color", "Skin color", "Done"},
        {"Player collision", "Friendly fire", "Player limit", "Internet visibility", "Room password", "Back"}
    };
    Color panel = {11,16,24,244};
    float x = .06f*w;
    DrawRectangle(0, 0, w, h, (Color){5,8,13,hud_character_preview() ? 40 : 130});
    DrawRectangleRec((Rectangle){.037f*w,.10f*h,.44f*w,.81f*h}, panel);
    text(headings[lobby_page], x, .15f*h, 22*s, ACCENT, 0);
    DrawRectangle((int)x, (int)(.227f*h), (int)(.39f*w), 1, DIM);
    if (editing_address) {
        bool secret = editing_address == EDIT_ROOM_PASSWORD || editing_address == EDIT_JOIN_PASSWORD;
        char hidden[17] = {0};
        if (secret) memset(hidden, '*', strlen(address));
        text(editing_address == EDIT_CODE ? "Room code" : editing_address == EDIT_NAME ? "Character name" :
             secret ? "Password" : "IPv4 address", x, .30f*h, 15*s, INK, 0);
        DrawRectangleRec((Rectangle){x,.39f*h,.39f*w,35*s}, (Color){37,47,60,255});
        text(address[0] ? secret ? hidden : address : "_", x + 8*s, .39f*h + 9*s,
             editing_address == EDIT_CODE ? 8*s : 14*s, INK, 0);
        text("Enter confirm   Ctrl V paste   Esc back", x, .58f*h, 10*s, DIM, 0);
        return;
    }
    bool active = lobby_active();
    for (int i = 0; i < lobby_rows(); i++) {
        Rectangle box = lobby_item(w, h, i);
        if (i == menu_row) {
            DrawRectangleRec(box, (Color){37,47,60,255});
            DrawRectangle((int)box.x, (int)box.y, 2, (int)box.height, ACCENT);
        }
        const char *label = active ? i == 0 ? (multi_ready() ? "Enter city" : "Waiting for host") :
                          i == 1 && lobby_has_share_code() ? "Copy room code" : "Leave room" : rows[lobby_page][i];
        text(label, box.x + 8*s, box.y + 8*s, 13*s, i == menu_row ? ACCENT : INK, 0);
        const char *value = NULL;
        if (!active && lobby_page == MP_SETTINGS) {
            if (i < 2) value = (multi_rules.flags & (1u << i)) ? "On" : "Off";
            if (i == 2) value = TextFormat("%u", multi_rules.capacity);
            if (i == 3) value = multi_rules.flags & ROOM_PUBLIC ? "Public" : "Private";
            if (i == 4) value = multi_rules.password[0] ? "Set" : "None";
        }
        if (!active && lobby_page == MP_CHARACTER) {
            if (i == 0) value = multi_profile.name;
            if (i == 1) value = TextFormat("%u", multi_profile.outfit + 1);
            if (i == 2) value = TextFormat("%u", multi_profile.skin + 1);
        }
        if (value) text(value, box.x + box.width - 4*s, box.y + 8*s, 11*s, DIM, 2);
    }
    const char *notice = net_notice[0] ? net_notice : ng_message();
    if (notice[0]) text(notice, x, .84f*h, 10*s, ng_status() == NG_ERROR ? ACCENT : INK, 0);
    if (active) {
        unsigned mask = ng_roster(), count = 0;
        for (int i = 0; i < NET_PLAYERS; i++) count += (mask >> i) & 1u;
        float rx = .55f*w;
        DrawRectangleRec((Rectangle){.52f*w,.15f*h,.42f*w,.69f*h}, panel);
        text(TextFormat("Lobby   %u / %u", count, multi_room_capacity()), rx, .205f*h, 17*s, ACCENT, 0);
        for (int i = 0; i < NET_PLAYERS; i++) if (mask & (1u << i)) {
            text(TextFormat("%s%s", multi_profile_at(i)->name, i == 0 ? "  HOST" : i == ng_slot() ? "  YOU" : ""),
                 rx, .29f*h + 23*s*i, 13*s, INK, 0);
        }
        if (ng_status() == NG_GUEST) text(TextFormat("%u MS RTT", ng_rtt()), rx, .77f*h, 12*s, DIM, 0);
    }
}

int hud_menu_update(int w, int h, uint32_t seed)
{
    bool pad = IsGamepadAvailable(0);
    bool back = IsKeyPressed(KEY_ESCAPE) || (menu_page != MENU_CHEAT && IsKeyPressed(KEY_P)) ||
        (pad && (IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) ||
                 IsGamepadButtonPressed(0, GAMEPAD_BUTTON_MIDDLE_RIGHT)));
    if (menu_page == MENU_MULTI) return lobby_menu(w, h, seed, IsKeyPressed(KEY_ESCAPE) || (back && !editing_address));
    if (menu_page == MENU_CHEAT) {
        if (back) return MENU_PLAY;
        for (int c; (c = GetCharPressed()) != 0;)
            if (c < 128 && isalnum(c) && cheat_len < (int)sizeof cheat_code - 1) {
                cheat_code[cheat_len++] = (char)toupper(c);
                cheat_code[cheat_len] = '\0';
            }
        if (IsKeyPressed(KEY_BACKSPACE) && cheat_len) cheat_code[--cheat_len] = '\0';
        if (!IsKeyPressed(KEY_ENTER)) return MENU_NONE;
        cheat_apply(cheat_code);
        return MENU_PLAY;
    }
    if (menu_page == MENU_MAP) {
        if (back || IsKeyPressed(KEY_M)) { menu_page = map_back; menu_row = 0; }
        else map_input(w, h);
        return MENU_NONE;
    }
    if (back) {
        if (menu_page != MENU_ROOT) hud_menu_reset();
        else if (mode == MODE_PAUSE) return MENU_PLAY;
        return MENU_NONE;
    }
    int count = menu_page == MENU_ROOT ? (mode == MODE_TITLE ? 7 : 6) : menu_page == MENU_SETTINGS ? 9 : 1;
    if (IsKeyPressed(KEY_UP) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_UP)))
        menu_row = (menu_row + count - 1) % count;
    if (IsKeyPressed(KEY_DOWN) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)))
        menu_row = (menu_row + 1) % count;

    Vector2 pointer = GetMousePosition();
    bool pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    bool pointer_moved = Vector2LengthSqr(GetMouseDelta()) > 0.01f;
    bool click = false;
    for (int i = 0; i < count; i++) {
        Rectangle box = menu_item(w, h, i);
        if (menu_page >= MENU_CONTROLS) box.y = h - 54 * menu_scale(w, h);
        if (!CheckCollisionPointRec(pointer, box)) continue;
        if (pressed || pointer_moved) menu_row = i;
        click = pressed;
        break;
    }
    bool choose = click || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) ||
        (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
    if (menu_page == MENU_SETTINGS && menu_row < 7) {
        int change = 0;
        if (IsKeyPressed(KEY_LEFT) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT))) change = -1;
        if (IsKeyPressed(KEY_RIGHT) || (pad && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT))) change = 1;
        if (choose) change = menu_row >= 1 && menu_row <= 3 && *volumes[menu_row - 1] == 10 ? -10 : 1;
        if (change) {
            if (menu_row == 0) render_quality = (render_quality + change + 3) % 3;
            else if (menu_row <= 3) *volumes[menu_row - 1] = (int)Clamp(*volumes[menu_row - 1] + change, 0, 10);
            else if (menu_row == 4) camera_distance_mode = (camera_distance_mode + change + 3) % 3;
            else if (menu_row == 5) display_toggle();
            else show_fps = !show_fps;
        }
        return MENU_NONE;
    }
    if (!choose) return MENU_NONE;
    if (menu_page != MENU_ROOT) {
        if (menu_page == MENU_SETTINGS && menu_row == 7 && mode == MODE_PAUSE) open_map();
        else hud_menu_reset();
        return MENU_NONE;
    }
    if (mode == MODE_TITLE) {
        if (menu_row == 0) return continue_available ? MENU_CONTINUE : MENU_NONE;
        if (menu_row == 1) return MENU_NEW;
        if (menu_row == 6) return MENU_QUIT;
        if (menu_row == 5) { hud_multiplayer_return(""); return MENU_NONE; }
        menu_page = menu_row - 1;
    } else {
        if (menu_row == 0) return MENU_PLAY;
        if (menu_row == 1) return MENU_SAVE;
        if (menu_row == 2) { open_map(); return MENU_NONE; }
        if (menu_row == 5) return MENU_TITLE;
        menu_page = menu_row - 2;
    }
    menu_row = 0;
    return MENU_NONE;
}

static void menu_screen(int w, int h)
{
    bool main_menu = mode == MODE_TITLE;
    float s = menu_scale(w, h), x = 34*s;
    if (menu_page == MENU_MULTI) { draw_lobby(w, h, s); return; }
    int width = (int)(395*s);
    DrawRectangle(0, 0, w, h, (Color){ 7, 10, 17, 99 });
    DrawRectangle(0, 0, width, h, (Color){ 11, 16, 24, 240 });
    DrawRectangle(width - (int)(2*s), 0, (int)fmaxf(1, 2*s), h, (Color){ 72, 85, 102, 190 });
    if (menu_page == MENU_ROOT && main_menu) {
        text("OUT ON", x, h * 0.13f, 23*s, ACCENT, 0);
        text("PAROLE", x, h * 0.20f, 57*s, INK, 0);
    } else {
        static const char *const headings[] = { "Paused", "Settings", "Controls", "Credits", "Map", "Cheats", "Multiplayer" };
        text(headings[menu_page], x, h * 0.16f, 38*s, INK, 0);
    }
    DrawRectangle((int)x, (int)(h * 0.34f), (int)(58*s), (int)fmaxf(1, 3*s), ACCENT);

    const char *const *rows = menu_page == MENU_SETTINGS ? setting_rows : main_menu ? title_rows : pause_rows;
    int count = menu_page == MENU_ROOT ? (mode == MODE_TITLE ? 7 : 6) : menu_page == MENU_SETTINGS ? 9 : 1;
    if (menu_page == MENU_CHEAT) {
        text(cheat_len ? cheat_code : "_", x, h * .43f, 25*s, ACCENT, 0);
        text("CAR / SEDAN / PICKUP / REPAIR / UPRIGHT", x, h * .54f, 11*s, INK, 0);
        text("DAY / NOON / SUNSET / HUD / PAINT", x, h * .59f, 11*s, INK, 0);
        text("Enter to apply  /  Esc to cancel", x, h * .66f, 12*s, DIM, 0);
        return;
    }
    if (menu_page == MENU_CONTROLS) {
        static const char *const controls[][2] = {
            {"WASD", "Move / drive"}, {"Mouse", "Look / aim"}, {"LMB / RMB", "Fire / aim"},
            {"Shift / Ctrl", "Sprint / crouch"}, {"Space", "Jump / handbrake"}, {"F / Enter", "Enter / exit car"},
            {"Q E / Wheel", "Weapons on foot"}, {"R / V", "Reload / camera"}, {"E / H in car", "Horn / headlights"},
            {"G / F2", "Garage / cheats"}, {"M / F11", "Map / fullscreen"}, {"Esc / P", "Pause"}
        };
        for (int i = 0; i < (int)(sizeof controls / sizeof controls[0]); i++) {
            float y = h * 0.38f + i * 20*s;
            text(controls[i][0], x, y, 12*s, ACCENT, 0);
            text(controls[i][1], x + 148*s, y, 12*s, INK, 0);
        }
    } else if (menu_page == MENU_CREDITS) {
        text("Game by shaydex-codes", x, h * 0.43f, 14*s, INK, 0);
        text("Fork development by AHCITY", x, h * 0.49f, 14*s, ACCENT, 0);
        text("Cars by Comrade1280", x, h * 0.55f, 13*s, DIM, 0);
        text("Models by Quaternius and Kazuma", x, h * 0.60f, 11*s, DIM, 0);
        text("Audio from Kenney and OpenGameArt", x, h * 0.65f, 11*s, DIM, 0);
        text("Built with raylib", x, h * 0.70f, 13*s, DIM, 0);
    }
    for (int i = 0; i < count; i++) {
        Rectangle box = menu_item(w, h, i);
        if (menu_page >= MENU_CONTROLS) box.y = h - 54*s;
        bool selected = i == menu_row;
        if (selected) {
            DrawRectangleRec(box, (Color){ 40, 49, 63, 250 });
            DrawRectangleRec((Rectangle){ box.x, box.y, 3*s, box.height }, ACCENT);
        }
        Color ink = menu_page == MENU_ROOT && main_menu && i == 0 && !continue_available ?
                    alpha(DIM, .52f) : selected ? INK : DIM;
        text(menu_page >= MENU_CONTROLS ? "Back" : rows[i], box.x + 12*s, box.y + 8*s, 15*s, ink, 0);
        if (menu_page == MENU_SETTINGS && i < 8) {
            static const char *const distances[] = { "Near", "Normal", "Far" };
            static const char *const quality[] = { "Low", "Medium", "High" };
            char percent[12];
            const char *value = i == 0 ? quality[render_quality] : i == 4 ? distances[camera_distance_mode] :
                i == 5 ? (IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) ? "Fullscreen" : "Windowed") :
                i == 6 ? (show_fps ? "On" : "Off") : i == 7 ? (main_menu ? "In game" : ">") : percent;
            if (i >= 1 && i <= 3) snprintf(percent, sizeof percent, "%d%%", *volumes[i - 1] * 10);
            text(value, box.x + box.width - 10*s, box.y + 11*s, 12*s, ACCENT, 2);
        }
    }
    if (multi_playing && menu_page == MENU_ROOT) {
        text(TextFormat("F3 Personal car / P%d", ng_slot() + 1), x, h * .88f, 12*s, INK, 0);
        if (multi_guest) text(TextFormat("%u MS RTT", ng_rtt()), x, h * .93f, 12*s, DIM, 0);
    }
    if (mode == MODE_PAUSE && menu_page == MENU_ROOT && nmsg && msgs[nmsg - 1].until > game_s &&
        (!strcmp(msgs[nmsg - 1].t, "Game saved") || !strcmp(msgs[nmsg - 1].t, "Save unavailable")))
        text(msgs[nmsg - 1].t, x + 12*s, h * 0.89f, 13*s, ACCENT, 0);
}

static void full_map(int w, int h, float S)
{
    if (!map_ok && nlanes > 0) build_map();
    if (!map_ok) return;
    Ped *pl = &peds[PLAYER];
    DrawRectangle(0, 0, w, h, (Color){ 4, 5, 8, 215 });
    bool interactive = mode == MODE_PAUSE;
    Rectangle r = map_area(w, h);
    View v = map_view(w, h, r, interactive);
    BeginScissorMode((int)r.x, (int)r.y, (int)r.width, (int)r.height);
    map_rect(&v, r);
    route_draw(&v, 0, S);
    for (int i = 0; i < nshops; i++) {
        Vector2 p = to_screen(&v, shops[i].door);
        bool cool = game_s - shops[i].robbed_at < 300;
        blip(p, cool ? MK_STORE_CLOSED : MK_STORE, map_icon_radius(MAX_MARKERS + 2 + i, S, interactive), S);
    }
    PickView pk[96];
    int np = pickups_view(pk, 96);
    for (int i = 0; i < np; i++) {
        Vector2 p = to_screen(&v, pk[i].pos);
        if (pk[i].type == PK_CASH) continue;
        if (pk[i].type == PK_HEALTH) cross(p, 4 * S, 2 * S, INK);
        else if (pk[i].type == PK_ARMOR) cross(p, 4 * S, 2 * S, STEEL);
        else diamond(p, 3.6f * S, alpha(INK, 0.85f));
    }
    Vector3 places[2] = { police_pos, hospital_pos };
    for (int i = 0; i < 2; i++) {
        Vector2 p = to_screen(&v, places[i]);
        blip(p, MK_POLICE + i, map_icon_radius(MAX_MARKERS + i, S, interactive), S);
        text(i == 0 ? "Police" : "Hospital", p.x, p.y + 14 * S, 12 * S, INK, 1);
    }
    for (int i = 0; i < MAX_MARKERS; i++) {
        int kind = marks[i].kind - 1;
        if (kind >= 0 && kind != MK_STASH)
            blip(to_screen(&v, marks[i].p), kind, map_icon_radius(i, S, interactive), S);
    }
    CopView cv[40];
    int nc = cops_view(cv, 40);
    for (int i = 0; i < nc; i++) DrawCircleV(to_screen(&v, cv[i].pos), 4 * S, i % 2 ? COPBLUE : DANGER);
    if (heat_search > 0) {
        Vector2 sc = to_screen(&v, last_seen);
        DrawRing(sc, (30 + heat_search * 2.5f) * v.s - 1, (30 + heat_search * 2.5f) * v.s + 1, 0, 360, 48, alpha(ACCENT, 0.8f));
    }
    Vector3 pp = pl->car >= 0 && cars[pl->car].used ? cars[pl->car].pos : pl->pos;
    float yaw = pl->car >= 0 && cars[pl->car].used ? atan2f(car_fwd(&cars[pl->car]).x, car_fwd(&cars[pl->car]).z) : pl->yaw;
    Vector2 c = to_screen(&v, pp);
    // the map has +x to the left, so a heading of yaw points at screen angle -yaw from up
    Vector3 hd = { sinf(yaw), 0, cosf(yaw) };
    Vector2 tip = Vector2Add(c, Vector2Scale(Vector2Subtract(to_screen(&v, Vector3Add(pp, hd)), c), 1));
    Vector2 dir = Vector2Normalize(Vector2Subtract(tip, c)), nrm = { -dir.y, dir.x };
    Vector2 a = Vector2Add(c, Vector2Scale(dir, 11 * S));
    Vector2 b = Vector2Add(Vector2Subtract(c, Vector2Scale(dir, 7 * S)), Vector2Scale(nrm, 7 * S));
    Vector2 d = Vector2Subtract(Vector2Subtract(c, Vector2Scale(dir, 7 * S)), Vector2Scale(nrm, 7 * S));
    DrawTriangle(a, d, b, INK);
    DrawTriangleLines(a, d, b, (Color){ 0, 0, 0, 220 });
    EndScissorMode();
    DrawRectangleLinesEx(r, 2 * S, alpha(INK, 0.5f));
    text("MAP", r.x, r.y - 30 * S, 20 * S, INK, 0);
    static const char *const labels[] = {
        "Mission", "Destination", "Pawn Kings", "Respray", "Export", "Stash", "Garage", "Police", "Hospital", "Shop"
    };
    const char *label = district(pp);
    if (interactive && map_hover >= 0) {
        if (map_hover < MAX_MARKERS && marks[map_hover].kind) label = labels[marks[map_hover].kind - 1];
        else if (map_hover >= MAX_MARKERS) label = labels[MK_POLICE + (int)fminf(map_hover - MAX_MARKERS, 2)];
    }
    text(label, r.x + r.width, r.y - 28 * S, 17 * S, DIM, 2);
    if (interactive) text("Wheel zoom / Drag map / Double-click waypoint / Right click clear / Esc back",
                          w * .5f, r.y + r.height + 12*S, fminf(13*S, w/480.0f), DIM, 1);
}

static void player_tags(int w, int h, float s)
{
    if (!multi_playing) return;
    Vector3 forward = Vector3Subtract(cam.target, cam.position);
    for (int i = 0; i < NET_PLAYERS; i++) {
        Vector3 pos; float yaw, phase; int anim; bool driving;
        if (!multi_pose(i, &pos, &yaw, &anim, &phase, &driving)) continue;
        Vector3 d = Vector3Subtract(pos, cam.position);
        float distance = Vector3Length(d);
        if (distance > 42 || Vector3DotProduct(d, forward) <= 0) continue;
        pos.y += driving ? 1.65f : 2.05f;
        Hit hit;
        if (world_ray(cam.position, Vector3Normalize(Vector3Subtract(pos, cam.position)), distance - .45f, &hit)) continue;
        Vector2 p = GetWorldToScreenEx(pos, cam, w, h);
        if (p.x < 24*s || p.y < 16*s || p.x > w - 24*s || p.y > h - 12*s) continue;
        float tag_width = (strlen(multi_profile_at(i)->name) * 8 + 12) * s;
        DrawRectangle((int)(p.x - tag_width/2), (int)(p.y - 4*s), (int)tag_width, (int)(20*s), (Color){12,17,26,235});
        text(multi_profile_at(i)->name, p.x, p.y, 11*s, ACCENT, 1);
    }
}

void hud_draw(int w, int h)
{
    float S = Clamp(fminf(h / 1080.0f, w / 1250.0f), 0.40f, 1.45f);
    mode_t = mode_since;
    rlDisableBackfaceCulling();
    rlDisableDepthTest();
    BeginBlendMode(BLEND_ALPHA);

    if (mode == MODE_PAUSE || mode == MODE_TITLE) {
        if (mode == MODE_PAUSE && menu_page == MENU_MAP) full_map(w, h, S);
        else menu_screen(w, h);
    } else {
        if (hud_visible) {
            radar(w, h, S);
            status(w, h, S);
            messages(w, h, S);
            beacons(w, h, S);
            objective_line(w, h, S);
            shop_panel(w, h, S);
            district_banner(w, h, S);
            crosshair(w, h, S);
            speedo(w, h, S);
            player_tags(w, h, S);
            if (ng_reconnecting()) text("Reconnecting", w * .5f, 22*S, 16*S, ACCENT, 1);
            if (big_until > game_s) {
                float age = game_s - big_born, a = Clamp(fminf(age / 0.2f, (big_until - game_s) / 0.5f), 0, 1);
                text(big_t, w / 2.0f, h * 0.3f, 72 * S, alpha(INK, a), 1);
            }
        }
        if (map_held && mode == MODE_PLAY) full_map(w, h, S);
        else garage_panel(w, h, S);
        if (mode == MODE_DEAD || mode == MODE_BUSTED) end_card(w, h, S);
    }
    if (show_fps) {
        static double since;
        static unsigned frames;
        static char label[20];
        double now = GetTime();
        frames++;
        if (now - since >= 0.5) {
            if (since) snprintf(label, sizeof label, "%d FPS", (int)(frames / (now - since) + .5));
            since = now;
            frames = 0;
        }
        text(label, 16*S, 12*S, 13*S, INK, 0);
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
}
