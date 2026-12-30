/* h2_bot_local.c -- the bots on this PC are nobody's split screen (2026-12-29).
 *
 * A bot added on Choose Profile is local player 2, 3 or 4: to the game a person with a controller of their own at the same
 * screen. With one person there that went wrong twice:
 *
 * What you hear. In split screen everyone shares the speakers, so the game puts an ear at every local player's camera and
 * plays what is done by or to any of them as the listener's own: their guns, reloads and vehicles without a direction, the
 * shield alarm, what they pick up, the hit that muffles everything else, the beeps before they come back. While the bots
 * are in the background (g_h2_bots_hidden, h2_interp.c) player 1 has the only ears. The bots still make every sound a
 * body in the world makes, from where they stand, as a bot on another PC does.
 *
 * Leaving. B on Choose Profile and Quit in a match sign one local player out and stay for the others, and once player 1
 * was out B did nothing at all while a bot was in: the screen stayed there with the bots on it. When the others are all
 * bots, player 1 now leaves as a player alone does: Choose Profile goes back to the main menu and the bots go out with
 * them, a lobby closes and leads back to the list of games (the bots stay in for the next one), Quit leaves the match.
 *
 * Patch 70 of analysis/apply-gen-patches.py has the hooks: each runs right before or after one of the game's functions,
 * on the game's thread. Addresses are title update 1.5's; the retail ones and the names are halo2-decompiled's. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include "h2_layout.h"
#include "gen/recomp_types.h"

#define NONE        0xFFFFFFFFu
#define USERS       0x4F54F0u       /* the local players' table: +0xC + user * 4 = the user's player, NONE for nobody */
#define PLAYERS     0x4F54F4u       /* the players: data +0x44, PLAYER_SIZE each */
#define PLAYER_SIZE 0x21Cu
#define PLAYER_USER 0x28u           /* 16 bits: which local player it is, -1 for one on another PC */
#define SOUND       0x4F2C50u       /* the sound system: on +0x7A (8 bits), four ears from +0x88 */
#define EARS        0x88u
#define EAR_SIZE    0x48u
#define SLOTS       0x55D770u       /* the four controllers' profiles, SLOT_SIZE each: flags, SIGNED_IN */
#define SLOT_SIZE   0xC74u
#define SIGNED_IN   0x10u

extern volatile int g_h2_bots_hidden;           /* h2_interp.c: player 1 is a person, the other local players are bots */
int h2_server_on(void);                         /* h2_server.c */
int h2_bot_on_pad0(void);                       /* h2_bot.c, one for each pad */
int h2_bot_on_pad1(void);
int h2_bot_on_pad2(void);
int h2_bot_on_pad3(void);
void h2_bot_all_out(void);
#ifdef H2_BOT_LOBBY
int h2_bot_lobby_machines(void);                /* h2_bot_lobby.c: this PC's background copies in the lobby */
#else
static int h2_bot_lobby_machines(void) { return 0; }
#endif

/* a server makes no sound and shows nothing */
static int background(void) { return g_h2_bots_hidden && !h2_server_on(); }

/* ---- the bots taken out of the local players for the length of one function ----
 * The bots' own code looks its player up in the same table, on another thread: h2_local_player gives it the player that
 * belongs there while the table says nobody. s_seq is odd meanwhile. */
static volatile LONG s_seq;
static uint32_t s_user[4], s_users_at;
static int s_users_depth;

uint32_t h2_local_player(int user)
{
    for (;;) {
        LONG a = InterlockedCompareExchange(&s_seq, 0, 0);
        uint32_t g = MEM32(USERS), v = !g ? NONE : a & 1 ? s_user[user & 3] : MEM32(g + 0xC + (user & 3) * 4);
        if (InterlockedCompareExchange(&s_seq, 0, 0) == a) return v;
    }
}

void h2_bots_users_hide(void)
{
    uint32_t g;
    int u;
    if (s_users_depth++ || !background() || !(g = MEM32(USERS))) return;
    for (u = 0; u < 4; u++) s_user[u] = MEM32(g + 0xC + u * 4);
    s_users_at = g;
    InterlockedIncrement(&s_seq);
    for (u = 1; u < 4; u++) MEM32(g + 0xC + u * 4) = NONE;
}
void h2_bots_users_show(void)
{
    int u;
    if (--s_users_depth || !s_users_at) return;
    for (u = 1; u < 4; u++) MEM32(s_users_at + 0xC + u * 4) = s_user[u];
    s_users_at = 0;
    InterlockedIncrement(&s_seq);
}

