/* h2_nav_mp.inc (in h2_nav_grid.inc, every pad): multiplayer, on foot: the floor scan and the way of walking on it (2026-12-30).
 *
 * Measured with four bots of the game itself running from place to place on the 12 maps of the disc: one second in six they pushed
 * against something and got nowhere, and on Lockout one run in twelve ended in the pit. Why:
 *  - the farthest point ahead was taken for walkable from the floor point next to the bot, not from where it stood: into every corner;
 *  - a kerb of 0.2 counted as floor to walk over: a player has to jump it;
 *  - a player jumps 1.08 high, not 0.62: half of the ledges were a way down but never up;
 *  - off a ledge at a run it flies up to 2 units on: past the walkway below;
 *  - standing players, vehicles and guns were scanned as walls.
 *
 * What a player's body does (measured, 30 ticks a second): 0.35 wide, 0.725 tall; walks 2.25 a second, there after a third of a
 * second; in the air it changes its speed by only 1.05 a second each second. A jump starts at 3.08 up, gravity is 4.17. */
#define MP_R 0.18f              /* half its width */
#define MP_V 2.25f
#define MP_G 4.17f
#define MP_V0 3.08f
#define MP_AIR 1.0f
#define MP_KERB 0.13f           /* a higher edge than this it does not walk over */
#define MP_HOP 0.96f            /* the highest it jumps on to */
#define MP_FALL 6.0f            /* no harm up to here */
#define MP_SOLID 0x00809C0Du    /* what stops a player and stays where it is: the level, scenery, machines, crates; not players, vehicles, guns */
#define NG_SLOW 0x20            /* with t, multiplayer: down or up there slowly, or it flies past the floor it is to land on */
#define NG_THIN 0x40            /* with t, multiplayer: over the corner of a hole or a narrow gap: straight along that line only */
#define NG_LEAP 7               /* a jump over a gap or on to something farther away: in the list below */
typedef struct { int from, to, next; uint8_t t, bad, xp, pit; float d, v; V3 at; } NgLeap;     /* a leap: d from the first point to where the floor
                                                     * ends, v how fast to be there (0: over a rail, from standing before it); a teleporter or a lift: at, where it takes one */
#define NG_LEAPS 6000
#if BOT_PAD == 0
NgLeap *g_h2_ngl; int *g_h2_ngl_at, g_h2_ngl_n;      /* by floor point: the first in the list, -1 none */
uint8_t *g_h2_ng_rim;                                /* by floor point and direction: open, and nothing to land on */
static uint8_t *g_h2_ng_open;                        /* the same, or down behind a rail: a jump may go there */
uint8_t *g_h2_ng_edge;                               /* how far from a wall or an edge, in points, 0..6; 0x80: the edge of a pit */
int *g_h2_ng_part, g_h2_ng_main = -1;                /* which points can be walked to from which: the same number, both ways */
uint8_t *g_h2_ng_xp;                                 /* 8 for each point: how badly each step from it went so far, in quarter units of way */
struct NgGone { int i; DWORD t; } g_h2_ng_gone[512]; int g_h2_ng_gone_n;      /* floor that is not there any more: broken glass */
#else
extern NgLeap *g_h2_ngl; extern int *g_h2_ngl_at, g_h2_ngl_n;
extern uint8_t *g_h2_ng_rim, *g_h2_ng_edge;
extern int *g_h2_ng_part, g_h2_ng_main;
extern uint8_t *g_h2_ng_xp;
extern struct NgGone { int i; DWORD t; } g_h2_ng_gone[512]; extern int g_h2_ng_gone_n;
#endif
static int mp_kind(int a, int b, NgLeap **lp);
static int mp_at(int ix, int iy, float z, float dz);
/* what the bots learned about single steps, jumps and drops of a map: a step that failed (fell, stuck, did not get up) counts as
 * longer from then on, one that worked as less of that again. In <map>_links.txt, a line each time; a starter comes with the game */
static uint8_t *mp_xp(int a, int b)
{
    NgLeap *l; int k;
    if (!g_h2_ng_xp || a < 0 || b < 0) return NULL;
    if ((k = ng_dir(a, b)) >= 0) return g_h2_ng_xp + a * 8 + k;
    return mp_kind(a, b, &l) >= 0 && l ? &l->xp : NULL;
}
static void mp_learn_file(char *out, size_t n) { char nm[96]; snprintf(nm, sizeof nm, "%s_links", g_h2_ng_map); mem_file(out, n, nm); }
static void mp_learn(int a, int b, int bad)      /* bad: units of way it is to count for more; 0: it worked */
{
    uint8_t *x = mp_xp(a, b); int v; V3 p, q; char path[MAX_PATH]; FILE *f;
    if (!x || (!bad && !*x)) return;
    v = bad ? *x + bad * 4 : *x * 7 / 10; if (v > 255) v = 255;
    if (v == *x) return;
    *x = (uint8_t)v;
    if (!LEARN_ON) return;
    p = ng_v(a); q = ng_v(b);
    mp_learn_file(path, sizeof path);
    if ((f = fopen(path, "a")) != NULL) { fprintf(f, "%s %.1f %.1f %.2f %.1f %.1f %.2f %d\n", bad ? "bad" : "ok", p.x, p.y, p.z, q.x, q.y, q.z, bad); fclose(f); }
}

static float mp_rise_time(float r)       /* how long a jump takes to get r up */
{
    float q = MP_V0 * MP_V0 - 2.0f * MP_G * r;
    return q <= 0 ? MP_V0 / MP_G : (MP_V0 - sqrtf(q)) / MP_G;
}
static float mp_fall_time(float vz, float h)       /* until it is h lower (h < 0: higher), going up at vz now */
{
    float q = vz * vz + 2.0f * MP_G * h;
    return q <= 0 ? vz / MP_G : (vz + sqrtf(q)) / MP_G;
}
#if BOT_PAD == 0
/* ---- the scan ---- */
static int s_mp_leap_i, s_mp_drop_i;
static int mp_clear(float x0, float y0, float z0, float x1, float y1, float z1)
{
    s_ng_rays++;
    return ray_test(NONE_IDX, NONE_IDX, v3(x0, y0, z0), v3(x1, y1, z1), MP_SOLID);
}
/* floor under (x, y, top), at most `down` below: 1 to stand on, 0 nothing there, -1 a wall or a steep slope */
static int mp_floor(float x, float y, float top, float down, float *z)
{
    if (mp_clear(x, y, top, x, y, top - down)) return 0;
    *z = top - down * s_ray_t;
    return s_ray_t <= 0.0005f || s_ray_nz < 0.643f ? -1 : 1;
}
/* a rail, a bar or a low wall between a and (x, y): how high its top is above a (0: none), and how far from a it stands. At every
 * height a body has: Foundation's are pipes 0.05 thick, and three rays went by over and under them. Looked for from a little
 * behind a: it may stand right on it */
static float mp_rail(V3 a, float x, float y, float *at)
{
    float h, top = 0, l = dist2d(a, v3(x, y, 0)), ux = (x - a.x) / l, uy = (y - a.y) / l, back = 0.2f, d, z; *at = l;
    if (mp_floor(a.x - ux * back, a.y - uy * back, a.z + 0.3f, 0.5f, &z) != 1 || fabsf(z - a.z) > 0.06f || !mp_clear(a.x, a.y, a.z + 0.3f, a.x - ux * back, a.y - uy * back, a.z + 0.3f) || !mp_clear(a.x, a.y, a.z + 0.6f, a.x - ux * back, a.y - uy * back, a.z + 0.6f)) back = 0;
    for (h = 0.1f; h < 0.92f; h += 0.045f)
        if (!mp_clear(a.x - ux * back, a.y - uy * back, a.z + h, x, y, a.z + h) && fabsf(s_ray_nz) < 0.75f && (d = s_ray_t * (l + back) - back) > -0.15f) { if (h > 0.71f && top < h - 0.1f) break; top = h + 0.04f; if (d < *at) *at = d; }
        else if (h > 0.71f) break;
    return top;
}
/* off the edge between a and b: is it as wide there as a body before the next wall? (a slit in front of a window) */
static int mp_gap(V3 a, V3 b)
{
    static const float hs[5] = { 0.1f, 0.35f, 0.6f, -0.25f, -0.6f };
    float l = dist2d(a, b), ux = (b.x - a.x) / l, uy = (b.y - a.y) / l, lo = 0, hi = l, m, z; int i;
    for (i = 0; i < 4; i++) { m = (lo + hi) * 0.5f; if (mp_floor(a.x + ux * m, a.y + uy * m, a.z + 0.3f, 0.5f, &z)) lo = m; else hi = m; }
    for (i = 0; i < 5; i++) if (a.z + hs[i] > b.z + 0.1f && !mp_clear(a.x + ux * hi, a.y + uy * hi, a.z + hs[i], a.x + ux * (hi + 0.35f), a.y + uy * (hi + 0.35f), a.z + hs[i])) return 0;
    return 1;
}
/* the shape of the floor between two points: the highest step up and down on the way (as much as is upright: a ramp is none),
 * and the highest place */
static int mp_steps(V3 a, V3 b, float *up, float *down, float *peak, int *gap)
{
    int i, n = 8, r, k;
    float z = a.z, q, len = dist2d(a, b), dx = (b.x - a.x) / len, dy = (b.y - a.y) / len, u0 = 0;
    *up = *down = 0; *peak = a.z > b.z ? a.z : b.z;
    for (i = 1; i <= n; i++) {
        float u = len * i / n, d;
        if (i == n) q = b.z;
        else {
            float top = (z > b.z ? z : b.z) + 0.5f;
            r = mp_floor(a.x + dx * u, a.y + dy * u, top, top - (a.z < b.z ? a.z : b.z) + 1.2f, &q);
            if (r == 0) { *gap = 1; continue; }
            if (r < 0) return 0;
        }
        d = fabsf(q - z);
        if (d > MP_KERB) {      /* a step in here, or only a slope? the steepest eighth of it */
            float lo = u0, hi = u, zl = z, zh = q, m, zm;
            for (k = 0; k < 3 && hi - lo > 0.005f; k++) {
                m = (lo + hi) * 0.5f;
                if (mp_floor(a.x + dx * m, a.y + dy * m, (zl > zh ? zl : zh) + 0.3f, 2.2f, &zm) != 1) break;
                if (fabsf(zm - zl) > fabsf(zh - zm)) { hi = m; zh = zm; } else { lo = m; zl = zm; }
            }
            d = fabsf(zh - zl) - (hi - lo) * 1.2f;
        }
        if (q > z && d > *up) *up = d;
        if (q < z && d > *down) *down = d;
        if (q > *peak) *peak = q;
        z = q; u0 = u;
    }
    return 1;
}
/* can it get from a to b, half a step on? the kind of step (0 walk, 1 drop, 2 hop), or -1 */
static int mp_step(V3 a, V3 b)
{
    float dz = b.z - a.z, dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy), ox = -dy / l * MP_R, oy = dx / l * MP_R;
    float up = 0, down = 0, peak = a.z > b.z ? a.z : b.z, lo, hi, mz, mx = (a.x + b.x) * 0.5f, my = (a.y + b.y) * 0.5f, wl = 0.4f, wr = 0.4f;
    int ty = 0, w, h, gap = 0;
    if (dz > MP_HOP || dz < -MP_FALL) return -1;
    if (dz < -0.95f) {
        ty = 1;
        for (w = -1; w <= 1; w++) if (!mp_clear(a.x + ox * w, a.y + oy * w, a.z + 0.12f, b.x + ox * w, b.y + oy * w, a.z + 0.12f)) return -1;      /* a lip or a low rail before it: only with a jump (mp_leaps) */
    } else {
        int r = mp_floor(mx, my, peak + 0.4f, 1.8f, &mz);
        if (r != 1 || fabsf(mz - (a.z + b.z) * 0.5f) > 0.04f || !mp_clear(a.x, a.y, a.z + 0.06f, b.x, b.y, b.z + 0.06f)) {
            if (!mp_steps(a, b, &up, &down, &peak, &gap)) return -1;
            ty = up > MP_KERB ? 2 : down > MP_KERB || gap ? 1 : 0;
        }
    }
    if (ty != 2) {      /* a thin rail, between two of the places the floor was looked at? */
        for (w = -1; w <= 1; w++) if (!mp_clear(a.x + ox * w, a.y + oy * w, a.z + 0.16f, b.x + ox * w, b.y + oy * w, (ty ? a.z : b.z) + 0.16f) && fabsf(s_ray_nz) < 0.5f) break;
        if (w <= 1) {
            float top = a.z > b.z ? a.z : b.z, r;
            for (r = 0.3f; r < 0.95f; r += 0.15f) { for (w = -1; w <= 1 && mp_clear(a.x + ox * w, a.y + oy * w, top + r, b.x + ox * w, b.y + oy * w, top + r); w++) ; if (w > 1) break; }
            if (r >= 0.95f || dz < -0.95f) return -1;
            ty = 2; gap = 0; if (peak < top + r) peak = top + r;
        }
    }
    if (ty == 1 && dz < -0.2f) {        /* and a bar at any other height before an edge */
        float t, top = mp_rail(a, b.x, b.y, &t);
        if (top > 0) { if (dz < -0.95f) return -1; ty = 2; gap = 0; if (peak < a.z + top) peak = a.z + top; }
    }
    if (ty == 2) {      /* the same over a hop: up to where it is free for a whole body */
        int n; float h, top;
        for (n = 0; n < 3; n++) {
            for (top = 0, h = 0.07f; h < 0.71f; h += 0.045f) if (!mp_clear(a.x, a.y, peak + h, b.x, b.y, peak + h)) top = h + 0.03f;
            if (top <= 0) break;
            if ((peak += top) - a.z > MP_HOP) return -1;
        }
    }
    if (ty == 2 && (peak - a.z > MP_HOP || !mp_clear(a.x, a.y, a.z + 0.1f, a.x, a.y, peak + 0.78f))) return -1;
    lo = ty == 2 ? peak : a.z; hi = ty == 2 ? peak : ty == 1 ? a.z : b.z;
    for (h = 0; h < 2; h++)
        for (w = -1; w <= 1; w++)
            if (!mp_clear(a.x + ox * w, a.y + oy * w, lo + (h ? 0.64f : 0.3f), b.x + ox * w, b.y + oy * w, hi + (h ? 0.64f : 0.3f))) return -1;
    if (!mp_clear(b.x, b.y, b.z + 0.1f, b.x, b.y, b.z + 0.72f)) return -1;
    if (ty == 1 && dz < -0.6f) {        /* a hole wide enough to fall through (Foundation's floor has slits), and nothing below its edge that catches it */
        static const float c[5][2] = { { 1, 0 }, { 0.7f, 0.7f }, { 0.7f, -0.7f }, { 0, 1 }, { 0, -1 } }; int m, caught = 0;
        for (m = 0; m < 5; m++) {
            float x = b.x + (dx / l * c[m][0] - dy / l * c[m][1]) * 0.19f, y = b.y + (dy / l * c[m][0] + dx / l * c[m][1]) * 0.19f;
            if (!mp_clear(x, y, a.z + 0.3f, x, y, b.z + 0.5f)) { if (a.z + 0.3f - (a.z - b.z - 0.2f) * s_ray_t > a.z - 0.3f) return -1; caught++; }
        }
        if (caught > 1 || !mp_gap(a, b)) return -1;
    }
    /* between two walls closer than it is wide? (the two outer lines run inside them then) */
    if (!mp_clear(mx, my, (lo + hi) * 0.5f + 0.4f, mx + ox / MP_R * 0.4f, my + oy / MP_R * 0.4f, (lo + hi) * 0.5f + 0.4f)) wl = 0.4f * s_ray_t;
    if (!mp_clear(mx, my, (lo + hi) * 0.5f + 0.4f, mx - ox / MP_R * 0.4f, my - oy / MP_R * 0.4f, (lo + hi) * 0.5f + 0.4f)) wr = 0.4f * s_ray_t;
    return wl + wr < 0.36f ? -1 : gap && ty == 1 && dz > -0.45f ? 1 | NG_THIN : ty;
}
static void mp_spread(int a)
{
    V3 p = ng_v(a);
    int k;
    for (k = 0; k < 8; k++) {
        int qx = g_h2_ng[a].x + s_ng_dx[k], qy = g_h2_ng[a].y + s_ng_dy[k], f, b, ty = -1, open;
        V3 q = v3(qx * NG_G, qy * NG_G, 0);
        if (g_h2_ng[a].e[k] >= 0) continue;         /* found from the other side */
        open = mp_clear(p.x, p.y, p.z + 0.5f, q.x, q.y, p.z + 0.5f);
        f = mp_floor(q.x, q.y, p.z + 0.68f, MP_FALL + 0.7f, &q.z);
        if (f == 1) ty = mp_step(p, q);
        if (ty < 0 && open && (f == 0 || (f == 1 && q.z < p.z - 1.0f))) { if (f == 0) g_h2_ng_rim[a] |= (uint8_t)(1u << k); g_h2_ng_open[a] |= (uint8_t)(1u << k); }
        if (ty < 0) {                               /* up on to something? */
            if (mp_floor(q.x, q.y, p.z + MP_HOP + 0.05f, MP_HOP - 0.55f, &q.z) != 1) continue;
            ty = mp_step(p, q);
        }
        if (ty == 2 && q.z - p.z > 0.8f) {          /* up this high it needs a run at it: room behind it? */
            int back;
            float bz, r = 0.8f, l = s_ng_dx[k] && s_ng_dy[k] ? 0.7071f : 1.0f, rx = p.x - s_ng_dx[k] * l * r, ry = p.y - s_ng_dy[k] * l * r;
            back = mp_floor(rx, ry, p.z + 0.5f, 1.0f, &bz) == 1 && mp_clear(rx, ry, bz + 0.35f, p.x, p.y, p.z + 0.35f);
            if (!back) { if (q.z - p.z > 0.92f) continue; ty = 2 | NG_SLOW; }       /* from standing, pressed against it: just */
        }
        if (ty < 0 || (b = ng_node(qx, qy, q.z)) < 0) continue;
        g_h2_ng[a].e[k] = b; g_h2_ng[a].t[k] = (uint8_t)ty;
        if (!ty && g_h2_ng[b].e[(k + 4) & 7] < 0) { g_h2_ng[b].e[(k + 4) & 7] = a; g_h2_ng[b].t[(k + 4) & 7] = 0; }
    }
}
static int g_h2_ng_xp_n;      /* points the last map had */
static int mp_begin(void)
{
    if (!g_h2_ng_rim) g_h2_ng_rim = (uint8_t *)malloc(NG_MAX);
    if (!g_h2_ng_open) g_h2_ng_open = (uint8_t *)malloc(NG_MAX);
    if (!g_h2_ng_edge) g_h2_ng_edge = (uint8_t *)malloc(NG_MAX);
    if (!g_h2_ngl) g_h2_ngl = (NgLeap *)malloc(NG_LEAPS * sizeof *g_h2_ngl);
    if (!g_h2_ngl_at) g_h2_ngl_at = (int *)malloc(NG_MAX * sizeof(int));
    if (!g_h2_ng_part) g_h2_ng_part = (int *)malloc(NG_MAX * sizeof(int));
    if (!g_h2_ng_xp) g_h2_ng_xp = (uint8_t *)calloc(NG_MAX, 8); else memset(g_h2_ng_xp, 0, (size_t)g_h2_ng_xp_n * 8);
    g_h2_ng_xp_n = 0; g_h2_ng_gone_n = 0;
    if (!g_h2_ng_rim || !g_h2_ng_open || !g_h2_ng_edge || !g_h2_ngl || !g_h2_ngl_at || !g_h2_ng_part || !g_h2_ng_xp) return 0;
    memset(g_h2_ng_rim, 0, NG_MAX); memset(g_h2_ng_open, 0, NG_MAX); memset(g_h2_ngl_at, 0xFF, NG_MAX * sizeof(int));
    g_h2_ngl_n = 0; g_h2_ng_main = -1; s_mp_leap_i = s_mp_drop_i = 0;
    return 1;
}
/* how far each point is from the nearest wall or edge */
static void mp_edges(void)
{
    int i, k, h = 0, n = 0, *q = (int *)malloc(NG_MAX * sizeof(int));
    if (!q) { memset(g_h2_ng_edge, 6, NG_MAX); return; }
    for (i = 0; i < g_h2_ng_n; i++) {
        int open = 0;
        for (k = 0; k < 8; k++) open += g_h2_ng[i].e[k] >= 0 && !g_h2_ng[i].t[k];
        g_h2_ng_edge[i] = open < 8 ? 0 : 6;
        if (open < 8) q[n++] = i;
    }
    while (h < n) {
        int a = q[h++];
        if (g_h2_ng_edge[a] >= 5) continue;
        for (k = 0; k < 8; k++) {
            int b = g_h2_ng[a].e[k];
            if (b >= 0 && !g_h2_ng[a].t[k] && g_h2_ng_edge[b] > g_h2_ng_edge[a] + 1 && n < NG_MAX) { g_h2_ng_edge[b] = g_h2_ng_edge[a] + 1; q[n++] = b; }
        }
    }
    for (i = 0; i < g_h2_ng_n; i++) if (g_h2_ng_rim[i]) g_h2_ng_edge[i] |= 0x80;
    free(q);
}
/* a drop: at a run it flies on for as long as it falls; a jump up on to something the same. Floor there, or a wall that stops it?
 * Else slowly */
