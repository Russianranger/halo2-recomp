/* h2_move_mp.inc (in h2_bot.c, every pad): multiplayer on foot, whatever wants a bot to go somewhere (a fight, cover, a side-step, a
 * goal): over the scanned floor (h2_nav_grid.inc, h2_nav_mp.inc), not through walls and not over edges (2026-12-30) */

/* ---- where to when nothing calls: a place on this map ---- */
#define MP_PLACES 220
#if BOT_PAD == 0
int g_h2_mp_place[MP_PLACES], g_h2_mp_place_n; int g_h2_mp_place_gen = -1;
#else
extern int g_h2_mp_place[MP_PLACES], g_h2_mp_place_n, g_h2_mp_place_gen;
#endif
static void mp_place_add(V3 p)
{
    int i = mp_to(p, -1), k;
    if (i < 0 || g_h2_mp_place_n >= MP_PLACES || (g_h2_ng_part && g_h2_ng_part[i] != g_h2_ng_main) || dist3d(ng_v(i), p) > 2.0f) return;
    for (k = 0; k < g_h2_mp_place_n; k++) if (dist3d(ng_v(g_h2_mp_place[k]), ng_v(i)) < 1.5f) return;
    g_h2_mp_place[g_h2_mp_place_n++] = i;
}
static void mp_places(void)      /* spawns, guns, flags and hills of the map; and a few anywhere */
{
    static const struct { int at, size, off; } b[3] = { { 0x120, 0x90, 0x40 }, { 0x118, 32, 0 }, { 0x100, 0x34, 0 } };
    uint32_t d = ob_scnr(); int t; uint32_t i;
    g_h2_mp_place_n = 0; g_h2_mp_place_gen = g_h2_ng_gen;
    for (t = 0; d && t < 3; t++) {
        uint32_t n = MEM32(d + b[t].at), q = MEM32(d + b[t].at + 4);
        if (q && n < 1000) for (i = 0; i < n; i++) mp_place_add(v3_at(q + i * b[t].size + b[t].off));
    }
    for (i = 0; i < 400 && g_h2_mp_place_n < 24 && g_h2_ng_n > 0; i++) mp_place_add(ng_v((int)(((unsigned)rand() * 32768u + (unsigned)rand()) % (unsigned)g_h2_ng_n)));
}
static int mp_roam(V3 me, int in_veh, DWORD now, V3 *g)
{
    static int at = -1, gen, had[8], hi; static DWORD since; static float best; int k, t, pick = -1; float ps = -1e9f;
    if (!ng_on()) return 0;
    if (g_h2_mp_place_gen != g_h2_ng_gen) mp_places();
    if (g_h2_mp_place_n < 2) return 0;
    if (gen != g_h2_ng_gen) { gen = g_h2_ng_gen; at = -1; memset(had, 0xFF, sizeof had); }
    if (at >= 0 && at < g_h2_mp_place_n) {
        V3 p = ng_v(g_h2_mp_place[at]); float d = dist2d(p, me);
        if (d < best - 1.0f) { best = d; since = now; }
        if ((d < (in_veh ? 5.0f : 1.8f) && fabsf(p.z - me.z) < (in_veh ? 3.0f : 1.2f)) || now - since > 20000)      /* a car stops 3 short of where it goes */ { had[hi++ & 7] = at; at = -1; }
    }
    if (at < 0) {
        for (t = 0; t < 12; t++) {      /* some way off, and not where it was a moment ago */
            int c = rand() % g_h2_mp_place_n; float d = dist2d(ng_v(g_h2_mp_place[c]), me), lo = in_veh ? 20.0f : 8.0f, hi_ = in_veh ? 90.0f : 40.0f, s = d < lo ? d - lo - 12.0f : d > hi_ ? hi_ - d : 0;
            for (k = 0; k < 8; k++) if (had[k] == c) s -= 30.0f;
            s += (rand() & 7);
            if (s > ps) { ps = s; pick = c; }
        }
        at = pick; since = now; best = dist2d(ng_v(g_h2_mp_place[at]), me);
        { V3 p = ng_v(g_h2_mp_place[at]); bot_log("[BOT] nothing calls: having a look at %.1f %.1f %.1f (%.0f away)\n", p.x, p.y, p.z, best); }
    }
    *g = ng_v(g_h2_mp_place[at]);
    return 1;
}
/* just out of sight: to where that one was seen last */
static int mp_last_seen(V3 me, int in_veh, DWORD now, V3 *g)
{
    int j, b = -1;
    for (j = 0; j < DM_P; j++) if (s_dk[j].known_t && s_dk[j].went_t != s_dk[j].known_t && now - s_dk[j].known_t < 6000 && (b < 0 || s_dk[j].known_t > s_dk[b].known_t)) b = j;
    if (b < 0) return 0;
    if (dist2d(s_dk[b].known, me) < (in_veh ? 5.0f : 1.5f)) { s_dk[b].went_t = s_dk[b].known_t; return 0; }
    *g = s_dk[b].known;
    return 1;
}