/* the other direction: which local player a player is, in the bots' own records */
static uint32_t s_rec[4];
static uint16_t s_rec_user[4];
static int s_recs_depth;

void h2_bots_records_hide(void)
{
    uint32_t g, pool, data, p;
    int u;
    if (s_recs_depth++ || !background() || !(g = MEM32(USERS)) || !(pool = MEM32(PLAYERS)) || !(data = MEM32(pool + 0x44))) return;
    for (u = 1; u < 4; u++) {
        if ((p = MEM32(g + 0xC + u * 4)) == NONE || (p & 0xFFFFu) >= 16) continue;
        s_rec[u] = data + (p & 0xFFFFu) * PLAYER_SIZE + PLAYER_USER;
        s_rec_user[u] = MEM16(s_rec[u]);
        MEM16(s_rec[u]) = 0xFFFF;
    }
}
void h2_bots_records_show(void)
{
    int u;
    if (--s_recs_depth) return;
    for (u = 1; u < 4; u++)
        if (s_rec[u]) { MEM16(s_rec[u]) = s_rec_user[u]; s_rec[u] = 0; }
}

/* ---- what you hear ----
 * After sound_listeners_update (sub_00129F10), every frame: the bots' ears off. A sound goes to the nearest ear, so one near
 * a bot reached the speakers from anywhere on the map. The ear of a slot nobody plays on is off in the same way.
 *
 * The others run with the bots taken out:
 *   users    sub_001902E0  is this sound's body the listener's own (then it has no direction)?
 *            sub_0013BCCD  the HUD's tick: the shield alarm, the empty gun's warning
 *            sub_00249B20  the warnings for your flag and your base's bomb
 *   records  sub_001A79A0  what happened in the match, told to each local player: the beeps before a respawn, the announcer
 *            sub_000CF080, sub_001549D0, sub_000AA010  picking up a grenade, a power-up; and all of it as another PC's guest */
void h2_bots_ears(void)
{
    uint32_t s = MEM32(SOUND);
    int u;
    if (!s || !background()) return;
    for (u = 1; u < 4; u++) {
        uint32_t ear = s + EARS + u * EAR_SIZE;
        MEM32(ear) = NONE;              /* where in the level it is: nowhere */
        MEM16(ear + 4) = 0xFFFF;
        MEM8(ear + 6) = 0;
    }
}

/* picking up ammunition (sub_00104D30: weapon, item, unit, local player, rounds taken): the local player only says whether
 * the sound is played */
void h2_bots_ammo(void)
{
    uint32_t user = MEM32(g_esp + 0x10);
    if (user >= 1 && user <= 3 && background()) MEM32(g_esp + 0x10) = NONE;
}

/* a local player is hit (sub_00156840: local player, ...): a sound without a place, an effect on the whole mix, the pad's
 * rumble and the view's kick. A bot keeps the kick, which its aim feels as a person's does. The rest needs a player in the
 * table, and the sound needs the sound system on. */
static uint32_t s_quiet;
static int s_hit;
void h2_bots_hit(void)
{
    uint32_t user = MEM32(g_esp + 4), s = MEM32(SOUND);
    if (user < 1 || user > 3 || !background()) return;
    s_hit = 1;
    h2_bots_users_hide();
    if (s && MEM8(s + 0x7A) == 1) { MEM8(s + 0x7A) = 0; s_quiet = s + 0x7A; }
}
void h2_bots_hit_end(void)
{
    if (!s_hit) return;
    s_hit = 0;
    if (s_quiet) { MEM8(s_quiet) = 1; s_quiet = 0; }
    h2_bots_users_show();
}

/* ---- leaving ----
 * While player 1's B or Quit runs, the game's counts of the players leave the bots out, so that it does what it does for a
 * player alone. */
enum { STAY, FROM_PROFILES, FROM_LOBBY, FROM_MATCH };
static int s_leaving;