/* off the ledge from a that way at a run: nothing in its way through the air, and down on floor with more of it ahead? */
static int mp_flight(int a, int k)
{
    V3 p = ng_v(a), was, q; float dl = s_ng_dx[k] && s_ng_dy[k] ? NG_G * 1.4142f : NG_G, ux = s_ng_dx[k] * NG_G / dl, uy = s_ng_dy[k] * NG_G / dl, t; int i, n;
    was = v3(p.x + ux * dl * 0.5f, p.y + uy * dl * 0.5f, p.z);
    for (t = 0.12f; t < 1.75f; t += 0.12f) {
        int cx, cy;
        q = v3(p.x + ux * (dl * 0.5f + MP_V * t), p.y + uy * (dl * 0.5f + MP_V * t), p.z - 0.5f * MP_G * t * t);
        cx = (int)floorf(q.x / NG_G + 0.5f); cy = (int)floorf(q.y / NG_G + 0.5f);
        for (n = -1, i = g_h2_ng_h[ng_key(cx, cy)]; i >= 0; i = g_h2_ng[i].next)
            if (g_h2_ng[i].x == cx && g_h2_ng[i].y == cy && g_h2_ng[i].z > q.z - 0.02f && g_h2_ng[i].z < was.z + 0.25f && (n < 0 || g_h2_ng[i].z > g_h2_ng[n].z)) n = i;
        if (n >= 0) {
            if (g_h2_ng_rim[n] & ((1u << k) | (1u << ((k + 1) & 7)) | (1u << ((k + 7) & 7)))) return 0;
            i = g_h2_ng[n].e[k];
            return i < 0 || !(g_h2_ng_rim[i] >> k & 1);
        }
        i = !mp_clear(was.x, was.y, was.z + 0.2f, q.x, q.y, q.z + 0.2f) ? fabsf(s_ray_nz) < 0.2f ? 1 : 9 : 0;
        if (!mp_clear(was.x, was.y, was.z + 0.6f, q.x, q.y, q.z + 0.6f)) i += fabsf(s_ray_nz) < 0.2f ? 1 : 9;
        if (i == 2) {       /* a wall: down along it. On floor? */
            cx = (int)floorf(was.x / NG_G + 0.5f); cy = (int)floorf(was.y / NG_G + 0.5f);
            for (n = -1, i = g_h2_ng_h[ng_key(cx, cy)]; i >= 0; i = g_h2_ng[i].next)
                if (g_h2_ng[i].x == cx && g_h2_ng[i].y == cy && g_h2_ng[i].z > p.z - MP_FALL && g_h2_ng[i].z < was.z + 0.25f && (n < 0 || g_h2_ng[i].z > g_h2_ng[n].z)) n = i;
            return n >= 0 && !g_h2_ng_rim[n];
        }
        if (i) return 0;
        was = q;
    }
    return 0;
}
static int mp_drops(unsigned rays)       /* some more of them; 1: all done */
{
    int k; unsigned stop = s_ng_rays + rays;
    for (; s_mp_drop_i < g_h2_ng_n && s_ng_rays < stop; s_mp_drop_i++)
        for (k = 0; k < 8; k++) {
            const int i = s_mp_drop_i;
            int b = g_h2_ng[i].e[k], c, slow = 0, ty = NG_T(g_h2_ng[i].t[k]);
            float h, far_, dl = s_ng_dx[k] && s_ng_dy[k] ? NG_G * 1.4142f : NG_G;
            if (b < 0 || (ty != 1 && ty != 2)) continue;
            h = g_h2_ng[i].z - g_h2_ng[b].z;
            if (ty == 1) {
                if (h < 0.3f) continue;
                far_ = MP_V * sqrtf(2.0f * h / MP_G) + 0.35f - dl;      /* past b */
            } else {
                h = h < 0 ? -h : 0;
                far_ = MP_V * (mp_fall_time(MP_V0, -h) - mp_rise_time(h)) - 0.5f * dl - 0.5f;
            }
            if (g_h2_ng_rim[b] & ((1u << k) | (1u << ((k + 1) & 7)) | (1u << ((k + 7) & 7)))) { g_h2_ng[i].t[k] |= NG_SLOW; continue; }
            if (ty == 1 && h > 1.2f) {      /* in the air for longer: a little to the side counts too */
                int m, n1, n2;
                for (m = -2; m <= 2 && !slow; m++) {
                    n1 = g_h2_ng[b].e[(k + m + 8) & 7]; if (n1 < 0) continue;
                    if (g_h2_ng_rim[n1]) slow = 1;
                    else if ((n2 = g_h2_ng[n1].e[(k + m + 8) & 7]) >= 0 && g_h2_ng_rim[n2]) slow = 1;
                }
                if (slow || g_h2_ng_rim[b]) { g_h2_ng[i].t[k] |= NG_SLOW; continue; }
            }
            if (ty == 1 && h > 0.8f && !mp_flight(i, k)) { g_h2_ng[i].t[k] |= NG_SLOW; continue; }
            for (c = b; far_ > 0; far_ -= dl) {
                int nx = g_h2_ng[c].e[k];
                if (g_h2_ng_rim[c] >> k & 1) { slow = 1; break; }
                if (nx < 0) break;                                      /* a wall */
                if (NG_T(g_h2_ng[c].t[k]) == 1 && g_h2_ng[c].z - g_h2_ng[nx].z > 0.8f) { slow = 1; break; }      /* the next ledge down */
                c = nx;
            }
            if (slow) g_h2_ng[i].t[k] |= NG_SLOW;
        }
    return s_mp_drop_i >= g_h2_ng_n;
}
static NgLeap *mp_link_add(int a, int b, int t)
{
    NgLeap *l; int i;
    if (a < 0 || b < 0 || a == b || g_h2_ngl_n >= NG_LEAPS) return NULL;
    for (i = g_h2_ngl_at[a]; i >= 0; i = g_h2_ngl[i].next) if (g_h2_ngl[i].to == b) return NULL;
    l = &g_h2_ngl[g_h2_ngl_n];
    memset(l, 0, sizeof *l); l->from = a; l->to = b; l->t = (uint8_t)t; l->next = g_h2_ngl_at[a]; g_h2_ngl_at[a] = g_h2_ngl_n++;
    return l;
}
/* a teleporter or a lift: from the floor point with a clear way to it (Beaver Creek's stand behind a wall that is nearer to the
 * point on its other side) */
static int mp_beside(V3 p)
{
    int cx = (int)floorf(p.x / NG_G + 0.5f), cy = (int)floorf(p.y / NG_G + 0.5f), x, y, i, best = -1;
    float bd = 1.7f;
    for (x = -3; x <= 3; x++) for (y = -3; y <= 3; y++)
        for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next) {
            V3 q; float d;
            if (g_h2_ng[i].x != cx + x || g_h2_ng[i].y != cy + y) continue;
            q = ng_v(i); d = dist2d(q, p) + 0.6f * fabsf(q.z - p.z);
            if (d >= bd || fabsf(q.z - p.z) > 1.1f || (dist2d(q, p) > 0.05f && !mp_clear(q.x, q.y, q.z + 0.5f, p.x, p.y, (p.z > q.z ? p.z : q.z) + 0.5f))) continue;
            bd = d; best = i;
        }
    return best;
}
/* what pushes players up: crates, scenery and machines whose physics model has a phantom that speeds up what is in it along its axis
 * (every lift of the disc's maps is one: Lockout's tube, Midship's, Foundation's fans, Coagulation's bases) */