/* ---- the stick ----
 * What the game makes of it on foot (2026-12-30, 2,408 steady steps in every direction and strength, all of them fit):
 * 0.274 of each axis does nothing, the circle that is left is pulled out to a square, each axis is rounded to fifteenths,
 * and that is the share of its speed: 2.25 a second forward, 2.0 to the side and back, never more. So a direction near
 * straight ahead came out as straight ahead, others as much as 10 degrees beside where it wanted to go: past the end of
 * a kerb, into the post of a doorway. This is the stick that does give a direction (right, forward) and a speed */
static void mp_stick(float r, float f, float v, float *sx, float *sy)
{
    float l = sqrtf(r * r + f * f), b, top, best = 1e9f, h, c; int n, n0 = 15, n1 = 15, i, j, bi = 0, bj = 0;
    *sx = *sy = 0;
    if (l < 0.02f || v <= 0.02f) return;
    r /= l; f /= l; top = f > 0.34f ? 2.25f : 2.0f;
    b = fabsf(r) > fabsf(f) ? fabsf(r) : fabsf(f);
    v = v / top * 15;      /* in fifteenths */
    if (v < 15) { n0 = (int)(v * b * 0.8f); n1 = (int)(v * b * 1.2f) + 1; if (n0 < 1) n0 = 1; if (n1 > 15) n1 = 15; }
    for (n = n0; n <= n1; n++) {
        i = (int)floorf(n * r / b + 0.5f); j = (int)floorf(n * f / b + 0.5f); h = sqrtf((float)(i * i + j * j));
        c = 2.0f * fabsf(i * f - j * r) / h + (n0 < n1 ? fabsf(h - v) / v : 0);
        if (c < best) { best = c; bi = i; bj = j; }
    }
    h = sqrtf((float)(bi * bi + bj * bj)); b = (float)(abs(bi) > abs(bj) ? abs(bi) : abs(bj)) / 15 / h;
    if (bi) *sx = (bi > 0 ? 1 : -1) * (0.274f + 0.726f * abs(bi) * b);
    if (bj) *sy = (bj > 0 ? 1 : -1) * (0.274f + 0.726f * abs(bj) * b);
}

/* to a gun, a vehicle: 0 straight to it (all of that is floor, or the way ends here), 1 to *wp, -1 no floor map. Not by how far it is: right at
 * that distance it went to and fro between a straight walk into a wall and the way round it */
static int mp_to_thing(V3 me, V3 at, DWORD now, V3 *wp)
{
    int k;
    if (!ng_on()) return -1;
    at.z = mp_floor_z(at);
    if (dist2d(me, at) < 14.0f && mp_free(me, at, 0.3f, 1)) return 0;
    s_mp_exact = 1; k = nav_next(me, at, now, wp) == 1; s_mp_exact = 0;
    return k;
}
/* the first seconds on a map that is still being looked at (the first match there; most are done in one to four seconds): 2: stay where it is,
 * 1: slowly, a run is too fast to stop at an edge it has only just seen */
static int mp_unscanned(DWORD now)
{
    static DWORD since, last;
    if (ng_on() || NAVMAP) { since = 0; return 0; }
    if (!since || now - last > 2000) since = now;
    last = now;
    return now - since < 4000 ? 2 : now - since < 9000;
}
/* falling (or jumping) from p at v a second: does it come down on floor? *at: where */
static int mp_falls_on(V3 p, V3 v, V3 *at)
{
    float t = 0.05f + (v.z > 0 ? v.z / MP_G : 0), end = t + 2.4f;
    for (; t < end; t += 0.07f) {
        float z = p.z + v.z * t - 0.5f * MP_G * t * t, f = z + 0.05f;
        if (mp_on(p.x + v.x * t, p.y + v.y * t, &f, NULL) && z < f + 0.15f) { if (at) *at = v3(p.x + v.x * t, p.y + v.y * t, f); return 1; }
    }
    return 0;
}
/* at the wheel: the edge of a pit within what it takes to stop, the way it rolls: the brake (Waterworks: away from an enemy at full speed, and
 * off the end of the walkway) */