static int signed_in(int u) { return (MEM32(SLOTS + u * SLOT_SIZE) & SIGNED_IN) != 0; }
static int is_bot(int u) { return u == 1 ? h2_bot_on_pad1() : u == 2 ? h2_bot_on_pad2() : h2_bot_on_pad3(); }

/* how many bots are in beside player 1, on this PC's controllers; -1 when one of the others is a person: they stay, as in any
 * split screen, and the bots with them */
static int bots_beside_me(void)
{
    int u, n = 0;
    if (h2_server_on() || h2_bot_on_pad0()) return -1;
    for (u = 1; u < 4; u++) {
        if (!signed_in(u)) continue;
        if (!is_bot(u)) return -1;
        n++;
    }
    return n;
}

/* player_slot_sign_out (sub_00193B63), the slot in eax: what "Sign Me Out" ends in without Xbox Live */
static void sign_out(int u)
{
    recomp_func_t f = recomp_lookup(0x00193B63u);
    uint32_t a = g_eax, b = g_ebx, c = g_ecx, d = g_edx, si = g_esi, di = g_edi, sp = g_esp, bp = g_ebp, sbp = g_seh_ebp;
    if (!f) return;
    g_eax = (uint32_t)u;
    PUSH32(g_esp, 0x00193B63u);
    f();
    g_eax = a; g_ebx = b; g_ecx = c; g_edx = d; g_esi = si; g_edi = di; g_esp = sp; g_ebp = bp; g_seh_ebp = sbp;
}
static void bots_out(const char *where)
{
    int u, n = 0;
    for (u = 3; u >= 1; u--)
        if (signed_in(u)) { sign_out(u); n += !signed_in(u); }
    h2_bot_all_out();
    fprintf(stderr, "[BOT] %s: player 1 leaves, and %d bot(s) go too\n", where, n);
}

/* Right after the game's own counts, whose answer is in eax: the players signed in here (sub_0019270E, sub_00192737), this
 * PC's players in the party (sub_0019475B). Choose Profile counts them only once it acts on the B, not while a dialog is up:
 * that is when the bots go. In a match they have gone a moment before, and the party may still count them. */
void h2_bots_count(void)
{
    if (!s_leaving) return;
    g_eax = s_leaving == FROM_MATCH ? 1u : (uint32_t)signed_in(0);
    if (s_leaving == FROM_PROFILES) { s_leaving = STAY; bots_out("Choose Profile"); }
}
/* the PCs in the party, this one too (sub_00194722): not this PC's background copies of the game */
void h2_bots_machines(void)
{
    int n;
    if (!s_leaving) return;
    n = (int)g_eax - h2_bot_lobby_machines();
    g_eax = (uint32_t)(n > 1 ? n : 1);
}

/* a menu event (kind, controller, button) is player 1's B or Back */
static int is_back(uint32_t ev)
{
    return ev && MEM32(ev) == 5 && MEM32(ev + 4) == 0 && (MEM32(ev + 8) == 1 || MEM32(ev + 8) == 13);
}

void h2_bots_profile_event(void)        /* Choose Profile's events (sub_00258DB2: the event) */
{
    if (is_back(MEM32(g_esp + 4)) && bots_beside_me() > 0) s_leaving = FROM_PROFILES;
}
/* The lobby's (sub_00256E2C). This PC's bots stay in for the next game; the background copies of the game are ended a moment
 * later (h2_bot_lobby.c). */
void h2_bots_lobby_event(void)
{
    int n;
    if (is_back(MEM32(g_esp + 4)) && (n = bots_beside_me()) >= 0 && (n || h2_bot_lobby_machines())) s_leaving = FROM_LOBBY;
}
/* Quit in a match, after the "yes" (sub_0023967E: controller): the bots go first, so that the main menu finds one player in */
void h2_bots_quit(void)
{
    int n = MEM32(g_esp + 4) == 0 ? bots_beside_me() : -1;
    if (n < 0 || !(n || h2_bot_lobby_machines())) return;
    if (n) bots_out("Quit");
    s_leaving = FROM_MATCH;
}
void h2_bots_left(void) { s_leaving = STAY; }       /* after each of the three */