static struct { V3 at; float v, top; int known; } s_mp_lift[48];
static int s_mp_lift_n;
static struct { V3 at; } s_mp_mach[32];          /* machines that move: an elevator */
static int s_mp_mach_n;
static uint32_t mp_tag(uint32_t datum)
{
    uint32_t t = MEM32(0x4F0414);
    return !t || datum == NONE_IDX ? 0 : MEM32(t + (datum & 0xFFFF) * 16 + 8);
}
static void mp_lifts_look(void)
{
    uint32_t size, hw, data, i, k;
    s_mp_lift_n = s_mp_mach_n = 0;
    if (!pool(0x4ECBD0, &size, &hw, &data)) return;
    for (i = 0; i < hw; i++) {
        uint32_t e = data + i * size, o, t, h, p, n, q; int ty; float v = 0, r;
        if (!MEM16(e) || ((ty = MEM8(e + 3)) != 6 && ty != 7 && ty != 11) || !(o = MEM32(e + 8)) || !(t = mp_tag(MEM32(o)))) continue;
        if (MEM32(t + 0x34) != 0x686C6D74u || !(h = mp_tag(MEM32(t + 0x38))) || MEM32(h + 0x20) != 0x70686D6Fu) continue;      /* its model, and that one's physics */
        if ((p = mp_tag(MEM32(h + 0x24))) != 0 && (n = MEM32(p + 0x28)) > 0 && n < 17 && (q = MEM32(p + 0x2C)) != 0)
            for (k = 0; k < n; k++) { float a = MEMF(q + k * 0x68 + 0x30), s = MEMF(q + k * 0x68 + 0x34); if (a > 1.5f && s > v && s < 60.0f) v = s; }
        if (v < 1.0f) { if (ty == 7 && s_mp_mach_n < 32) s_mp_mach[s_mp_mach_n++].at = v3_at(o + 0x64); continue; }
        if (MEMF(o + 0x7C + 8) < 0.5f || s_mp_lift_n >= 48) continue;       /* lies on its side */
        r = MEMF(t + 4);
        s_mp_lift[s_mp_lift_n].at = v3_at(o + 0x64); s_mp_lift[s_mp_lift_n].v = v; s_mp_lift[s_mp_lift_n].known = 0;
        s_mp_lift[s_mp_lift_n].top = MEMF(o + 0x64 + 8) + (r > 1.0f ? MEMF(t + 16) + r : 4.0f);
        bot_log("[BOT] floor map: a lift at %.1f %.1f %.1f (%s), %.1f a second, up to %.1f\n", MEMF(o + 0x64), MEMF(o + 0x68), MEMF(o + 0x6C), tag_name(MEM32(o)) ? tag_name(MEM32(o)) : "?", v, s_mp_lift[s_mp_lift_n].top);
        s_mp_lift_n++;
    }
}
/* no way down into a lift: it pushes up */
static void mp_shafts(void)
{
    int i, k, m, n = 0;
    for (m = 0; m < s_mp_lift_n; m++) {
        V3 at = s_mp_lift[m].at;
        for (i = 0; i < g_h2_ng_n; i++) {
            V3 p = ng_v(i);
            if (fabsf(p.x - at.x) > 3.5f || fabsf(p.y - at.y) > 3.5f || p.z < at.z || p.z > s_mp_lift[m].top + 0.5f) continue;
            for (k = 0; k < 8; k++) {
                int b = g_h2_ng[i].e[k]; V3 q;
                if (b < 0 || NG_T(g_h2_ng[i].t[k]) != 1 || p.z - (q = ng_v(b)).z < 0.6f || q.z > s_mp_lift[m].top - 0.5f) continue;
                {       /* where it goes over the edge, and how near to the lift it comes from there: at a slow step, at a run (Cyclotron: down beside the lift, into it and up again, eight times) */
                    float l = dist2d(p, q), ux = (q.x - p.x) / l, uy = (q.y - p.y) / l, ex = (p.x + q.x) * 0.5f, ey = (p.y + q.y) * 0.5f, u = (at.x - ex) * ux + (at.y - ey) * uy, s = fabsf((at.y - ey) * ux - (at.x - ex) * uy), t = sqrtf(2 * (p.z - q.z) / MP_G);
                    float slow = u < 0 ? hypotf(u, s) : u > 0.8f * t ? hypotf(u - 0.8f * t, s) : s, fast = u < 0 ? hypotf(u, s) : u > MP_V * t ? hypotf(u - MP_V * t, s) : s;
                    if (dist2d(q, at) < 0.75f || slow < 0.7f) { g_h2_ng[i].e[k] = -1; n++; }
                    else if (fast < 0.8f) g_h2_ng[i].t[k] |= NG_SLOW;
                }
            }
        }
    }
    if (n) bot_log("[BOT] floor map: %d drops into lifts left out\n", n);
}
static int mp_lift_at(V3 p)
{
    int i, b = -1; float bd = 2.6f;
    for (i = 0; i < s_mp_lift_n; i++) if (fabsf(s_mp_lift[i].at.z - p.z) < 2.0f && dist2d(s_mp_lift[i].at, p) < bd) { bd = dist2d(s_mp_lift[i].at, p); b = i; }
    return b;
}
static void mp_extra(V3 from, V3 to, int type)
{
    NgLeap *l; int k = -1;
    if (type == 4) {        /* learned: where somebody left the floor and came down higher up */
        if (to.z - from.z < 1.25f) return;      /* that high a player jumps: no lift */
        if ((k = mp_lift_at(from)) >= 0) { from = v3(s_mp_lift[k].at.x, s_mp_lift[k].at.y, from.z); s_mp_lift[k].known = 1; }
        else if (s_mp_lift_n) {                 /* this map's lifts are known, and there is none: an explosion, a vehicle */
            int m;
            for (m = 0; m < s_mp_mach_n && !(dist2d(s_mp_mach[m].at, from) < 3.0f && fabsf(s_mp_mach[m].at.z - from.z) < 4.0f); m++) ;
            if (m == s_mp_mach_n) return;
        }
    }
    l = mp_link_add(mp_beside(from), mp_beside(to), type);
    if (!l) return;
    l->at = from; g_h2_ng_x++;
}
/* lifts nobody has been up on yet: to the floors beside their top */
static void mp_lifts_guess(void)
{
    int i, k, x, y, n;
    for (i = 0; i < s_mp_lift_n; i++) {
        V3 at = s_mp_lift[i].at; float apex = s_mp_lift[i].top + s_mp_lift[i].v * s_mp_lift[i].v / (2 * MP_G), had[4];
        int cx = (int)floorf(at.x / NG_G + 0.5f), cy = (int)floorf(at.y / NG_G + 0.5f), a;
        if (s_mp_lift[i].known || s_mp_lift[i].v > 6.5f || (a = mp_beside(at)) < 0) continue;
        for (n = -1; n <= 1; n++)       /* no higher than its ceiling (Coagulation's lifts end under the roof: round and round between them for two minutes) */
            if (!mp_clear(at.x + 0.15f * n, at.y, at.z + 0.3f, at.x + 0.15f * n, at.y, apex + 0.8f) && at.z + 0.3f + (apex + 0.5f - at.z) * s_ray_t - 0.72f < apex) apex = at.z + 0.3f + (apex + 0.5f - at.z) * s_ray_t - 0.72f;
        for (n = 0; n < 4; n++) {
            int best = -1; float bd = 2.7f;
            for (x = -6; x <= 6; x++) for (y = -6; y <= 6; y++)
                for (k = g_h2_ng_h[ng_key(cx + x, cy + y)]; k >= 0; k = g_h2_ng[k].next) {
                    V3 q; float d; int m;
                    if (g_h2_ng[k].x != cx + x || g_h2_ng[k].y != cy + y) continue;
                    q = ng_v(k); d = dist2d(q, at);
                    if (q.z < at.z + 1.2f || q.z > apex - 0.2f || d >= bd) continue;
                    for (m = 0; m < n && fabsf(had[m] - q.z) > 0.8f; m++) ;
                    if (m < n || !mp_clear(at.x, at.y, q.z + 0.6f, q.x, q.y, q.z + 0.5f)) continue;
                    bd = d; best = k;
                }
            if (best < 0) break;
            had[n] = g_h2_ng[best].z;
            { NgLeap *l = mp_link_add(a, best, 4); if (l) { l->at = at; g_h2_ng_x++; } }
        }
        bot_log("[BOT] floor map: the lift at %.1f %.1f %.1f: %d floors beside its top\n", at.x, at.y, at.z, n);
    }
}
/* over a gap, or on to something a little way off: from every edge, eight ways, up to 3 units on. A jump at a run from the edge goes
 * 3.3 on the level; here only what leaves some room */