static float mp_brake(uint32_t vehicle, float yaw, float thr, DWORD now)
{
    static DWORD said; uint32_t vo = object_ptr(vehicle); V3 p, v; float sp, dx, dy, u, stop; int i, last;
    if (!ng_on() || !vo || is_flyer(vo)) return thr;
    p = v3_at(vo + 0x64); v = v3_at(vo + 0x88); sp = sqrtf(v.x * v.x + v.y * v.y);
    if ((last = ng_near(v3(p.x, p.y, p.z - 0.3f), 0.8f, 1.2f)) < 0) return thr;      /* where nobody walks: nothing known about it */
    if (sp > 0.6f) { dx = v.x / sp; dy = v.y / sp; } else if (fabsf(thr) > 0.05f) { dx = cosf(yaw) * (thr > 0 ? 1 : -1); dy = sinf(yaw) * (thr > 0 ? 1 : -1); } else return thr;
    stop = 0.9f + 0.45f * sp;
    for (u = 0.5f; u < stop; u += 0.5f) {
        if ((i = ng_near(v3(p.x + dx * u, p.y + dy * u, g_h2_ng[last].z), 0.6f, 0.9f)) >= 0) { last = i; continue; }
        if (!(g_h2_ng_edge[last] & 0x80)) return thr;      /* a wall, or a drop that ends on floor */
        if (now - said > 5000) { said = now; bot_log("[BOT] driving: a pit %.1f ahead at %.1f a second: braking\n", u, sp); }
        return dx * cosf(yaw) + dy * sinf(yaw) > 0 ? -1.0f : 1.0f;
    }
    return thr;
}
/* flying, and getting out here is the end of it: no floor where it would come down, as fast as it goes */
static int mp_no_ground(uint32_t vehicle, V3 me)
{
    uint32_t vo = object_ptr(vehicle); V3 v; int i;
    if (!ng_on() || !vo || !is_flyer(vo)) return 0;
    v = v3_at(vo + 0x88); if (v.z > 0) v.z = 0;
    for (i = 0; i < 15; i++) {      /* the button is held for half a second; and it is set down beside it, on whichever side */
        static const float ox[5] = { 0, 1, -1, 0, 0 }, oy[5] = { 0, 0, 0, 1, -1 }; float t = 0.25f * (i / 5);
        if (!mp_falls_on(v3(me.x + v.x * t + ox[i % 5], me.y + v.y * t + oy[i % 5], me.z + v.z * t - 0.4f), v, NULL)) return 1;
    }
    return 0;
}

/* ---- at the wheel ---- */
/* how far a car gets from p that way, over floor with room beside it */
static float mp_drive_free(V3 p, float ang, float most, DWORD now)
{
    float c = cosf(ang), s = sinf(ang), u, z = p.z;
    ng_clearance(now);
    for (u = 0.5f; u <= most; u += 0.5f) {
        int i = mp_at((int)floorf((p.x + c * u) / NG_G + 0.5f), (int)floorf((p.y + s * u) / NG_G + 0.5f), z, 0.75f);
        if (i < 0 || (s_ng_clr && u > 1.5f && s_ng_clr[i] < 2)) return u - 0.5f;
        z = g_h2_ng[i].z;
    }
    return most;
}
/* away from somebody on foot, where there is road: the heading */
static float mp_drive_away(V3 p, V3 from, float yaw, DWORD now)
{
    float a0 = atan2f(p.y - from.y, p.x - from.x), best = -1e9f, ba = a0; int k;
    if (!ng_on()) return a0;
    for (k = -4; k <= 4; k++) {
        float a = a0 + k * 0.3926991f, s = mp_drive_free(p, a, 14.0f, now) - 1.2f * fabsf((float)k) - 1.5f * fabsf(wrap(a - yaw));
        if (s > best) { best = s; ba = a; }
    }
    return wrap(ba);
}
/* ---- the last word on a step ---- */
/* that way, is it floor for `r`? 1 yes, 2 down a ledge it can take, 0 no: a wall, a kerb, an edge */
static int mp_way_free(V3 me, float dx, float dy, float r)
{
    float z = me.z, u, x = me.x, y = me.y; int i, n = 0;
    for (u = 0.15f; u < r + 0.01f; u += 0.15f) {
        float px = me.x + dx * u, py = me.y + dy * u, lo = 1e9f; int cx, cy, ax, ay;
        if (mp_on(px, py, &z, NULL)) { x = px; y = py; n = 1; if (g_h2_cars_n && u > 0.4f && !mp_cars_line(me, v3(px, py, z), 0.18f, s_drive_idx)) return 0; continue; }
        if (u < 0.2f && !n) continue;       /* beside the floor points itself */
        cx = (int)floorf(px / NG_G + 0.5f); cy = (int)floorf(py / NG_G + 0.5f);
        for (ax = -1; ax <= 1; ax++) for (ay = -1; ay <= 1; ay++)
            for (i = g_h2_ng_h[ng_key(cx + ax, cy + ay)]; i >= 0; i = g_h2_ng[i].next)
                if (g_h2_ng[i].x == cx + ax && g_h2_ng[i].y == cy + ay && g_h2_ng[i].z < z - 0.35f && g_h2_ng[i].z > z - 2.4f && dist2d(ng_v(i), v3(px, py, 0)) < 0.45f && z - g_h2_ng[i].z < lo) lo = z - g_h2_ng[i].z;
        i = mp_at((int)floorf(x / NG_G + 0.5f), (int)floorf(y / NG_G + 0.5f), z, 0.7f);
        if (lo < 1e8f && i >= 0) {      /* lower floor there: is it open in between? */
            int k = (int)floorf(atan2f(dy, dx) / 0.7853982f + 0.5f) & 7, b = g_h2_ng[i].e[k];
            if ((b >= 0 && NG_T(g_h2_ng[i].t[k]) == 1 && !(g_h2_ng[i].t[k] & NG_BAD)) || (g_h2_ng_rim[i] >> k & 1)) return (g_h2_ng_rim[i] >> k & 1) ? 0 : 2;
        }
        return 0;
    }
    return 1;
}
/* the floor point nearest to here, and whether that is at the edge of a pit */
static int mp_nearest(V3 p, float r, int *pit)
{
    int cx = (int)floorf(p.x / NG_G + 0.5f), cy = (int)floorf(p.y / NG_G + 0.5f), x, y, i, b = -1; float bd = r;
    for (x = -2; x <= 2; x++) for (y = -2; y <= 2; y++)
        for (i = g_h2_ng_h[ng_key(cx + x, cy + y)]; i >= 0; i = g_h2_ng[i].next) {
            float d;
            if (g_h2_ng[i].x != cx + x || g_h2_ng[i].y != cy + y || fabsf(g_h2_ng[i].z - p.z) > 0.7f || (d = dist2d(ng_v(i), p)) >= bd) continue;
            bd = d; b = i;
        }
    if (pit) *pit = b >= 0 && g_h2_ng_rim[b] != 0;
    return b;
}
/* away from an enemy: some way off, farther from them than now, best round a corner (no straight walk from them to there) */
static int mp_back_off(V3 me, V3 foe, DWORD now, V3 *to)
{
    static V3 keep; static DWORD keep_t; static int have; int k, m; float best = -1e9f; V3 b = me;
    if (!ng_on()) return 0;
    if (have && now - keep_t < 2500 && dist2d(keep, me) > 1.0f && dist3d(keep, me) < 14.0f) { *to = keep; return 1; }
    have = 0;
    for (k = 0; k < 16; k++) for (m = 0; m < 3; m++) {
        float a = k * 0.3926991f, r = 3.0f + 2.5f * m, s; V3 p = v3(me.x + cosf(a) * r, me.y + sinf(a) * r, me.z); int i = mp_nearest(p, 1.2f, NULL);
        if (i < 0 || (g_h2_ng_part && g_h2_ng_part[i] != g_h2_ng_main)) continue;
        p = ng_v(i);
        s = dist2d(p, foe) - dist2d(me, foe) - 0.3f * r - (g_h2_ng_edge[i] & 0x80 ? 1.0f + mp_perch(i) : 0.0f);
        if (!mp_free(foe, p, 0.8f, 1)) s += 4.0f;
        if ((p.x - me.x) * (foe.x - me.x) + (p.y - me.y) * (foe.y - me.y) > 0.5f * r * dist2d(me, foe)) s -= 6.0f;      /* past them */
        if (s > best) { best = s; b = p; have = 1; }
    }
    if (!have || best < -3.0f) { have = 0; return 0; }
    keep = b; keep_t = now; *to = b;
    return 1;
}
/* in the air with nothing under it that it meant to land on: to the nearest floor it can still get to */
static int mp_save(V3 me, V3 vel, DWORD now, V3 *move)
{
    static DWORD said, down_t; V3 at, to; float z = me.z, t, sp = sqrtf(vel.x * vel.x + vel.y * vel.y);
    if (vel.z > -0.9f) { down_t = 0; return 0; }
    if (!down_t) down_t = now;
    if (now - down_t < 60 || (mp_on(me.x, me.y, &z, NULL) && me.z - z < 0.35f)) return 0;
    /* where does it come down as it goes now? on floor: nothing to do */
    for (t = 0.05f; t < 1.7f; t += 0.08f) {
        float zz = me.z + vel.z * t - 0.5f * MP_G * t * t, f = zz + 0.05f;
        if (mp_on(me.x + vel.x * t, me.y + vel.y * t, &f, NULL) && zz < f + 0.1f) { move->x = vel.x; move->y = vel.y; mp_pace(sp, now); return 1; }
    }
    at = v3(me.x + vel.x * 0.6f, me.y + vel.y * 0.6f, me.z);
    to = mp_land(me, vel, v3(at.x, at.y, me.z + 9.0f), 0);
    if (to.z > me.z + 5.0f) return 0;
    if (now - said > 3000) { said = now; bot_log("[BOT] off the floor at %.1f %.1f %.1f: steering for %.1f %.1f %.1f\n", me.x, me.y, me.z, to.x, to.y, to.z); }
    to = mp_air(me, vel, to, now);
    move->x = to.x - me.x; move->y = to.y - me.y;
    return 1;
}
static int mp_way_free(V3 me, float dx, float dy, float r), mp_nearest(V3 p, float r, int *pit);
/* whom it goes after: one of them for a few seconds, not each tick the one that happens to be nearest (it turned round twice a second
 * between two behind walls and got nowhere) */