static int mp_leap_try(int a, int k)
{
    V3 p = ng_v(a); int m, made = 0;
    float dl = s_ng_dx[k] && s_ng_dy[k] ? NG_G * 1.4142f : NG_G, ux = s_ng_dx[k] * NG_G / dl, uy = s_ng_dy[k] * NG_G / dl, e, z, ez = p.z;
    int run = 0, c; float rt, rail = 0, top;
    for (c = a; run < 3; run++) { int b = g_h2_ng[c].e[(k + 4) & 7]; if (b < 0 || g_h2_ng[c].t[(k + 4) & 7]) break; c = b; }       /* room for a run at it */
    top = mp_rail(p, p.x + ux * dl, p.y + uy * dl, &rt);
    if (top > 0) {      /* a lip, a bar or a rail: off the floor before it */
        rail = rt; e = rail - 0.2f;
        if (top > 0.85f || e < -0.25f || (e < 0 && !run)) return 0;
    } else {
        for (e = 0.1f; e < dl + 0.01f; e += 0.1f) { if (mp_floor(p.x + ux * e, p.y + uy * e, ez + 0.4f, 0.75f, &z) != 1) break; ez = z; }
        e -= 0.1f;
    }
    for (m = 2; m * dl < 3.05f; m++) {
        int i, best = -1; float bz = 1e9f;
        for (i = g_h2_ng_h[ng_key(g_h2_ng[a].x + s_ng_dx[k] * m, g_h2_ng[a].y + s_ng_dy[k] * m)]; i >= 0; i = g_h2_ng[i].next) {
            float dz = g_h2_ng[i].z - p.z;
            if (g_h2_ng[i].x != g_h2_ng[a].x + s_ng_dx[k] * m || g_h2_ng[i].y != g_h2_ng[a].y + s_ng_dy[k] * m || dz > 0.85f || dz < -3.5f) continue;
            if (fabsf(dz) < fabsf(bz)) { bz = dz; best = i; }
        }
        if (best < 0) continue;
        {
            /* over a rail: whoever runs into it is stopped by it, so off the floor early enough to be above it there; or, where that
             * will do, up from standing before it and forward once it is above the rail (1 a second more each second) */
            V3 q = ng_v(best); float d = m * dl - e, t = mp_fall_time(MP_V0, p.z - q.z), tr = top > 0 ? mp_rise_time(top + 0.04f) : 0, v = d / t, from = e, u, ox = -uy * MP_R, oy = ux * MP_R;
            int s, ok = 1, w, still = top > 0 && d <= 0.42f * (t - tr) * (t - tr); V3 was;
            if (t <= 0.75f) continue;
            if (still) v = 0;
            else {
                if (top > 0) { v = (m * dl - rail + 0.19f) / (t - tr); from = rail - 0.19f - v * tr; if (from + run * dl < 0.1f) continue; }
                if (v < 0.5f || v > (run >= 2 ? 1.95f : run == 1 ? 1.5f : 0.8f)) continue;
            }
            was = v3(p.x + ux * from, p.y + uy * from, ez);
            if ((g_h2_ng_edge[best] & 0x80) && (g_h2_ng_rim[best] >> k & 1)) continue;         /* a pit right behind it */
            for (s = 1; s <= 8 && ok; s++) {
                V3 now_; float x; u = t * s / 8;
                x = !still ? from + v * u : u < tr ? e : e + d * (u - tr) * (u - tr) / ((t - tr) * (t - tr));
                now_ = v3(p.x + ux * x, p.y + uy * x, ez + MP_V0 * u - 0.5f * MP_G * u * u);
                if (s == 8) now_.z = q.z + 0.12f;
                for (w = -1; w <= 1 && ok; w++)
                    if (!mp_clear(was.x + ox * w, was.y + oy * w, was.z + 0.14f, now_.x + ox * w, now_.y + oy * w, now_.z + 0.14f) || !mp_clear(was.x + ox * w, was.y + oy * w, was.z + 0.74f, now_.x + ox * w, now_.y + oy * w, now_.z + 0.74f)) ok = 0;
                was = now_;
            }
            if (!ok) break;         /* something in the way: farther on too */
            {
                NgLeap *l = mp_link_add(a, best, NG_LEAP);
                if (l) { l->d = from; l->v = v; l->pit = g_h2_ng_rim[a] >> k & 1; made++; }
            }
            break;
        }
    }
    return made;
}
/* is there about as short a way on foot? (a leap costs a few units: worth it only for more) */
static int mp_walk_near(int a, int b, float lim)
{
    static float g[600]; static int nd[600], from_n; int h = 0, i, k;
    from_n = 0; nd[from_n] = a; g[from_n++] = 0;
    for (h = 0; h < from_n; h++) {
        for (k = 0; k < 8; k++) {
            int c = g_h2_ng[nd[h]].e[k], t = NG_T(g_h2_ng[nd[h]].t[k]); float d;
            if (c < 0 || t > 2) continue;
            d = g[h] + dist3d(ng_v(nd[h]), ng_v(c)) + (t == 2 ? 1.0f : 0.0f);
            if (d > lim) continue;
            if (c == b) return 1;
            for (i = 0; i < from_n && nd[i] != c; i++) ;
            if (i < from_n) { if (d < g[i]) g[i] = d; continue; }
            if (from_n < 600) { nd[from_n] = c; g[from_n++] = d; }
        }
    }
    return 0;
}
static int mp_leaps(unsigned rays)       /* some more of them; 1: all done */
{
    unsigned stop = s_ng_rays + rays;
    for (; s_mp_leap_i < g_h2_ng_n && s_ng_rays < stop; s_mp_leap_i++) {
        int i = s_mp_leap_i, k;
        for (k = 0; k < 8; k++) {
            int b = g_h2_ng[i].e[k];
            if (!(g_h2_ng_rim[i] >> k & 1) && !(b >= 0 ? NG_T(g_h2_ng[i].t[k]) == 1 && g_h2_ng[i].z - g_h2_ng[b].z > 0.6f : g_h2_ng_open[i] >> k & 1)) continue;
            if (mp_leap_try(i, k)) {
                NgLeap *l = &g_h2_ngl[g_h2_ngl_n - 1];
                if (mp_walk_near(i, l->to, dist3d(ng_v(i), ng_v(l->to)) + 3.5f)) { g_h2_ngl_at[i] = l->next; g_h2_ngl_n--; }
            }
        }
    }
    return s_mp_leap_i >= g_h2_ng_n;
}
/* what was learned on this map before */
static void mp_learned(void)
{
    char path[MAX_PATH], nm[96], line[160], w[8]; FILE *f; int i, n = 0, own = 0;
    g_h2_ng_xp_n = g_h2_ng_n;
    for (i = 0; i < 2; i++) {       /* what came with the game, then this PC's own */
        snprintf(nm, sizeof nm, "%s_links.txt", g_h2_ng_map);
        if (i) mp_learn_file(path, sizeof path); else if (!starter_file(path, sizeof path, nm)) continue;
        if (!(f = fopen(path, "r"))) continue;
        while (fgets(line, sizeof line, f)) {
            V3 p, q; int m = 0, a, b, v; uint8_t *x;
            if (sscanf(line, "%7s %f %f %f %f %f %f %d", w, &p.x, &p.y, &p.z, &q.x, &q.y, &q.z, &m) < 7) continue;
            own += i;
            a = mp_at((int)floorf(p.x / NG_G + 0.5f), (int)floorf(p.y / NG_G + 0.5f), p.z, 0.3f); b = mp_at((int)floorf(q.x / NG_G + 0.5f), (int)floorf(q.y / NG_G + 0.5f), q.z, 0.3f);
            if (!(x = mp_xp(a, b))) continue;
            v = w[0] == 'b' ? *x + m * 4 : w[0] == 'o' ? *x * 7 / 10 : m; *x = (uint8_t)(v > 255 ? 255 : v < 0 ? 0 : v); n++;
        }
        fclose(f);
    }
    if (own > 3000) {       /* long: down to what it comes to (a line each) */
        mp_learn_file(path, sizeof path);
        if ((f = fopen(path, "w")) != NULL) {
            int k;
            for (i = 0; i < g_h2_ng_n; i++) for (k = 0; k < 8; k++) if (g_h2_ng_xp[i * 8 + k] && g_h2_ng[i].e[k] >= 0) { V3 p = ng_v(i), q = ng_v(g_h2_ng[i].e[k]); fprintf(f, "is %.1f %.1f %.2f %.1f %.1f %.2f %d\n", p.x, p.y, p.z, q.x, q.y, q.z, g_h2_ng_xp[i * 8 + k]); }
            for (i = 0; i < g_h2_ngl_n; i++) if (g_h2_ngl[i].xp) { V3 p = ng_v(g_h2_ngl[i].from), q = ng_v(g_h2_ngl[i].to); fprintf(f, "is %.1f %.1f %.2f %.1f %.1f %.2f %d\n", p.x, p.y, p.z, q.x, q.y, q.z, g_h2_ngl[i].xp); }
            fclose(f);
        }
    }
    if (n) bot_log("[BOT] floor map: %d things learned about its steps\n", n);
}
/* ---- a finished scan is kept in a file for the next match on this map (and for the other copies of the game that play along) ---- */
#define MP_FILE_VER 6
static void mp_keep_path(char *path, size_t n, const char *map, int tmp)      /* one for all copies of the game: with the player's own; each game type has its own */
{
    char dir[MAX_PATH]; const char *data = h2_bot_copy() ? h2_player_data_name() : h2_data_name(); uint32_t o = MEM32(0x4F3218); unsigned ty = o ? MEM32(o + 0x180) & 15 : 0;
    h2_install_dir(dir, sizeof dir);
    snprintf(path, n, "%s%s\\bot_memory", dir, data); CreateDirectoryA(path, NULL);
    if (tmp) snprintf(path, n, "%s%s\\bot_memory\\_floor_%s_%u_%lu.tmp", dir, data, map, ty, (unsigned long)GetCurrentProcessId()); else snprintf(path, n, "%s%s\\bot_memory\\_floor_%s_%u.bin", dir, data, map, ty);
}
static uint32_t mp_keep_key(const char *map)       /* this map as it is here (another version of it, another game type: scanned again) */
{
    uint32_t h = 2166136261u, d = ob_scnr(), sb, i, o = MEM32(0x4F3218);
#define MP_MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    for (i = 0; map[i]; i++) MP_MIX((uint8_t)map[i]);
    if (d) {
        for (i = 0x40; i < 0x3E0; i += 8) { uint32_t c = MEM32(d + i); if (c < 5000) MP_MIX(c * 1000 + i); }      /* how many of everything it has */
        if ((sb = MEM32(d + 0x214)) != 0) MP_MIX(MEM32(sb + 4));
    }
    if (o) MP_MIX(MEM32(o + 0x13C + 0x44));      /* the game type: some things only stand there in some */
#undef MP_MIX
    return h;
}
static int mp_keep_read(const char *map)       /* 1: there it is, 0: no such file, -1: a bad one */
{
    char path[MAX_PATH]; FILE *f; uint32_t h[8]; int ok = 0, n, i, k;
    mp_keep_path(path, sizeof path, map, 0);
    if (!(f = fopen(path, "rb"))) return 0;
    if (fread(h, sizeof h, 1, f) == 1 && h[0] == MP_FILE_VER && h[1] == sizeof(NgNode) && h[2] == sizeof(NgLeap) && h[3] == mp_keep_key(map) && h[4] > 0 && h[4] <= NG_MAX && h[5] <= NG_LEAPS && h[6] == NG_H) {
        n = (int)h[4];
        ok = fread(g_h2_ng_h, sizeof g_h2_ng_h, 1, f) == 1 && fread(g_h2_ng, sizeof *g_h2_ng, n, f) == (size_t)n && fread(g_h2_ng_rim, 1, n, f) == (size_t)n &&
             fread(g_h2_ng_edge, 1, n, f) == (size_t)n && fread(g_h2_ngl_at, sizeof(int), n, f) == (size_t)n && fread(g_h2_ngl, sizeof(NgLeap), h[5], f) == h[5];
        for (i = 0; ok && i < NG_H; i++) if (g_h2_ng_h[i] < -1 || g_h2_ng_h[i] >= n) ok = 0;
        for (i = 0; ok && i < n; i++) {
            if (g_h2_ng[i].next < -1 || g_h2_ng[i].next >= n || g_h2_ngl_at[i] < -1 || g_h2_ngl_at[i] >= (int)h[5]) ok = 0;
            for (k = 0; k < 9; k++) if (g_h2_ng[i].e[k] < -1 || g_h2_ng[i].e[k] >= n) ok = 0;
        }
        for (i = 0; ok && i < (int)h[5]; i++) if (g_h2_ngl[i].from < 0 || g_h2_ngl[i].from >= n || g_h2_ngl[i].to < 0 || g_h2_ngl[i].to >= n || g_h2_ngl[i].next < -1 || g_h2_ngl[i].next >= (int)h[5]) ok = 0;
        if (ok) { g_h2_ng_n = n; g_h2_ngl_n = (int)h[5]; }
        else ok = -1;       /* damaged: what was there is gone too */
    }
    fclose(f);
    if (ok < 0) DeleteFileA(path);
    return ok;
}
static void mp_keep_write(const char *map)
{
    char path[MAX_PATH], tmp[MAX_PATH]; FILE *f; int ok; uint32_t h[8] = { MP_FILE_VER, sizeof(NgNode), sizeof(NgLeap), mp_keep_key(map), (uint32_t)g_h2_ng_n, (uint32_t)g_h2_ngl_n, NG_H, 0 };
    mp_keep_path(path, sizeof path, map, 0); mp_keep_path(tmp, sizeof tmp, map, 1);
    if (!(f = fopen(tmp, "wb"))) return;
    ok = fwrite(h, sizeof h, 1, f) == 1 && fwrite(g_h2_ng_h, sizeof g_h2_ng_h, 1, f) == 1 && fwrite(g_h2_ng, sizeof *g_h2_ng, g_h2_ng_n, f) == (size_t)g_h2_ng_n && fwrite(g_h2_ng_rim, 1, g_h2_ng_n, f) == (size_t)g_h2_ng_n &&
         fwrite(g_h2_ng_edge, 1, g_h2_ng_n, f) == (size_t)g_h2_ng_n && fwrite(g_h2_ngl_at, sizeof(int), g_h2_ng_n, f) == (size_t)g_h2_ng_n && fwrite(g_h2_ngl, sizeof(NgLeap), g_h2_ngl_n, f) == (size_t)g_h2_ngl_n;
    if (fclose(f)) ok = 0;
    if (!ok || !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) DeleteFileA(tmp);
}
/* ---- while they play: floor that is gone (Lockout's glass), and back with the next round ---- */
static int mp_floor_now(V3 q) { return !ray_test(NONE_IDX, NONE_IDX, v3(q.x, q.y, q.z + 0.4f), v3(q.x, q.y, q.z - 0.45f), MP_SOLID); }
static void mp_gone_mark(int i, int gone)
{
    int k, m, j;
    for (k = 0; k < 8; k++) {
        if (gone) g_h2_ng[i].t[k] |= NG_BAD; else g_h2_ng[i].t[k] &= (uint8_t)~NG_BAD;
        for (m = g_h2_ng_h[ng_key(g_h2_ng[i].x - s_ng_dx[k], g_h2_ng[i].y - s_ng_dy[k])]; m >= 0; m = g_h2_ng[m].next)
            if (g_h2_ng[m].e[k] == i) { if (gone) g_h2_ng[m].t[k] |= NG_BAD; else { for (j = 0; j < g_h2_ng_gone_n && g_h2_ng_gone[j].i != m; j++) ; if (j == g_h2_ng_gone_n) g_h2_ng[m].t[k] &= (uint8_t)~NG_BAD; } }
    }
}
void h2_ng_gone(int i)       /* game thread */
{
    int j;
    for (j = 0; j < g_h2_ng_gone_n; j++) if (g_h2_ng_gone[j].i == i) return;
    if (g_h2_ng_gone_n >= 512) return;
    if (!g_h2_ng_gone_n) bot_log("[BOT] floor map: the floor at %.1f %.1f %.1f is gone\n", ng_v(i).x, ng_v(i).y, ng_v(i).z);
    g_h2_ng_gone[g_h2_ng_gone_n].t = 0; g_h2_ng_gone[g_h2_ng_gone_n++].i = i; mp_gone_mark(i, 1);
}
static void mp_car_mark(NgCar *c, int on)
{
    int i;
    if (c->here == on || !g_h2_ng_car) return;
    for (i = 0; i < c->n; i++) if (on) g_h2_ng_car[c->nd[i]]++; else if (g_h2_ng_car[c->nd[i]]) g_h2_ng_car[c->nd[i]]--;
    c->here = on;
}
/* game thread, five times a second: which vehicles stand, and for one that has come to rest somewhere else its shape */
static void mp_cars_tick(DWORD now)
{
    static DWORD look; static int gen = -1; static uint8_t seen[NG_CARS]; uint32_t size, hw, data, i; int k, did = 0;
    if (gen != g_h2_ng_gen) {
        g_h2_cars_n = 0; gen = g_h2_ng_gen;
        if (!g_h2_ng_car) g_h2_ng_car = (uint8_t *)malloc(NG_MAX);
        if (g_h2_ng_car) memset(g_h2_ng_car, 0, NG_MAX);
    }
    if (now - look < 200 || !g_h2_ng_car || !pool(0x4ECBD0, &size, &hw, &data)) return;
    look = now; memset(seen, 0, sizeof seen);
    for (i = 0; i < hw; i++) {
        uint32_t e = data + i * size, o, id; V3 c, f, v; float r; NgCar *q; int m, h, x, y, cx, cy;
        if (!MEM16(e) || MEM8(e + 3) != 1 || !(o = MEM32(e + 8)) || MEM32(o + 0x14) != NONE_IDX) continue;
        r = MEMF(o + 0x3C); if (!(r > 0.25f && r < 6.0f)) continue;
        id = (uint32_t)MEM16(e) << 16 | i; c = v3_at(o + 0x30); f = v3_at(o + 0x70); v = v3_at(o + 0x88);
        for (k = 0; k < g_h2_cars_n && g_h2_cars[k].idx != id; k++) ;
        if (k < g_h2_cars_n) seen[k] = 1;
        if (v.x * v.x + v.y * v.y + v.z * v.z > 0.25f) { if (k < g_h2_cars_n) mp_car_mark(&g_h2_cars[k], 0); continue; }
        if (k < g_h2_cars_n && dist3d(c, g_h2_cars[k].at) < 0.08f && f.x * g_h2_cars[k].f.x + f.y * g_h2_cars[k].f.y + f.z * g_h2_cars[k].f.z > 0.995f) { mp_car_mark(&g_h2_cars[k], 1); continue; }
        if (did) { look = now - 170; continue; }        /* one at a time */
        if (k == g_h2_cars_n) {
            for (k = 0; k < g_h2_cars_n && (g_h2_cars[k].here || object_ptr(g_h2_cars[k].idx)); k++) ;
            if (k == NG_CARS) continue;
            if (k == g_h2_cars_n) { g_h2_cars[k].here = 0; g_h2_cars_n = k + 1; }
            seen[k] = 1;
        }
        did = 1; q = &g_h2_cars[k]; mp_car_mark(q, 0);
        q->idx = id; q->at = c; q->f = f; q->n = 0; q->most = 0;
        q->fl = ray_test(NONE_IDX, NONE_IDX, v3(c.x, c.y, c.z + 0.2f), v3(c.x, c.y, c.z - 2.8f), MP_SOLID) ? c.z - 0.8f * r : c.z + 0.2f - 3.0f * s_ray_t;
        r += 0.3f;
        for (m = 0; m < 16; m++) {
            float cs = cosf(m * 0.3926991f), sn = sinf(m * 0.3926991f), best = 0;
            for (h = 0; h < 3; h++) {
                float z = q->fl + 0.2f + 0.24f * h;
                if (!ray_test(NONE_IDX, NONE_IDX, v3(c.x + cs * r, c.y + sn * r, z), v3(c.x, c.y, z), 0x28u) && r * (1 - s_ray_t) > best) best = r * (1 - s_ray_t);
            }
            q->r[m] = best; if (best > q->most) q->most = best;
        }
        cx = (int)floorf(c.x / NG_G + 0.5f); cy = (int)floorf(c.y / NG_G + 0.5f); m = (int)((q->most + 0.3f) / NG_G) + 1;
        for (x = -m; x <= m; x++) for (y = -m; y <= m; y++)
            for (h = g_h2_ng_h[ng_key(cx + x, cy + y)]; h >= 0; h = g_h2_ng[h].next)
                if (g_h2_ng[h].x == cx + x && g_h2_ng[h].y == cy + y && q->n < 200 && mp_car_in(q, g_h2_ng[h].x * NG_G, g_h2_ng[h].y * NG_G, g_h2_ng[h].z, 0.2f)) q->nd[q->n++] = h;
        mp_car_mark(q, 1);
    }
    for (k = 0; k < g_h2_cars_n; k++) if (!seen[k]) mp_car_mark(&g_h2_cars[k], 0);       /* blown up, or carried off */
}
static void mp_gone_tick(DWORD now)
{
    static int at; int n, k, j;
    for (n = 0; n < 4 && g_h2_ng_gone_n; n++) {
        int i;
        if (at >= g_h2_ng_gone_n) { at = 0; if (n) return; }
        i = g_h2_ng_gone[at].i;
        if (g_h2_ng_gone[at].t && now - g_h2_ng_gone[at].t < 4000) { at++; continue; }
        if (g_h2_ng_gone[at].t && mp_floor_now(ng_v(i))) {      /* whole again */
            g_h2_ng_gone[at] = g_h2_ng_gone[--g_h2_ng_gone_n]; mp_gone_mark(i, 0); continue;
        }
        g_h2_ng_gone[at++].t = now;
        for (k = 0; k < 8; k++) if ((j = mp_at(g_h2_ng[i].x + s_ng_dx[k], g_h2_ng[i].y + s_ng_dy[k], g_h2_ng[i].z, 0.3f)) >= 0 && !(g_h2_ng[j].t[0] & NG_BAD) && !mp_floor_now(ng_v(j))) h2_ng_gone(j);
    }
}
/* the floor points that can be reached from each other (both ways): Tarjan's way, without calling itself */
static void mp_parts(void)
{
    int n = g_h2_ng_n, i, sp = 0, cp = 0, idx = 0, parts = 0, best = 0;
    int *low = (int *)malloc(n * sizeof(int)), *num = (int *)malloc(n * sizeof(int)), *st = (int *)malloc(n * sizeof(int)), *call = (int *)malloc(n * sizeof(int));
    short *at = (short *)malloc(n * sizeof(short));
    int *lk = (int *)malloc(n * sizeof(int)), *size = (int *)calloc(n + 1, sizeof(int));
    if (low && num && st && call && at && lk && size) {
        for (i = 0; i < n; i++) { num[i] = -1; g_h2_ng_part[i] = -1; }
        for (i = 0; i < n; i++) {
            if (num[i] >= 0) continue;
            call[cp++] = i; at[i] = 0; lk[i] = g_h2_ngl_at[i]; num[i] = low[i] = idx++; st[sp++] = i;
            while (cp) {
                int v = call[cp - 1], w = -1;
                if (at[v] < 8) { int k = at[v]++; w = g_h2_ng[v].e[k]; if (w < 0) continue; }
                else if (lk[v] >= 0) { w = g_h2_ngl[lk[v]].to; lk[v] = g_h2_ngl[lk[v]].next; }
                if (w >= 0) {
                    if (num[w] < 0) { num[w] = low[w] = idx++; at[w] = 0; lk[w] = g_h2_ngl_at[w]; st[sp++] = w; call[cp++] = w; }
                    else if (g_h2_ng_part[w] < 0 && num[w] < low[v]) low[v] = num[w];
                    continue;
                }
                if (low[v] == num[v]) { int u; do { u = st[--sp]; g_h2_ng_part[u] = parts; size[parts]++; } while (u != v); parts++; }
                if (--cp && low[v] < low[call[cp - 1]]) low[call[cp - 1]] = low[v];
            }
        }
        for (i = 1; i < parts; i++) if (size[i] > size[best]) best = i;
        g_h2_ng_main = best;
        bot_log("[BOT] floor map: %d of %d points can be walked to from each other\n", size[best], n);
    } else for (i = 0; i < n; i++) g_h2_ng_part[i] = 0, g_h2_ng_main = 0;
    free(low); free(num); free(st); free(call); free(at); free(lk); free(size);
}
#endif