static Enemy *mp_chase(V3 me, Enemy *target, Enemy *hidden, Enemy *en, int n, DWORD now)
{
    static uint32_t unit = 0xFFFFFFFFu; static DWORD since; static Enemy last; int i;
    Enemy *go = target ? target : hidden ? hidden : NULL;
    for (i = 0; !go && i < n; i++) if (en[i].unit != s_dm_ign) go = &en[i];
    if (target && target->los == 1) { unit = target->unit; since = now; last = *target; return target; }
    if (now - since < 5000 && unit != s_dm_ign && object_ptr(unit)) {
        for (i = 0; i < n; i++) if (en[i].unit == unit) { last = en[i]; return target && target->unit == unit ? target : hidden && hidden->unit == unit ? hidden : &en[i]; }
        last.d = dist3d(last.at, me); last.los = 0;
        if (now - since < 3000 && last.unit == unit && last.d > 1.5f) return &last;      /* round a corner: to where it was */
    }
    if (!go) return NULL;
    unit = go->unit; since = now; last = *go;
    return go;
}
/* where to after them (0), or away from them (1): another place at most every so often (two in sight by turns, one a floor up) */
static V3 mp_commit(int what, V3 me, V3 goal, DWORD now)
{
    static struct { V3 keep; DWORD t, used; } c[2]; DWORD ms = what ? 1500 : 900;
    if (now - c[what].used > 500 || now - c[what].t > ms || dist3d(goal, c[what].keep) < 2.5f || dist2d(me, c[what].keep) < 1.2f) {
        if (dist3d(goal, c[what].keep) >= 2.5f || now - c[what].used > 500) c[what].t = now;
        c[what].keep = goal;
    }
    c[what].used = now;
    return c[what].keep;
}
/* a hop to get unstuck, that way: is there floor all the way and where it comes down? */
static int mp_hop_ok(V3 me, float hx, float hy)
{
    float l = sqrtf(hx * hx + hy * hy);
    return !ng_on() || l < 0.01f || mp_nearest(me, 0.8f, NULL) < 0 || mp_way_free(me, hx / l, hy / l, 2.2f) == 1;
}
/* a jump that is none of its way (something the map does not have stands there, a grenade, a melee): where is it to come down? It steers for
 * that then, whatever it has in mind by now. None at all if its speed carries it over an edge */