/* ---- walking ---- */
/* the floor point at a place of the grid, nearest in height */
static int mp_at(int ix, int iy, float z, float dz)
{
    int i, b = -1;
    for (i = g_h2_ng_h[ng_key(ix, iy)]; i >= 0; i = g_h2_ng[i].next)
        if (g_h2_ng[i].x == ix && g_h2_ng[i].y == iy && fabsf(g_h2_ng[i].z - z) < dz) { dz = fabsf(g_h2_ng[i].z - z); b = i; }
    return b;
}
#define MP_LK(a, b, k) ((a) >= 0 && (b) >= 0 && ((g_h2_ng[a].e[k] == (b) && !g_h2_ng[a].t[k]) || (g_h2_ng[b].e[((k) + 4) & 7] == (a) && !g_h2_ng[b].t[((k) + 4) & 7])))
/* is this on the walked floor: inside three points that lead to each other, or on the line between two? *z: its height there;
 * *rim: beside a pit */
static struct { int x, y, c[4], l, gen; } s_mp_cell;      /* the last square looked at */
static int mp_on(float x, float y, float *z, int *rim)
{
    float gx = x / NG_G, gy = y / NG_G, fx, fy, za, zb, zc, zd;
    int ix = (int)floorf(gx), iy = (int)floorf(gy), *c = s_mp_cell.c, l, i;
    fx = gx - ix; fy = gy - iy;
    if (s_mp_cell.gen != g_h2_ng_gen || s_mp_cell.x != ix || s_mp_cell.y != iy || (c[0] >= 0 && fabsf(g_h2_ng[c[0]].z - *z) > 0.6f) || c[0] < 0) {
        s_mp_cell.x = ix; s_mp_cell.y = iy; s_mp_cell.gen = g_h2_ng_gen;
        c[0] = mp_at(ix, iy, *z, 0.6f); c[1] = mp_at(ix + 1, iy, *z, 0.6f); c[2] = mp_at(ix, iy + 1, *z, 0.6f); c[3] = mp_at(ix + 1, iy + 1, *z, 0.6f);
        s_mp_cell.l = (MP_LK(c[0], c[1], 0) ? 1 : 0) | (MP_LK(c[0], c[2], 2) ? 2 : 0) | (MP_LK(c[1], c[3], 2) ? 4 : 0) | (MP_LK(c[2], c[3], 0) ? 8 : 0) |
                      (MP_LK(c[0], c[3], 1) ? 16 : 0) | (MP_LK(c[1], c[2], 3) ? 32 : 0);
    }
    l = s_mp_cell.l;
    if (rim) for (*rim = 0, i = 0; i < 4; i++) if (c[i] < 0 || (g_h2_ng_edge && (g_h2_ng_edge[c[i]] & 0x80))) (*rim)++;
    za = c[0] >= 0 ? g_h2_ng[c[0]].z : 0; zb = c[1] >= 0 ? g_h2_ng[c[1]].z : 0; zc = c[2] >= 0 ? g_h2_ng[c[2]].z : 0; zd = c[3] >= 0 ? g_h2_ng[c[3]].z : 0;
    if ((l & 21) == 21 && fy <= fx) { *z = za + (zb - za) * fx + (zd - zb) * fy; return 1; }
    if ((l & 26) == 26 && fy >= fx) { *z = za + (zc - za) * fy + (zd - zc) * fx; return 1; }
    if ((l & 35) == 35 && fx + fy <= 1) { *z = za + (zb - za) * fx + (zc - za) * fy; return 1; }
    if ((l & 44) == 44 && fx + fy >= 1) { *z = zd + (zc - zd) * (1 - fx) + (zb - zd) * (1 - fy); return 1; }
#define MP_LINE 0.16f
    if ((l & 1) && fy < MP_LINE) { *z = za + (zb - za) * fx; return 1; }
    if ((l & 8) && fy > 1 - MP_LINE) { *z = zc + (zd - zc) * fx; return 1; }
    if ((l & 2) && fx < MP_LINE) { *z = za + (zc - za) * fy; return 1; }
    if ((l & 4) && fx > 1 - MP_LINE) { *z = zb + (zd - zb) * fy; return 1; }
    if ((l & 16) && fabsf(fx - fy) < MP_LINE) { *z = za + (zd - za) * fx; return 1; }
    if ((l & 32) && fabsf(fx + fy - 1) < MP_LINE) { *z = zb + (zc - zb) * fy; return 1; }
    return 0;
}
/* a straight walk from a to b, all of it on the walked floor? `slack`: how much of its start may lie beside it. rims: 0 not beside a
 * pit, except where it starts or ends there */
static DWORD s_mp_blocks;       /* some of s_ng_block are in force until then */
static int mp_free(V3 a, V3 b, float slack, int rims)
{
    float l = dist2d(a, b), z = a.z, u;
    int n = (int)(l / 0.11f) + 1, i, rim;
    if (s_mp_blocks) {
        DWORD now = GetTickCount();
        if ((int)(s_mp_blocks - now) < 0) s_mp_blocks = 0;
        else for (i = 0; i < 12; i++) {
            V3 c = s_ng_block[i].at; float x = b.x - a.x, y = b.y - a.y;
            if (!s_ng_block[i].until || (int)(s_ng_block[i].until - now) < 0 || fabsf(c.z - a.z) > 1.5f || l < 0.1f) continue;
            u = ((c.x - a.x) * x + (c.y - a.y) * y) / (l * l); if (u < 0) continue; if (u > 1) u = 1;
            if (dist2d(v3(a.x + x * u, a.y + y * u, 0), c) < 0.45f && u * l > 0.15f) return 0;
        }
    }
    if (g_h2_cars_n && !mp_cars_line(a, b, 0.19f, NONE_IDX)) return 0;
    for (i = 1; i <= n; i++) {
        u = (float)i / n;
        if (!mp_on(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, &z, &rim)) { if (u * l > slack && (1 - u) * l > 0.06f) return 0; }
        else if (!rims && rim > 1 && u * l > 0.6f && (1 - u) * l > 0.6f) return 0;
    }
    return fabsf(z - b.z) < 0.45f;
}
/* the point to start from: near, and to be walked to from here */
static int mp_from(V3 me)
{
    int cx = (int)floorf(me.x / NG_G + 0.5f), cy = (int)floorf(me.y / NG_G + 0.5f), x, y, i, best = -1;
    float bd = 1e9f;
    for (x = -2; x <= 2; x++) for (y = -2; y <= 2; y++)
        for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next) {
            float d, dz = fabsf(g_h2_ng[i].z - me.z);
            if (g_h2_ng[i].x != cx + x || g_h2_ng[i].y != cy + y || dz > 0.7f) continue;
            d = dist2d(ng_v(i), me) + 1.5f * dz;
            if (d > bd + 1.5f) continue;
            if (dist2d(ng_v(i), me) > 0.36f && !mp_free(me, ng_v(i), 0.3f, 1)) d += 1.5f;
            if (g_h2_ng_part && g_h2_ng_part[i] != g_h2_ng_main) d += 0.4f;
            if (d < bd) { bd = d; best = i; }
        }
    return best;
}
static float mp_perch(int i);
static int s_mp_exact;       /* it wants something that lies right there */
/* the edge of a pit, or the top of a low wall above one: a bad place to stop, unless that is where it has to be (Lockout and Ascension: up
 * on to the outer wall, as the nearest place to one who had fallen off, or to hide) */
static float mp_brink(int i, float d) { return !g_h2_ng_edge || (s_mp_exact && d < 0.9f) || !(g_h2_ng_edge[i] & 0x80) ? 0.0f : (d > 0.6f ? 1.5f : 0.0f) + (mp_perch(i) > 0 ? 1.6f : 0.0f); }
/* the point nearest to where it wants to be; one that can be reached, when there is one about as near */
static int mp_to(V3 p, int from)
{
    static const float r[3] = { 1.5f, 3.0f, 5.0f }, h[3] = { 1.0f, 1.6f, 3.0f };
    int t, x, y, i, best = -1; float bd = 1e9f, bb = 0;
    int cx = (int)floorf(p.x / NG_G + 0.5f), cy = (int)floorf(p.y / NG_G + 0.5f);
    for (t = 0; t < 3 && (best < 0 || bb > 0); t++) {      /* (only a bad place that near: farther round, too) */
        int m = (int)(r[t] / NG_G) + 1;
        for (x = -m; x <= m; x++) for (y = -m; y <= m; y++)
            for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next) {
                float d, dz = g_h2_ng[i].z - p.z, br;
                if (g_h2_ng[i].x != cx + x || g_h2_ng[i].y != cy + y || fabsf(dz) > h[t] || dist2d(ng_v(i), p) > r[t]) continue;
                d = dist2d(ng_v(i), p) + (dz > 0.3f ? 2.5f : 1.0f) * fabsf(dz);
                if (g_h2_ng_part && g_h2_ng_part[i] != g_h2_ng_main && !(from >= 0 && g_h2_ng_part[i] == g_h2_ng_part[from])) d += 2.0f;
                if (g_h2_ng_car && g_h2_ng_car[i]) d += 0.7f;
                d += br = mp_brink(i, d);
                if (d < bd) { bd = d; best = i; bb = br; }
            }
    }
    return best;
}
/* the step from one point of the way to the next: its kind, and where the floor ends (a leap) */
static int mp_kind(int a, int b, NgLeap **lp)
{
    int k = ng_dir(a, b), i;
    if (lp) *lp = NULL;
    if (k >= 0) return g_h2_ng[a].t[k];
    if (g_h2_ngl_at) for (i = g_h2_ngl_at[a]; i >= 0; i = g_h2_ngl[i].next) if (g_h2_ngl[i].to == b) { if (lp) *lp = &g_h2_ngl[i]; return g_h2_ngl[i].t; }
    return -1;
}
/* in the air: so that it comes down on `to`. The stick is the speed it is to have, and that comes slowly there (1.05 a second,
 * each second): no stick at all is a brake */
static void mp_pace(float v, DWORD now);
static V3 mp_air(V3 me, V3 vel, V3 to, DWORD now)
{
    float t = mp_fall_time(vel.z, me.z - to.z), ex, ey, e, vx = vel.x, vy = vel.y, v;
    if (t < 0.1f) t = 0.1f;
    ex = to.x - (me.x + vel.x * t); ey = to.y - (me.y + vel.y * t); e = sqrtf(ex * ex + ey * ey);
    if (e > 0.05f) { vx += ex / e * 0.6f; vy += ey / e * 0.6f; }
    v = sqrtf(vx * vx + vy * vy);
    mp_pace(v < 2.2f ? v : 9.0f, now);
    return v < 0.02f ? me : v3(me.x + vx / v, me.y + vy / v, me.z);
}
/* how far beside a place it comes down however it steers (0: it gets there) */
static float mp_miss(V3 me, V3 vel, V3 to)
{
    float t, x, y, m, up = vel.z > 0 ? vel.z * vel.z / (2 * MP_G) : 0;
    if (to.z > me.z + up - 0.03f) return 9.0f;
    t = mp_fall_time(vel.z, me.z - to.z); x = to.x - me.x - vel.x * t; y = to.y - me.y - vel.y * t; m = sqrtf(x * x + y * y) - 0.42f * t * t;
    return m > 0 ? m : 0;
}
/* the place it can come down on: `want` if it gets there, else one of the bit of its way it is at (forward if it can), else any floor */
static V3 mp_land(V3 me, V3 vel, V3 want, int pos)
{
    static V3 keep; static DWORD keep_t; DWORD now = GetTickCount();
    float b, m; V3 to = want; int i;
    if ((b = mp_miss(me, vel, want)) < 0.12f) { keep = want; keep_t = now; return want; }
    b += 0.1f;
    for (i = pos > 3 ? pos - 3 : 0; i < s_ngr_n && i < pos + 9; i++) {
        V3 q = ng_v(s_ngr[i]);
        m = mp_miss(me, vel, q) + (i < pos ? 0.35f : i > pos ? 0.03f * (i - pos) : 0.1f);
        if (m < b) { b = m; to = q; }
    }
    if (b > 0.45f) {
        int cx = (int)floorf((me.x + vel.x * 0.5f) / NG_G + 0.5f), cy = (int)floorf((me.y + vel.y * 0.5f) / NG_G + 0.5f), x, y;
        for (x = -6; x <= 6; x++) for (y = -6; y <= 6; y++)
            for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next) {
                V3 q;
                if (g_h2_ng[i].x != cx + x || g_h2_ng[i].y != cy + y || g_h2_ng[i].z < me.z - 8.0f) continue;
                q = ng_v(i); m = mp_miss(me, vel, q) + 0.3f + (me.z - q.z > 6.5f ? 0.5f : 0.0f) + (g_h2_ng_edge[i] & 0x80 ? 0.1f : 0.0f) + 0.02f * dist2d(me, q);
                if (m < b) { b = m; to = q; }
            }
    }
    if (now - keep_t < 250 && (m = mp_miss(me, vel, keep)) < b + 0.25f && m < 0.6f) to = keep;      /* the one it steers for, not another each moment */
    keep = to; keep_t = now;
    return to;
}
static struct { int link_a, link_b, tries; DWORD t, jump_t, back_t, begun; float best; } s_mp_at;       /* the ledge it is at, and how that goes */
static struct { V3 to; int a, b; DWORD t, used; } s_mp_fly;       /* the jump it is on: where that is to end, whatever it has in mind by now (Ascension: another way half way over, and down beside the wall) */
static int mp_flying(V3 me, V3 vel, DWORD now, V3 *wp)
{
    float z = me.z;
    if (!s_mp_fly.t) return 0;
    if (now - s_mp_fly.t > 2500 || (now - s_mp_fly.t > 300 && vel.z < 0.5f && mp_on(me.x, me.y, &z, NULL) && fabsf(me.z - z) < 0.12f)) { s_mp_fly.t = 0; return 0; }      /* down */
    if (fabsf(vel.z) < 0.3f && now - s_mp_fly.t < 200) return 0;      /* not off the ground yet */
    *wp = mp_air(me, vel, mp_land(me, vel, s_mp_fly.to, s_ngr_pos), now); s_mp_fly.used = now;
    return 1;
}
/* game thread, every tick: is the next bit of its way still what the scan found? */
static volatile int s_mp_see_n, s_mp_see[10]; static volatile DWORD s_mp_see_t;
static volatile int s_mp_wall_a = -1, s_mp_wall_b = -1; static volatile DWORD s_mp_wall_t; static V3 s_mp_wall_at;
static void mp_look(DWORD now)
{
    static int at; int n = s_mp_see_n, a, b, ty; V3 p, q;
    extern void h2_ng_gone(int i);
    if (s_solo || now - s_mp_see_t > 300 || n < 2 || !ng_on()) return;
    if (++at >= n - 1) at = 0;
    a = s_mp_see[at]; b = s_mp_see[at + 1];
    if (a < 0 || b < 0 || a >= g_h2_ng_n || b >= g_h2_ng_n || (ty = mp_kind(a, b, NULL)) < 0 || (ty & NG_BAD)) return;
    p = ng_v(a); q = ng_v(b);
    if (ray_test(NONE_IDX, NONE_IDX, v3(q.x, q.y, q.z + 0.4f), v3(q.x, q.y, q.z - 0.45f), MP_SOLID)) { h2_ng_gone(b); return; }
    if (!NG_T(ty) && at < 7 && !ray_test(s_my_index, NONE_IDX, v3(p.x, p.y, p.z + 0.4f), v3(q.x, q.y, q.z + 0.4f), MP_SOLID | 0x20u) &&
        !mp_car_known(v3(p.x + (q.x - p.x) * s_ray_t, p.y + (q.y - p.y) * s_ray_t, q.z))) { s_mp_wall_at = v3(p.x + (q.x - p.x) * s_ray_t, p.y + (q.y - p.y) * s_ray_t, q.z); s_mp_wall_a = a; s_mp_wall_b = b; s_mp_wall_t = now; }
}
/* walking and not getting anywhere: which way is free? (game thread) Straight on, then more and more to the sides: floor there, nothing
 * upright in the way of its body, no other player either (two of them in a doorway) */
static volatile float s_mp_go_x, s_mp_go_y; static volatile DWORD s_mp_go_t;       /* where it walks to: from its own thread */
static volatile float s_mp_feel_x, s_mp_feel_y; static volatile DWORD s_mp_feel_t; static volatile int s_mp_feel_n;      /* the answer: 0 nothing in front of it, 1.. a way round, -1 none */
static int mp_body_free(V3 me, float dx, float dy, float r)
{
    float z; int w, h;
    if (ray_test(s_my_index, NONE_IDX, v3(me.x + dx * r, me.y + dy * r, me.z + 0.7f), v3(me.x + dx * r, me.y + dy * r, me.z - 0.9f), MP_SOLID | 0x20u) || s_ray_nz < 0.6f) return 0;
    z = me.z + 0.7f - 1.6f * s_ray_t;
    if (z > me.z + 0.55f) return 0;
    for (h = 0; h < 2; h++) for (w = -1; w <= 1; w++) {
        float ox = -dy * 0.15f * w, oy = dx * 0.15f * w, up = h ? 0.6f : 0.17f;
        if (!ray_test(s_my_index, NONE_IDX, v3(me.x + ox, me.y + oy, me.z + up), v3(me.x + ox + dx * (r + 0.1f), me.y + oy + dy * (r + 0.1f), z + up), MP_SOLID | 0x30u)) return 0;
    }
    return 1;
}
static void mp_feel(DWORD now)
{
    static const float a[9] = { 0, 0.45f, -0.45f, 0.9f, -0.9f, 1.35f, -1.35f, 1.9f, -1.9f };
    static DWORD slow_t; static int side; int i; V3 me, v; float gx = s_mp_go_x, gy = s_mp_go_y;
    if (s_solo || !s_mine_obj || now - s_mp_go_t > 200) { slow_t = 0; return; }
    v = v3_at(s_mine_obj + 0x88); me = v3_at(s_mine_obj + 0x64);
    if (v.x * gx + v.y * gy > 0.8f || fabsf(v.z) > 1.2f) { slow_t = 0; return; }
    if (!slow_t) { slow_t = now; return; }
    if (now - slow_t < 180) return;
    for (i = 0; i < 9; i++) {
        float an = side ? -a[i] : a[i], c = cosf(an), s = sinf(an), dx = gx * c - gy * s, dy = gx * s + gy * c;
        if (!mp_body_free(me, dx, dy, 0.35f)) continue;
        if (i > 2) side = an < 0;       /* the same side first the next time: no going to and fro */
        s_mp_feel_x = dx; s_mp_feel_y = dy; s_mp_feel_n = i; s_mp_feel_t = now; return;
    }
    s_mp_feel_n = -1; s_mp_feel_t = now;
}
/* how did the drop or jump go that it was at? */
static void mp_judge(V3 me, int air, DWORD now)
{
    V3 a, b; float lo; int bad = -1;
    if (!s_mp_at.begun) return;
    if (s_mp_at.link_a < 0 || s_mp_at.link_b < 0 || s_mp_at.link_a >= g_h2_ng_n || s_mp_at.link_b >= g_h2_ng_n) { s_mp_at.begun = 0; return; }
    a = ng_v(s_mp_at.link_a); b = ng_v(s_mp_at.link_b); lo = a.z < b.z ? a.z : b.z;
    if (me.z < lo - 4.0f) bad = 16;
    else if (!air) {
        if (me.z < lo - 0.7f || me.z > (a.z > b.z ? a.z : b.z) + 0.8f) bad = 5;      /* lower than either, or higher (into a lift) */
        else if (fabsf(me.z - b.z) < 0.4f && dist2d(me, b) < 2.5f && (fabsf(a.z - b.z) > 0.6f || dist2d(me, b) < 0.8f * dist2d(me, a))) bad = 0;
        else if (now - s_mp_at.begun > 5000) bad = 3;
    }
    if (bad < 0) return;
    mp_learn(s_mp_at.link_a, s_mp_at.link_b, bad);
    s_mp_at.begun = 0;
}
/* a lift from about there to about there is on the map already */
static int mp_lift_known(V3 from, V3 to)
{
    int i;
    for (i = 0; i < g_h2_ngl_n; i++)
        if (NG_T(g_h2_ngl[i].t) == 4 && dist2d(g_h2_ngl[i].at, from) < 2.6f && dist3d(ng_v(g_h2_ngl[i].to), to) < 2.5f) return 1;
    return 0;
}
static float s_mp_adv; static DWORD s_mp_adv_t, s_mp_air_t, s_mp_ground_t; static int s_mp_slow_tries;
static int s_mp_firm_a = -1, s_mp_firm_b; static DWORD s_mp_firm_t;       /* the bit of its way it last stood on */
static DWORD s_mp_said, s_mp_kept_t; static int s_mp_kept = -1;
static DWORD s_mp_end_t;      /* at the end of its way: when */
static int s_mp_again;        /* its way just turned out not to be one: another, at once (0 means "there") */
static float s_mp_pace; static DWORD s_mp_pace_t;       /* slower than it can (its speed), and since when */
static void mp_pace(float v, DWORD now) { s_mp_pace = v; s_mp_pace_t = now; }
static void mp_block_at(V3 at, DWORD now, DWORD ms)
{
    int k, old = 0;
    for (k = 0; k < 12; k++) {
        if (s_ng_block[k].until && dist3d(s_ng_block[k].at, at) < 0.4f) { old = k; break; }
        if (!s_ng_block[k].until || (int)(s_ng_block[k].until - s_ng_block[old].until) < 0) old = k;
    }
    s_ng_block[old].at = at; s_ng_block[old].until = now + ms; s_mp_blocks = now + ms + 1000;
}
static void mp_block(int a, int b, DWORD now, DWORD ms, const char *why)       /* another way for a while */
{
    V3 p = ng_v(a), q = ng_v(b);
    mp_block_at(v3(p.x + (q.x - p.x) * 0.6f, p.y + (q.y - p.y) * 0.6f, q.z), now, ms);
    bot_log("[BOT] floor map: %s at %.1f %.1f %.1f (to %.1f %.1f %.1f): another way for a while\n", why, p.x, p.y, p.z, q.x, q.y, q.z);
    s_ngr_n = 0;
}
/* fell off its way between those two: the second time soon after, another way */
static void mp_fell(int a, int b, DWORD now)
{
    static struct { V3 at; int n; DWORD t; } f[8]; int k, old = 0;
    V3 p = ng_v(a);
    if (!NG_T(mp_kind(a, b, NULL))) mp_learn(a, b, 2);
    for (k = 0; k < 8; k++) {
        if (f[k].n && now - f[k].t < 180000 && dist3d(f[k].at, p) < 0.8f) { f[k].t = now; if (++f[k].n >= 2) { f[k].n = 1; mp_block(a, b, now, 120000, "fell again"); } return; }
        if (now - f[k].t > now - f[old].t) old = k;
    }
    f[old].at = p; f[old].n = 1; f[old].t = now;
}
/* the way from a to b over the scanned floor, in s_ngr; how many points, 0 none. When none leads there: to the point nearest to it
 * (s_mp_short). Distance counts, and what goes wrong: edges of pits, ledges, jumps, places it got stuck at */