static V3 s_mp_wish; static DWORD s_mp_wish_t;      /* the way the stick goes now, one long */
static void mp_any_jump(V3 me, V3 vel, DWORD now)
{
    float z = me.z; V3 to = me;
    if (s_mp_fly.t || fabsf(vel.z) > 1.0f || !mp_on(me.x, me.y, &z, NULL) || fabsf(me.z - z) > 0.15f) return;      /* a jump of its way, in the air, or on something that is not on the map */
    if (vel.x * vel.x + vel.y * vel.y > 0.5f) { if (!mp_falls_on(me, v3(vel.x, vel.y, MP_V0), &to)) { s_jump_until = now; return; } }
    else if (now - s_mp_wish_t < 100) {      /* from standing: a step forward, over what holds it up, but not towards a pit */
        V3 p = v3(me.x + s_mp_wish.x * 0.9f, me.y + s_mp_wish.y * 0.9f, me.z); int pit, i = mp_nearest(p, 0.7f, &pit);
        if (i >= 0 && !pit) { p.z = me.z + 0.05f; if (!mp_on(p.x, p.y, &p.z, NULL)) p = ng_v(i); to = p; }
    }
    s_mp_fly.t = now; s_mp_fly.to = to; s_mp_fly.a = s_mp_fly.b = -1;
}
static int mp_sidestep(V3 *move, float l, DWORD now)
{
    float x = -move->y / l, y = move->x / l;
    if (now - s_strafe_t > (DWORD)(SET(S_STRAFE_T) * 1000)) { s_strafe_t = now; s_strafe_dir = -s_strafe_dir; }
    move->x = x * s_strafe_dir; move->y = y * s_strafe_dir;
    return 2;
}
/* multiplayer, on foot: from what it wants to where it goes. moving: 0 stands, 1 walks, 2 side-steps. foe: the one in its sights */
static int mp_guide(V3 me, V3 vel, V3 *move, int moving, const V3 *foe, DWORD now)
{
    static DWORD far_t;
    float l = sqrtf(move->x * move->x + move->y * move->y); int way = now == s_ng_follow_t;
    if (!ng_on()) return moving;
    if (!way) { V3 to; if (mp_flying(me, vel, now, &to)) { move->x = to.x - me.x; move->y = to.y - me.y; return 1; } }
    if (!way && mp_save(me, vel, now, move)) return 1;
    if (moving == 1 && way && !foe && now - far_t < 800 && l > 0.1f) return mp_sidestep(move, l, now);      /* out of sight for a moment only */
    if (moving != 1 || way || l < 0.9f || now < s_unstick_until) return moving;
    {       /* straight there only when that is all floor; else by the way there */
        V3 to = v3(me.x + move->x, me.y + move->y, me.z), wp; float z; int t;
        if (foe && dist2d(to, *foe) < 0.7f) to.z = foe->z;
        z = to.z;
        if (!foe && !mp_on(to.x, to.y, &z, NULL)) z = to.z;
        to.z = z;
        if (l < 14.0f && mp_free(me, to, 0.35f, 0)) return moving;
        if (foe) to = mp_commit(0, me, to, now);
        t = mp_next(me, to, now, &wp);
        if (t < 0) return mp_sidestep(move, l, now);        /* no way there at all (a Banshee, a roof): not at it, but never standing still either */
        if (t == 1 && foe && dist2d(to, *foe) < 0.7f && l < 14.0f && (s_ngr_n - s_ngr_pos) * 0.6f > 2.0f * l + 5.0f) { far_t = now; return mp_sidestep(move, l, now); }      /* in sight, but a long way round: shoot from here, not the back turned to them */
        if (t == 1) { move->x = wp.x - me.x; move->y = wp.y - me.y; s_route_used = 1; }
    }
    return moving;
}
/* the direction it is about to walk in (world), last of all */
static void mp_step_to(V3 me, V3 vel, int moving, float *wx, float *wy, DWORD now)
{
    static float hx, hy; static DWORD held, feel_t; static float last_a; static DWORD last_t;
    float l = sqrtf(*wx * *wx + *wy * *wy), dx, dy, sp, r, z = me.z; int way = now == s_ng_follow_t, t, ok;
    if (!ng_on() || l < 0.05f) return;
    dx = *wx / l; dy = *wy / l;
    if (vel.z < -0.9f || vel.z > 1.2f || s_mp_fly.used == now) { held = 0; return; }     /* in the air: mp_air, mp_save */
    /* walking and getting nowhere: a way round (mp_feel) */
    if (moving == 1 && now >= s_unstick_until && (!way || s_mp_flat)) {
        s_mp_go_x = dx; s_mp_go_y = dy; s_mp_go_t = now;
        if (now - s_mp_feel_t < 60 && s_mp_feel_n > 0 && s_mp_feel_t != feel_t) { hx = s_mp_feel_x; hy = s_mp_feel_y; held = now; feel_t = s_mp_feel_t; }
    } else held = 0;
    if (way) {
        if (held && now - held < 260 && mp_way_free(me, hx, hy, 0.5f)) { *wx = hx * l; *wy = hy * l; }
        return;
    }
    if (!mp_on(me.x, me.y, &z, NULL)) {
        int i;
        if (moving == 2 && (i = mp_nearest(me, 0.8f, NULL)) >= 0) {      /* on the last half step before a wall or an edge, and side-stepping there: back between the points first (off Lockout's middle, in a fight) */
            V3 q = ng_v(i); float ex = q.x - me.x, ey = q.y - me.y, el = sqrtf(ex * ex + ey * ey);
            if (el > 0.1f && dx * ex + dy * ey < 0.5f * el) { *wx = ex / el * l; *wy = ey / el * l; if (now < s_jump_until && now - s_mp_jump_t > 400) s_jump_until = now; return; }
        }
        if (mp_at((int)floorf(me.x / NG_G + 0.5f), (int)floorf(me.y / NG_G + 0.5f), me.z, 0.6f) < 0) return;      /* on something that is not on the map */
    }
    {       /* over the edge of a pit already, or about to go over it as fast as it is: back on to the floor */
        int pit = 0, i; V3 pr = v3(me.x + vel.x * 0.2f, me.y + vel.y * 0.2f, me.z); float zz = me.z;
        if (!mp_on(pr.x, pr.y, &zz, NULL) && mp_nearest(pr, 0.9f, &pit) >= 0 && pit && (i = mp_nearest(me, 1.0f, NULL)) >= 0) {
            V3 q = ng_v(i); float ex = q.x - pr.x, ey = q.y - pr.y, el = sqrtf(ex * ex + ey * ey);
            if (el > 0.05f) { *wx = ex / el * l; *wy = ey / el * l; } else *wx = *wy = 0;
            if (now < s_jump_until && now - s_mp_jump_t > 400) s_jump_until = now;
            return;
        }
    }
    if (held && now - held < 260 && mp_way_free(me, hx, hy, 0.5f)) { *wx = hx * l; *wy = hy * l; return; }
    sp = vel.x * dx + vel.y * dy; r = 0.55f + (sp > 0 ? sp * 0.18f : 0);
    ok = mp_way_free(me, dx, dy, r);
    if (now < s_jump_until && now - s_mp_jump_t > 400 && !mp_way_free(me, dx, dy, 2.4f)) s_jump_until = now;       /* no hop over an edge or into a wall */
    if (ok == 1 || (ok == 2 && moving == 1 && now >= s_unstick_until)) return;
    for (t = 0; t < 8; t++) {       /* a little to the side, and more; the side of the last time first */
        float a = 0.45f * (t / 2 + 1) * (t & 1 ? -1 : 1) * (now - last_t < 700 && last_a < 0 ? -1.0f : 1.0f), c = cosf(a), s = sinf(a), nx = dx * c - dy * s, ny = dx * s + dy * c;
        if (mp_way_free(me, nx, ny, r) != 1) continue;
        *wx = nx * l; *wy = ny * l; last_a = a; last_t = now;
        return;
    }
    if (moving == 2) { s_strafe_dir = -s_strafe_dir; s_strafe_t = now; }      /* the other way then */
    *wx = *wy = 0;
}