static int s_mp_short;
static struct { V3 in, out; } s_mp_port[64];
static int s_mp_port_n, s_mp_port_gen = -1;
static float mp_guess(V3 p, V3 goal)       /* no way is shorter than this: straight on, or through a teleporter or a lift */
{
    float d = dist3d(p, goal), e; int i;
    for (i = 0; i < s_mp_port_n; i++) if ((e = dist2d(p, s_mp_port[i].in)) + 2.0f < d && (e += 2.0f + dist3d(s_mp_port[i].out, goal)) < d) d = e;
    return d;
}
static float mp_perch(int i)       /* so little room there that a jump on to it or from it often goes wrong */
{
    int k, n = 0;
    for (k = 0; k < 8; k++) n += g_h2_ng[i].e[k] >= 0 && !NG_T(g_h2_ng[i].t[k]);
    return n < 2 ? 5.0f : n < 3 ? 2.5f : 0.0f;
}
static int mp_plan(int a, int b)
{
    DWORD now = GetTickCount();
    int hn = 0, i, k, n = g_h2_ng_n, cur = -1, lk;
    V3 goal = ng_v(b);
    s_mp_short = 0;
    if (!ng_buffers()) return 0;
    if (s_mp_port_gen != g_h2_ng_gen) {
        s_mp_port_gen = g_h2_ng_gen; s_mp_port_n = 0;
        for (i = 0; i < g_h2_ngl_n && s_mp_port_n < 64; i++) if (g_h2_ngl[i].t == 3 || g_h2_ngl[i].t == 4) { s_mp_port[s_mp_port_n].in = ng_v(g_h2_ngl[i].from); s_mp_port[s_mp_port_n++].out = ng_v(g_h2_ngl[i].to); }
    }
    for (i = 0; i < n; i++) { s_ng_g[i] = 1e30f; s_ng_from[i] = -1; }
    memset(s_ng_closed, 0, (size_t)n); memset(s_ng_pen, 0, (size_t)n * sizeof(float));
    for (k = 0; k < 12 + (s_nav_carry && s_obl_route ? s_spot_n : 0); k++) {      /* stuck there lately; carrying: where it dies */
        V3 p; float r, add; int cx, cy, x, y, m;
        if (k < 12) { if (!s_ng_block[k].until || (int)(s_ng_block[k].until - now) < 0) continue; p = s_ng_block[k].at; r = 0.8f; add = 12.0f; }
        else { const Spot *sp = &s_spots[k - 12]; if (sp->kind != SPOT_DEATH) continue; p = v3(sp->x, sp->y, sp->z); r = 3.0f; add = 0.8f * sp->count * s_obl_route; }
        cx = (int)floorf(p.x / NG_G + 0.5f); cy = (int)floorf(p.y / NG_G + 0.5f); m = (int)(r / NG_G);
        for (x = -m; x <= m; x++) for (y = -m; y <= m; y++) {
            if (x * x + y * y > m * m + 1) continue;
            for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next)
                if (g_h2_ng[i].x == cx + x && g_h2_ng[i].y == cy + y && fabsf(g_h2_ng[i].z - p.z) < (k < 12 ? 0.8f : 2.0f)) { s_ng_pen[i] += add; if (s_ng_pen[i] > 24.0f) s_ng_pen[i] = 24.0f; }
        }
    }
    s_ng_g[a] = 0; s_ng_heap[hn] = a; s_ng_key[hn++] = 0;
    while (hn > 0) {
        int c = 0;
        V3 pc;
        cur = s_ng_heap[0]; hn--;
        s_ng_heap[0] = s_ng_heap[hn]; s_ng_key[0] = s_ng_key[hn];
        for (;;) {
            int l = c * 2 + 1, rr = l + 1, m = c, th; float tk;
            if (l < hn && s_ng_key[l] < s_ng_key[m]) m = l;
            if (rr < hn && s_ng_key[rr] < s_ng_key[m]) m = rr;
            if (m == c) break;
            th = s_ng_heap[c]; tk = s_ng_key[c]; s_ng_heap[c] = s_ng_heap[m]; s_ng_key[c] = s_ng_key[m]; s_ng_heap[m] = th; s_ng_key[m] = tk;
            c = m;
        }
        if (s_ng_closed[cur]) continue;
        s_ng_closed[cur] = 1;
        if (cur == b) break;
        pc = ng_v(cur);
        for (k = 0, lk = g_h2_ngl_at ? g_h2_ngl_at[cur] : -1; k < 8 || lk >= 0; k++) {
            int nb, c2, t, ty, ed, xp, pit = 0; float cost, d; V3 pn;
            if (k < 8) { nb = g_h2_ng[cur].e[k]; t = g_h2_ng[cur].t[k]; xp = g_h2_ng_xp ? g_h2_ng_xp[cur * 8 + k] : 0; }
            else { nb = g_h2_ngl[lk].to; t = g_h2_ngl[lk].t | (g_h2_ngl[lk].bad > 2 || (g_h2_ng[nb].t[0] & NG_BAD) ? NG_BAD : 0); xp = g_h2_ngl[lk].xp; pit = g_h2_ngl[lk].pit; lk = g_h2_ngl[lk].next; }
            if (nb < 0 || nb >= n || s_ng_closed[nb] || (t & NG_BAD)) continue;
            ty = NG_T(t); pn = ng_v(nb); d = dist3d(pc, pn);
            if (ty == 3 && s_ob_carry) continue;       /* nobody teleports with the flag in hand */
            if (ty == NG_LEAP && s_ob_carry) continue;
            ed = g_h2_ng_edge ? g_h2_ng_edge[nb] : 6;
            cost = s_ng_g[cur] + s_ng_pen[nb] + xp * 0.25f + (g_h2_ng_car && g_h2_ng_car[nb] ? 8.0f : 0.0f);
            if (ty == 0) cost += d + (ed & 0x80 ? 1.2f : (ed & 0x7F) == 0 ? 0.22f : (ed & 0x7F) == 1 ? 0.06f : 0.0f);
            else if (ty == 1) cost += d + (t & NG_THIN ? 0.8f : pc.z - pn.z < 0.45f ? 0.15f : t & NG_SLOW ? pc.z - pn.z > 1.5f ? 6.0f : 3.0f : 0.5f) + (pc.z - pn.z > 5.0f ? 3.0f : 0.0f);
            else if (ty == 2) cost += d + (pn.z - pc.z > 0.5f ? 2.2f : 1.0f) + (t & NG_SLOW ? 2.0f : 0.0f);
            else if (ty == NG_LEAP) cost += d + (pit ? 14.0f : 5.0f);
            else cost += 2.0f;
            if (ty == 2 || ty == NG_LEAP) { float pe = mp_perch(nb); cost += pe + (ty == NG_LEAP ? mp_perch(cur) : 0.0f) + (pe > 0 && (ed & 0x80) ? 14.0f : 0.0f); }      /* up on to a thin wall above a pit: only when there is no other way at all */
            if (cost >= s_ng_g[nb] || hn >= NG_HEAP) continue;
            s_ng_g[nb] = cost; s_ng_from[nb] = cur;
            c2 = hn; s_ng_heap[hn] = nb; s_ng_key[hn++] = cost + mp_guess(pn, goal);
            while (c2 > 0 && s_ng_key[(c2 - 1) / 2] > s_ng_key[c2]) {
                int pp = (c2 - 1) / 2, th = s_ng_heap[c2]; float tk = s_ng_key[c2];
                s_ng_heap[c2] = s_ng_heap[pp]; s_ng_key[c2] = s_ng_key[pp]; s_ng_heap[pp] = th; s_ng_key[pp] = tk; c2 = pp;
            }
        }
    }
    if (!s_ng_closed[b]) {
        float bd = 1e30f;
        for (b = -1, i = 0; i < n; i++) if (s_ng_closed[i]) { V3 p = ng_v(i); float d = dist2d(p, goal) + 2.0f * fabsf(p.z - goal.z); d += mp_brink(i, d); if (d < bd) { bd = d; b = i; } }
        if (b < 0 || b == a) return 0;
        s_mp_short = 1;
    }
    for (n = 0, i = b; i >= 0; i = s_ng_from[i]) if (++n > NG_ROUTE) return 0;
    for (k = n - 1, i = b; i >= 0; i = s_ng_from[i]) s_ngr[k--] = i;
    return n;
}
static int s_mp_flat;        /* the bit of its way it is at is plain walking */
static DWORD s_mp_jump_t;    /* the last jump of the way itself */
/* is the ledge from a down to b as open beside there (to its left, or right)? else a rail or a wall may end right beside it */
static int mp_wide(int a, int b, int left)
{
    int k, n;
    for (k = 0; k < 8 && g_h2_ng[a].e[k] != b; k++) ;
    if (k == 8 || (n = g_h2_ng[a].e[(k + (left ? 2 : 6)) & 7]) < 0 || NG_T(g_h2_ng[a].t[(k + (left ? 2 : 6)) & 7])) return 0;
    return g_h2_ng[n].e[k] >= 0 && NG_T(g_h2_ng[n].t[k]) == NG_T(g_h2_ng[a].t[k]) && !(g_h2_ng[n].t[k] & (NG_THIN | NG_BAD));
}
static int mp_way(V3 me, V3 goal, DWORD now, V3 *wp)
{
    static DWORD ride_t, jump_t, last_t, last_t0; static V3 ride_to, ride_at, last_me; static int ride_l = -1;
    int i, j, k, ty = 0, best = -1, air, onf = 0;      /* onf: it stands on the scanned floor */
    float bd = 1e9f, bu = 0, moved = dist3d(goal, s_ngr_goal), fz = me.z, adv;
    V3 vel = s_mine_obj ? v3_at(s_mine_obj + 0x88) : v3(0, 0, 0);
    NgLeap *lp = NULL;
    s_mp_flat = 0;
    if (now - last_t > 1000 || dist3d(me, last_me) > 3.0f) { if (s_mp_at.begun) { mp_judge(last_me, 0, last_t); s_mp_at.begun = 0; } s_ngr_n = 0; s_mp_adv_t = now; s_mp_adv = 0; ride_t = 0; }       /* not walked by it for a while, or a new life */
    last_t = now; last_me = me;
    if (!mp_on(me.x, me.y, &fz, NULL)) { float z = me.z - 0.7f; fz = mp_on(me.x, me.y, &z, NULL) ? z : me.z; if (me.z - fz < 0.3f) fz = me.z; air = fabsf(vel.z) > (s_mp_fly.t ? 0.3f : 0.9f); }      /* (beside the scanned points it also goes up and down a little when it walks) */
    else { onf = fabsf(me.z - fz) < 0.12f; air = fabsf(vel.z) > 0.3f && (!onf || vel.z > 2.0f); }
    { static DWORD vz_t; if (fabsf(vel.z) > 0.3f) vz_t = now; else if (!onf && s_mp_fly.t && now - s_mp_fly.t < 2500 && now - vz_t < 200) air = 1; }       /* at the top of a jump, too */
    {       /* caught on something, sliding or pushed up and down in one place: that is not in the air */
        static V3 at; static DWORD at_t;
        if (dist3d(me, at) > 0.18f || now - last_t0 > 300) { at = me; at_t = now; }
        if (now - at_t > 450) air = 0;
        last_t0 = now;
    }
    if (air) { s_mp_air_t = now; if (now - s_mp_adv_t > 300) s_mp_adv_t = now - 300; } else s_mp_ground_t = now;
    mp_judge(me, air, now);
    if (ride_t && now - ride_t < 6000) {        /* going up on a lift: in the middle of it, and at its top towards where it gets off */
        if (dist2d(me, ride_to) < 0.5f && fabsf(me.z - ride_to.z) < 0.3f) { ride_t = 0; if (ride_l >= 0 && ride_l < g_h2_ngl_n) { g_h2_ngl[ride_l].bad = 0; mp_learn(g_h2_ngl[ride_l].from, g_h2_ngl[ride_l].to, 0); } }
        else if (!air && now - ride_t > 400) {       /* down again somewhere else, or on another floor */
            ride_t = 0;
            if (ride_l >= 0 && ride_l < g_h2_ngl_n && (dist3d(me, ride_to) > 2.5f || fabsf(me.z - ride_to.z) > 0.6f) && g_h2_ngl[ride_l].bad < 200) { g_h2_ngl[ride_l].bad++; mp_learn(g_h2_ngl[ride_l].from, g_h2_ngl[ride_l].to, 6); }
        }
        else {
            *wp = me.z > ride_to.z + 0.12f || vel.z < 0.5f ? ride_to : dist2d(me, ride_at) > 0.12f ? ride_at : me;
            s_ng_follow_t = s_stuck_t = now; s_route_a = s_route_b = 0; return 1;
        }
    }
    if (s_mp_fly.t) {       /* on a jump that this way (another one) does not have: that first */
        for (i = s_ngr_pos > 3 ? s_ngr_pos - 3 : 0; i + 1 < s_ngr_n && i < s_ngr_pos + 6; i++) if (s_ngr[i] == s_mp_fly.a && s_ngr[i + 1] == s_mp_fly.b) break;
        if ((i + 1 >= s_ngr_n || i >= s_ngr_pos + 6) && mp_flying(me, vel, now, wp)) { s_ng_follow_t = now; return 1; }
    }
    /* where on its way it is: the nearest place on the lines between its points */
    for (i = s_ngr_pos > 2 ? s_ngr_pos - 2 : 0; i < s_ngr_n && i < s_ngr_pos + 14; i++) {
        V3 p = ng_v(s_ngr[i]), q; float u = 0, d, dx, dy, l2;
        if (i + 1 < s_ngr_n && (k = NG_T(mp_kind(s_ngr[i], s_ngr[i + 1], NULL))) < 3) {
            q = ng_v(s_ngr[i + 1]); dx = q.x - p.x; dy = q.y - p.y; l2 = dx * dx + dy * dy;
            u = l2 > 0 ? ((me.x - p.x) * dx + (me.y - p.y) * dy) / l2 : 0; u = u < 0 ? 0 : u > 1 ? 1 : u;
            if (k && u > 0.5f && fabsf(me.z - q.z) > fabsf(me.z - p.z)) u = 0.5f;       /* at the ledge, not over it yet */
            p = v3(p.x + dx * u, p.y + dy * u, k ? u > 0.5f ? q.z : p.z : p.z + (q.z - p.z) * u);
        }
        if (air && p.z > me.z + (vel.z > 0 ? vel.z * vel.z / (2 * MP_G) : 0) + 0.15f) continue;      /* higher than it gets */
        d = dist2d(p, me) + (air ? 0.3f : 1.5f) * (fabsf(p.z - me.z) > 0.2f ? fabsf(p.z - me.z) - 0.2f : 0);
        if (d < bd + 0.02f) { bd = d; best = i; bu = u; }
    }
    if (best >= 0 && bd > (air ? 3.0f : 1.3f)) best = -1;
    if (best < 0 && air && s_ngr_n && s_ngr_pos < s_ngr_n && now - s_mp_ground_t < 1500) { *wp = mp_air(me, vel, mp_land(me, vel, ng_v(s_ngr[s_ngr_pos + 1 < s_ngr_n ? s_ngr_pos + 1 : s_ngr_pos]), s_ngr_pos), now); s_ng_follow_t = now; return 1; }
    if (best < 0 || ((moved > 6.0f || (moved > 1.0f && now - s_ngr_t > 700) || now - s_ngr_t > 6000) && !air && now - jump_t > 300)) {      /* (a jump it has just pressed: that first, it cannot turn round up there) */
        int a, b, was = s_ngr_n;
        static DWORD tried;
        if (best < 0 && s_mp_firm_a >= 0 && now - s_mp_air_t < 500 && now - s_mp_firm_t < 4000 && me.z < ng_v(s_mp_firm_a).z - 0.7f && me.z < ng_v(s_mp_firm_b).z - 0.7f) mp_fell(s_mp_firm_a, s_mp_firm_b, now);
        s_mp_firm_a = -1;
        if (best < 0 && was == 0 && now - tried < 250 && moved < 0.5f) return -1;
        tried = now;
        a = mp_from(me); if (a < 0) a = ng_near(me, 2.0f, 2.5f);
        b = mp_to(goal, a);
        s_ngr_n = s_ngr_pos = 0;
        if (a >= 0 && b >= 0) { s_ngr_goal = goal; s_ngr_t = now; }
        if (a >= 0 && a == b) { s_mp_end_t = now; return 0; }
        if (a >= 0 && b >= 0) s_ngr_n = mp_plan(a, b);
        if (!s_ngr_n) {
            static DWORD bad;
            if (now - bad > 5000) { bad = now; bot_log("[BOT] floor map: no way from %.1f %.1f %.1f (%d) to %.1f %.1f %.1f (%d)\n", me.x, me.y, me.z, a, goal.x, goal.y, goal.z, b); }
            return -1;
        }
        s_run_routes++;
        if (now - s_mp_said > 5000) { V3 q = ng_v(b); s_mp_said = now; bot_log("[BOT] floor map: %d steps to %.1f %.1f %.1f\n", s_ngr_n, q.x, q.y, q.z); }
        best = 0; bu = 0; s_mp_adv = 0; s_mp_adv_t = now; s_mp_kept = -1;
    }
    s_ngr_pos = best;
    if (!air && best + 1 < s_ngr_n && fabsf(ng_v(s_ngr[best]).z - me.z) < 0.5f) { s_mp_firm_a = s_ngr[best]; s_mp_firm_b = s_ngr[best + 1]; s_mp_firm_t = now; }
    if (best >= s_ngr_n - 1) {
        if (s_mp_short && now - s_mp_adv_t < 3000) { *wp = me; s_ng_follow_t = s_stuck_t = now; return 1; }      /* no nearer than this */
        s_mp_end_t = now; return 0;
    }
    s_ng_follow_t = now; s_route_a = s_route_b = 0;
    for (i = best, k = 0; i < s_ngr_n && k < 10; i++) {
        if (i > best && ((ty = mp_kind(s_ngr[i - 1], s_ngr[i], NULL)) < 0 || (ty & NG_BAD))) { s_ngr_n = 0; s_mp_again = 1; return 0; }      /* that floor is gone */
        s_mp_see[k++] = s_ngr[i];
    }
    s_mp_see_n = k; s_mp_see_t = now;
    if (now - s_mp_wall_t < 200 && !air) {      /* something new stands in the way */
        static DWORD said;
        for (i = best; i + 1 < s_ngr_n && i < best + 8; i++) if (s_ngr[i] == s_mp_wall_a && s_ngr[i + 1] == s_mp_wall_b) break;
        if (i + 1 < s_ngr_n && i < best + 8 && now - said > 700) {
            static V3 last; static int n; V3 at = s_mp_wall_at;
            said = now; n = dist3d(at, last) < 1.5f ? n + 1 : 0; last = at;       /* still there: for longer */
            bot_log("[BOT] floor map: something in the way at %.1f %.1f %.1f: round it\n", at.x, at.y, at.z);
            mp_block_at(at, now, n < 2 ? 6000 : 25000); s_ngr_n = 0; s_mp_again = 1; return 0;
        }
    }
    /* careful before a ledge with little room, and in the turns beside a pit */
    {
        float w = dist2d(me, ng_v(s_ngr[best + 1 < s_ngr_n ? best + 1 : best]));
        for (i = best + 1; i + 1 < s_ngr_n && w < 1.4f; i++) {
            int t2 = mp_kind(s_ngr[i], s_ngr[i + 1], NULL); V3 p0 = ng_v(s_ngr[i - 1]), p1 = ng_v(s_ngr[i]), p2 = ng_v(s_ngr[i + 1]);
            if (t2 >= 0 && (t2 & NG_SLOW)) { mp_pace(w > 0.8f ? 1.6f : 1.2f, now); break; }
            if (NG_T(t2)) break;
            if ((g_h2_ng_edge[s_ngr[i]] & 0x80) && w < 0.9f && (p1.x - p0.x) * (p2.x - p1.x) + (p1.y - p0.y) * (p2.y - p1.y) < 0.02f) { mp_pace(1.4f, now); break; }
            w += dist2d(p1, p2);
        }
    }
    /* getting on? */
    adv = best + bu;
    if (adv > s_mp_adv + 0.4f || adv < s_mp_adv - 3.0f) { s_mp_adv = adv; s_mp_adv_t = now; s_mp_slow_tries = 0; }
    ty = mp_kind(s_ngr[best], s_ngr[best + 1], &lp);
    if (ty < 0) { s_ngr_n = 0; s_mp_again = 1; return 0; }
    if (NG_T(ty) == 3 || NG_T(ty) == 4) {       /* a teleporter or a lift: on to it */
        V3 from = ng_v(s_ngr[best]), to = ng_v(s_ngr[best + 1]);
        if (NG_T(ty) == 4 && me.z > from.z + 0.5f && vel.z > 1.0f) { ride_t = now; ride_to = to; ride_at = lp ? lp->at : from; ride_l = lp ? (int)(lp - g_h2_ngl) : -1; *wp = ride_at; return 1; }
        *wp = lp ? lp->at : from; wp->z = from.z;
        if (NG_T(ty) == 4 && dist2d(me, *wp) < 0.7f) mp_pace(0.35f + 2.2f * dist2d(me, *wp), now);      /* not past it and back */
        if (dist2d(me, *wp) < 0.3f) {         /* on the spot: the lift's push, or the teleporter's middle, is just ahead */
            static const float r[4][2] = { { 0.5f, 0 }, { 0, 0.5f }, { -0.5f, 0 }, { 0, -0.5f } };
            if (NG_T(ty) == 4) { if (dist2d(me, *wp) < 0.2f) *wp = me; else mp_pace(0.7f, now); if (now - s_mp_adv_t > 1500 && now - jump_t > 1200) { jump_t = now; s_jump_until = now + 120; } }      /* some only take one that is off the floor */
            else { wp->x += r[(now / 700) & 3][0]; wp->y += r[(now / 700) & 3][1]; }
        } else if (dist2d(from, *wp) > 0.25f && dist2d(me, from) > 0.35f && dist2d(me, *wp) > dist2d(from, *wp) + 0.1f) *wp = from;
        if (now - s_mp_adv_t > 5000) { if (lp && lp->bad < 200) lp->bad++; s_mp_adv_t = now; mp_block(s_ngr[best], s_ngr[best + 1], now, 60000, NG_T(ty) == 4 ? "the lift does not lift" : "the teleporter does not work"); }
        return 1;
    }
    /* the next ledge on the way, up to 2 ahead */
    for (j = best; j + 1 < s_ngr_n && j < best + 5; j++) if (NG_T(ty = mp_kind(s_ngr[j], s_ngr[j + 1], &lp))) break;
    if (j + 1 < s_ngr_n && j < best + 5 && (NG_T(ty) == 1 || NG_T(ty) == 2 || NG_T(ty) == NG_LEAP)) {
        V3 a = ng_v(s_ngr[j]), b = ng_v(s_ngr[j + 1]);
        float dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy), ed = lp ? lp->d : l * 0.5f, along, lat, v;
        dx /= l; dy /= l;
        along = (a.x + dx * ed - me.x) * dx + (a.y + dy * ed - me.y) * dy;      /* still to go to the edge */
        lat = (me.x - a.x) * -dy + (me.y - a.y) * dx;
        v = vel.x * dx + vel.y * dy;
        if (s_mp_at.link_a != s_ngr[j] || s_mp_at.link_b != s_ngr[j + 1]) { s_mp_at.link_a = s_ngr[j]; s_mp_at.link_b = s_ngr[j + 1]; s_mp_at.tries = 0; s_mp_at.t = now; s_mp_at.jump_t = s_mp_at.back_t = s_mp_at.begun = 0; }
        if (!s_mp_at.begun && !air && along < 1.0f && fabsf(lat) < 0.5f) s_mp_at.begun = now;
        if (air && NG_T(ty) == NG_LEAP && !(s_mp_at.jump_t && now - s_mp_at.jump_t < 2500)) { *wp = mp_air(me, vel, mp_land(me, vel, a, j), now); return 1; }      /* on to where that jump starts, first */
        if (air && (along < 0.2f || (s_mp_at.jump_t && now - s_mp_at.jump_t < 2500))) {        /* off it, or up at it */
            if (NG_T(ty) == 2) {
                if (b.z < a.z + MP_KERB ? me.z > a.z + 0.75f || along < -0.2f || vel.z < 0 : me.z > b.z - 0.05f || (vel.z < 0 && mp_miss(me, vel, b) > 0.3f)) *wp = mp_air(me, vel, mp_land(me, vel, v3(b.x + dx * 0.15f, b.y + dy * 0.15f, b.z), j + 1), now);
                else *wp = v3(b.x + dx * 0.4f, b.y + dy * 0.4f, b.z);
            } else *wp = mp_air(me, vel, mp_land(me, vel, b, j + 1), now);
            if (NG_T(ty) == NG_LEAP && lp && me.z < b.z - 0.8f && s_mp_at.tries < 90) { s_mp_at.tries = 99; if (lp->bad < 200) lp->bad++; bot_log("[BOT] floor map: the jump from %.1f %.1f %.1f to %.1f %.1f %.1f fell short (%d times)\n", a.x, a.y, a.z, b.x, b.y, b.z, lp->bad); }
            return 1;
        }
        if (NG_T(ty) == 1) {                    /* down */
            float past = ty & NG_THIN ? 0.15f : 0.6f, cross = along > 0 ? lat * (ed + past) / (along + ed + past) : lat;      /* how far beside its line it goes over the edge */
            if (along < 1.1f && fabsf(cross) < (ty & NG_THIN ? 0.09f : along < 0.15f || mp_wide(s_ngr[j], s_ngr[j + 1], cross > 0) ? 0.3f : 0.13f) && (along < 0.15f || mp_free(me, a, 0.4f, 1))) {
                if ((ty & NG_SLOW) && along < 0.75f) mp_pace(0.8f, now);
                *wp = v3(b.x + dx * past, b.y + dy * past, b.z);
                if (now - s_mp_adv_t > 1500) { s_mp_adv_t = now; mp_block(s_ngr[j], s_ngr[j + 1], now, 60000, "stuck at a drop"); }
                return 1;
            }
        } else {                                /* up, or over a gap */
            int over = NG_T(ty) == 2 && b.z < a.z + MP_KERB;      /* over a rail, down again behind it: how high it is is not kept */
            float rise = over ? 0.75f : b.z - me.z, need = mp_rise_time(rise > 0 ? rise + 0.06f : 0.0f) * (v > 0.5f ? v : 0.5f) + 0.2f;
            int run = NG_T(ty) == NG_LEAP || rise > 0.8f, slow = NG_T(ty) == 2 && (ty & NG_SLOW);      /* not from standing; with little room to land on */
            int still = NG_T(ty) == NG_LEAP && lp && lp->v < 0.1f;      /* over a rail, from standing before it */
            float past = g_h2_ng_edge && (g_h2_ng_edge[s_ngr[j + 1]] & 0x80) && mp_perch(s_ngr[j + 1]) > 0 ? 0.0f : 1.0f;      /* on to a thin wall above a pit: not past the middle of it */
            if (slow && along < 1.3f) mp_pace(1.0f, now);
            if (NG_T(ty) == NG_LEAP && !air && !onf && me.z > a.z + 0.25f && me.z > b.z - 0.1f && along < 0.9f) { mp_pace(1.2f, now); *wp = v3(b.x, b.y, b.z); return 1; }      /* it stands on the rail that this jump goes over */
            if (over && me.z > a.z + 0.2f && !air && !onf) { *wp = v3(b.x + dx * 0.3f, b.y + dy * 0.3f, b.z); return 1; }      /* on the rail */
            if (!over && NG_T(ty) == 2 && rise < 0.1f && dist2d(me, b) < l + 0.3f) { *wp = v3(b.x + dx * 0.3f, b.y + dy * 0.3f, b.z); return 1; }     /* up there already */
            if (NG_T(ty) == NG_LEAP) { need = still ? 0.16f : 0.13f; if (lp && along < 0.7f) mp_pace(still ? 0.4f + 1.6f * (along > 0 ? along : 0) : lp->v * 1.05f, now); }
            if (NG_T(ty) == NG_LEAP && !still && !air && fabsf(v) < 0.3f && now - s_mp_at.t > 1500 && along < 0.45f && mp_miss(me, v3(0, 0, MP_V0), v3(b.x + dx * 0.25f, b.y + dy * 0.25f, b.z)) <= 0) still = 1, need = 0.5f;      /* no room for a run at it, and it gets there without */
            if (s_mp_at.back_t && now - s_mp_at.back_t < 900 && along < 1.25f) {       /* back for a run at it */
                *wp = v3(a.x - dx * 1.3f, a.y - dy * 1.3f, a.z);
                if (mp_free(me, *wp, 0.3f, 1)) return 1;
                s_mp_at.back_t = 0;
            }
            if (along < 1.8f && fabsf(lat) < (NG_T(ty) == NG_LEAP || along < 0.1f || mp_wide(s_ngr[j], s_ngr[j + 1], lat > 0) ? 0.3f : 0.12f) + 0.25f * (along > 0 ? along : 0)) {
                static DWORD press_0, press_t; int press = 0;      /* held back by what it is to jump over, sooner than thought (Cyclotron: a low wall that stands before the edge) */
                /* with the speed it has now, would it come down there? sideways or too fast: slower first (over a rail on Lockout, and past the ledge behind it) */
                static DWORD fit_0, fit_t; int fit = air || now - s_mp_at.t > 6000 || mp_miss(me, v3(vel.x, vel.y, MP_V0), v3(b.x + dx * 0.15f, b.y + dy * 0.15f, b.z)) < 0.12f;
                if (!fit && along < need + 0.1f) { if (now - fit_t > 200) fit_0 = now; fit_t = now; if (now - fit_0 < 900) mp_pace(0.4f, now); else fit = 1; }
                if (!air && along < 0.8f && v < 0.2f) { if (now - press_t > 100) press_0 = now; press_t = now; press = now - press_0 > 150; }
                if ((along < need || (press && !run)) && fit && now - jump_t > 700 && (still ? v > -0.2f && fabsf(lat) < 0.22f : v > (NG_T(ty) == NG_LEAP ? (lp ? lp->v * 0.8f : 1.5f) : slow ? 0.7f : run ? 1.6f : 0.0f) || (!run && v > -0.3f))) {
                    jump_t = s_mp_at.jump_t = now; s_jump_until = now + 120; s_mp_at.tries = s_mp_at.tries >= 90 ? 1 : s_mp_at.tries + 1;
                    s_mp_fly.t = now; s_mp_fly.to = v3(b.x + dx * 0.15f * past, b.y + dy * 0.15f * past, b.z); s_mp_fly.a = s_ngr[j]; s_mp_fly.b = s_ngr[j + 1];
                    if (s_mp_at.tries > 4) { mp_block(s_ngr[j], s_ngr[j + 1], now, 120000, "cannot get up"); s_mp_again = 1; return 0; }
                } else if (run && (press || along < (NG_T(ty) == NG_LEAP ? 0.2f : slow ? 0.35f : 0.45f)) && v < (NG_T(ty) == NG_LEAP ? (lp ? lp->v * 0.6f : 0.8f) : slow ? 0.5f : 0.8f) && now - jump_t > 700) {      /* standing at its foot: back a little */
                    if (NG_T(ty) == 2 && rise < 0.93f && now - s_mp_at.t > 1200 && !air) { jump_t = s_mp_at.jump_t = now; s_jump_until = now + 120; s_mp_at.tries++; s_mp_at.back_t = 0; }      /* no run to be had: up from standing */
                    else s_mp_at.back_t = now;
                    if (now - s_mp_at.t > 9000) { mp_block(s_ngr[j], s_ngr[j + 1], now, 120000, "cannot get up"); s_mp_again = 1; return 0; }
                }
                if (NG_T(ty) == NG_LEAP && lp && lp->pit && !air && along < -0.03f && jump_t != now) { *wp = v3(a.x - dx * 0.25f, a.y - dy * 0.25f, a.z); return 1; }      /* past the edge, and no jump: not over a pit like that */
                *wp = v3(b.x + dx * 0.4f * past, b.y + dy * 0.4f * past, b.z);
                return 1;
            }
        }
        /* not in line with it yet: to the point before it */
        if (j == best) s_mp_flat = along > 0.5f && !air;
        if (j == best) { *wp = v3(a.x - dx * 0.15f, a.y - dy * 0.15f, a.z); if (dist2d(me, *wp) < 0.2f) *wp = v3(b.x, b.y, b.z); return 1; }
    } else j = best + 14 < s_ngr_n - 1 ? best + 14 : s_ngr_n - 1;
    if (air && vel.z < -0.6f) {      /* off an edge that was none on its way */
        *wp = mp_air(me, vel, mp_land(me, vel, ng_v(s_ngr[best + 1]), best + 1), now); return 1;
    }
    /* on top of something that is no floor, a vehicle it just got out of: off it, on along its way, and that for a while */
    if (!air && me.z - fz > 0.3f && now - s_mp_ground_t < 60) {
        static V3 off; static DWORD off_t;
        if (now - off_t > 900) { off = ng_v(s_ngr[best + 4 < s_ngr_n ? best + 4 : s_ngr_n - 1]); off_t = now; }
        if (dist2d(off, me) > 0.4f) { *wp = off; return 1; }
    }
    /* flat: the farthest point of the way it can walk to in a straight line */
    {
        int hi = -1, c;
        if (s_mp_kept > best && s_mp_kept <= j && now - s_mp_kept_t < 120 && s_mp_kept < s_ngr_n) hi = s_mp_kept;
        else {
            for (c = best + 1; c <= j; c++) { if (!mp_free(me, ng_v(s_ngr[c]), 0.32f, 0)) { if (c > best + 2) break; } else hi = c; }
            s_mp_kept = hi; s_mp_kept_t = now;
        }
        if (hi < 0) hi = mp_free(me, ng_v(s_ngr[best + 1]), 0.45f, 1) ? best + 1 : bu > 0.5f || dist2d(me, ng_v(s_ngr[best])) < 0.12f ? best + 1 : best;
        *wp = ng_v(s_ngr[hi]);
        s_mp_flat = !air;
        /* a vehicle fills the walkway and there is no other way: over it */
        if (g_h2_ng_car && !air && best + 2 < s_ngr_n && (g_h2_ng_car[s_ngr[best + 1]] || g_h2_ng_car[s_ngr[best + 2]])) {
            float d = dist2d(*wp, me);
            if (d < 0.6f) *wp = ng_v(s_ngr[best + 3 < s_ngr_n ? best + 3 : best + 2]);
            if ((d = dist2d(*wp, me)) > 0.1f && (vel.x * (wp->x - me.x) + vel.y * (wp->y - me.y)) / d < 0.5f) {
                s_mp_flat = 0;
                if (now - jump_t > 1100 && now - s_mp_adv_t > 250) { jump_t = now; s_jump_until = now + 120; }
            }
        }
    }
    /* walking, on its feet, and not a step farther for a while: something the map does not have stands there */
    if (now - s_mp_adv_t > 800 && !air && sqrtf(vel.x * vel.x + vel.y * vel.y) < 0.7f) {
        s_mp_adv_t = now - 300;
        if (s_mp_slow_tries++ == 0) { if ((best + 2 < s_ngr_n || dist2d(me, ng_v(s_ngr[s_ngr_n - 1])) > 0.8f) && !(g_h2_ng_edge[s_ngr[best]] & 0x80) && !(g_h2_ng_edge[s_ngr[best + 1]] & 0x80)) s_jump_until = now + 120; }
        else if (s_mp_slow_tries >= 3) { s_mp_slow_tries = 0; s_mp_adv_t = now; mp_block(s_ngr[best], s_ngr[best + 1], now, 45000, "something stands"); s_mp_again = 1; return 0; }
    }
    return 1;
}
/* the height of the floor under a place where somebody or something is: not their head (the top of a low wall was nearer to that), and not
 * the floor below when it is right at the edge of an upper one */
static float mp_floor_z(V3 p)
{
    int k, x, y, i, cx = (int)floorf(p.x / NG_G + 0.5f), cy = (int)floorf(p.y / NG_G + 0.5f); float z = p.z, up;
    for (k = 0; k < 6; k++) { z = p.z + 0.05f - 0.3f * k; if (mp_on(p.x, p.y, &z, NULL) && z < p.z + 0.3f) break; }
    if (k == 6) return p.z;
    if (p.z - z > 0.75f) for (up = z + 0.3f, x = -1; x <= 1; x++) for (y = -1; y <= 1; y++)
        for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next)
            if (g_h2_ng[i].x == cx + x && g_h2_ng[i].y == cy + y && g_h2_ng[i].z > up && g_h2_ng[i].z < p.z + 0.3f && dist2d(ng_v(i), p) < 0.3f) z = up = g_h2_ng[i].z;
    return z;
}
/* multiplayer on foot: ng_next's answers: 1 to *wp, 0 there (or straight on), -1 no floor map here */
static int mp_next(V3 me, V3 goal, DWORD now, V3 *wp)
{
    DWORD j = s_jump_until; int r;
    if (s_ng_own_t && now - s_ng_own_t < 300 && dist3d(goal, s_ng_own) > 0.5f) return 0;
    if (!s_mp_exact) goal.z = mp_floor_z(goal);
    s_mp_again = 0; r = mp_way(me, goal, now, wp);
    if (!r && s_mp_again) r = mp_way(me, goal, now, wp);
    if (s_jump_until != j) s_mp_jump_t = now;
    return r;
}
