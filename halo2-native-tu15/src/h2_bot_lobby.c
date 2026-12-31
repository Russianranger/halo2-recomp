/* h2_bot_lobby.c -- a full lobby of bots, and which team each one is on (Windows, 2026-12-29; Android, 2026-12-30).
 *
 * A console has four places, so one copy of the game holds player 1 and three bots. Halo 2 takes 16 players in a match, from
 * several consoles, so the other twelve bots are played by up to three hidden copies of the game that this one starts. Each
 * is a dedicated server that joins a game instead of hosting one (h2_server.c, [server] join=1), with four bots and a folder
 * of its own (bots\1 to bots\3, h2_layout.h): no window, sound or web page. A copy hears no other PC than this one until it
 * has joined (nvlink_only_from), so the game it takes from the System Link list is always this one's. It ends when player 1
 * leaves that lobby or match, when fewer bots are wanted, and when this game ends (h2_frame.c; Android: h2_copy_main below).
 *
 * Teams. In a team game the lobby puts everybody on red. The host picks a team for every bot here: even teams, all against
 * player 1, all with player 1, or each one by hand (the BOTS page of the menu: overlay.c; Android: SettingsMenu.java). A bot
 * asks for its team in the same field a person's own choice goes to, on the console it plays on (h2_server.c balance_teams
 * found it).
 *
 * Both sides are in this file: the game's, and a copy's few questions. What can change while a copy runs is in shared memory;
 * the rest is in the files the game writes to its folder before it starts it. Addresses are title update 1.5's. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "h2_layout.h"
#ifdef _WIN32
#include "settings.h"
#else
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#define FILE_ATTRIBUTE_REPARSE_POINT 0          /* not known there; none of these folders has a link in it */
extern char **environ;
#endif
#include "gen/recomp_types.h"
#include "h2_bot_lobby.h"

#define COPIES   H2_BOT_COPIES
#define PER_COPY 4                              /* a console's places */
#define BOTS     (H2_LOBBY_OWN + H2_LOBBY_EXTRA)

void nvlink_own_mac(uint8_t mac[6]);            /* toolkit nvnet_link.c */
void xbox_path_clean_stale_maps(void);          /* toolkit kernel_path.c */
void halo2_overlay_notice(const char *text, int ms);
const char *h2_bot_builtin_name(int i);         /* h2_bot.c */
void h2_bot_difficulty_text(int mask, char *out, size_t n);
extern volatile int g_h2_bot_difficulty;
int h2_bot_on_pad1(void);
int h2_bot_on_pad2(void);
int h2_bot_on_pad3(void);
extern volatile LONG g_h2_screen_id;            /* h2_diag.c */
#ifndef _WIN32
void halo2_install_root(char *buf, size_t n);   /* server_stubs.c */
#endif
void h2_own_team(uint32_t k, int team);         /* h2_server.c: the team player k of this console asks for */

const char *const h2_team_names[8] = { "Red", "Blue", "Yellow", "Green", "Purple", "Orange", "Brown", "Pink" };

/* ---- what the game and its copies share ---- */
typedef struct {
    volatile LONG ready;                        /* it is filled in */
    uint8_t host[8];                            /* the player's game's Ethernet address (6 bytes) */
    volatile LONG want[COPIES];                 /* the players each copy is to have, 0: it ends */
    volatile LONG team[H2_LOBBY_EXTRA];         /* -1: as the game has it */
    char name[H2_LOBBY_EXTRA][20];              /* the bots of the first copy, then the second's: its own player first */
} Share;
static Share *s_share;

#ifdef _WIN32
static Share *share_open(unsigned long game, int make)
{
    char nm[64];
    HANDLE m;
    snprintf(nm, sizeof nm, "Local\\H2BotLobby%lu", game);
    m = make ? CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(Share), nm)
             : OpenFileMappingA(FILE_MAP_READ, FALSE, nm);
    return m ? (Share *)MapViewOfFile(m, make ? FILE_MAP_WRITE : FILE_MAP_READ, 0, 0, sizeof(Share)) : NULL;
}
static Share *share_make(void) { return share_open(GetCurrentProcessId(), 1); }
static const Share *share_get(void)
{
    char v[24] = "";
    GetEnvironmentVariableA("H2_BOT_COPY_OF", v, sizeof v);
    return share_open(strtoul(v, NULL, 10), 0);
}
#else
/* a file without a name. It stays open in the copies: they get the number it is open under (H2_BOT_COPY_FD) */
static int s_share_fd = -1;
static Share *share_make(void)
{
    void *m;
    int fd = -1;
#ifdef __NR_memfd_create
    fd = (int)syscall(__NR_memfd_create, "h2-bot-lobby", 0u);
#endif
    if (fd < 0) {
        char p[MAX_PATH];
        const char *t = getenv("TMPDIR");
        snprintf(p, sizeof p, "%s/h2-bot-lobby-XXXXXX", t && *t ? t : "/tmp");
        if ((fd = mkstemp(p)) < 0) return NULL;
        unlink(p);
    }
    if (ftruncate(fd, sizeof(Share)) != 0 ||
        (m = mmap(NULL, sizeof(Share), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
        close(fd);
        return NULL;
    }
    s_share_fd = fd;
    return (Share *)m;
}
static const Share *share_get(void)
{
    const char *v = getenv("H2_BOT_COPY_FD");
    void *m = v && *v ? mmap(NULL, sizeof(Share), PROT_READ, MAP_SHARED, atoi(v), 0) : MAP_FAILED;
    return m == MAP_FAILED ? NULL : (const Share *)m;
}
#endif

/* a moment to count from, 0 being none. Not now | 1: that can be a millisecond ahead, and the time since then endless */
static DWORD since(DWORD now) { return now ? now : 1; }

/* ---- a copy's side ---- */
static const Share *copy_share(void)
{
    static const Share *sh;
    static DWORD tried;
    DWORD now = GetTickCount();
    if (!sh && h2_bot_copy() && (!tried || now - tried > 1000)) {
        tried = since(now);
        sh = share_get();
    }
    return sh && sh->ready ? sh : NULL;
}
int h2_copy_want(void)
{
    const Share *sh = copy_share();
    LONG n = sh ? sh->want[h2_bot_copy() - 1] : PER_COPY;
    return n < 0 ? 0 : n > PER_COPY ? PER_COPY : (int)n;
}
int h2_copy_team(const char *name)
{
    const Share *sh = copy_share();
    int i, at = (h2_bot_copy() - 1) * PER_COPY;
    for (i = at; sh && i < at + PER_COPY; i++)
        if (!_stricmp(sh->name[i], name)) return sh->team[i] >= 0 && sh->team[i] < 8 ? (int)sh->team[i] : -1;
    return -1;
}
const uint8_t *h2_copy_host(void)
{
    const Share *sh = copy_share();
    return sh ? sh->host : NULL;
}

/* ---- the choices: settings.ini [bots] ---- */
static char s_root[MAX_PATH];
static void ini_path(char *out, size_t n)       /* the Android app keeps its other settings in settings.txt (app_menu.c) */
{
#ifdef _WIN32
    halo2_settings_ini_path(out, n);
#else
    snprintf(out, n, "%s\\%s\\settings.ini", s_root, h2_data_name());
#endif
}
static SRWLOCK s_lock = SRWLOCK_INIT;           /* s_pick, s_name, s_view */
static volatile LONG s_extra, s_mode;           /* H2_TEAMS_... */
static volatile LONG s_again;                   /* the number was changed: a copy that would not start may try again */
static uint8_t s_pick[BOTS];                    /* by hand: this console's three, then the extra ones */
static char s_name[H2_LOBBY_EXTRA][20];

static void digits_load(const char *key, const char *def, uint8_t *out, int n, const char *ini)
{
    char v[32];
    int i;
    GetPrivateProfileStringA("bots", key, def, v, sizeof v, ini);
    for (i = 0; i < n; i++) out[i] = (uint8_t)((strlen(v) > (size_t)i && v[i] >= '0' && v[i] <= '7' ? v[i] : def[i]) - '0');
}
static void choices_load(void)
{
    char ini[MAX_PATH];
    int v;
    ini_path(ini, sizeof ini);
    v = (int)GetPrivateProfileIntA("bots", "extra", 0, ini);
    s_extra = v < 0 ? 0 : v > H2_LOBBY_EXTRA ? H2_LOBBY_EXTRA : v;
    v = (int)GetPrivateProfileIntA("bots", "teams", 0, ini);
    s_mode = v < 0 || v >= H2_TEAMS_MODES ? 0 : v;
    digits_load("own_teams", "101", s_pick, H2_LOBBY_OWN, ini);                 /* with player 1 on red: 8 against 8 */
    digits_load("extra_teams", "010101010101", s_pick + H2_LOBBY_OWN, H2_LOBBY_EXTRA, ini);
}
static void choices_save(void)
{
    char ini[MAX_PATH], v[BOTS + 1];
    int i;
    ini_path(ini, sizeof ini);
    if (!ini[0]) return;
    snprintf(v, sizeof v, "%d", (int)s_extra);
    WritePrivateProfileStringA("bots", "extra", v, ini);
    snprintf(v, sizeof v, "%d", (int)s_mode);
    WritePrivateProfileStringA("bots", "teams", v, ini);
    AcquireSRWLockShared(&s_lock);
    for (i = 0; i < BOTS; i++) v[i] = (char)('0' + s_pick[i]);
    ReleaseSRWLockShared(&s_lock);
    v[BOTS] = 0;
    WritePrivateProfileStringA("bots", "extra_teams", v + H2_LOBBY_OWN, ini);
    v[H2_LOBBY_OWN] = 0;
    WritePrivateProfileStringA("bots", "own_teams", v, ini);
}

int h2_lobby_extra(void) { return (int)s_extra; }
int h2_lobby_extra_add(int by)
{
    LONG n = s_extra + by;
    if (!s_share) return (int)s_extra;          /* the game has only just started: the choices are not read yet */
    n = n < 0 ? 0 : n > H2_LOBBY_EXTRA ? H2_LOBBY_EXTRA : n;
    InterlockedExchange(&s_again, 1);
    if (InterlockedExchange(&s_extra, n) != n) choices_save();
    return (int)n;
}
int h2_lobby_teams(void) { return (int)s_mode; }
void h2_lobby_teams_set(int mode)
{
    if (!s_share) return;
    InterlockedExchange(&s_mode, (mode % H2_TEAMS_MODES + H2_TEAMS_MODES) % H2_TEAMS_MODES);
    choices_save();
}

/* ---- the teams ----
 * n bots, in the order they are listed. mine: player 1's team; limit: how many teams the lobby's map and game type take;
 * people: how many of the other players (persons) are on each team. "Even" counts everybody, and with an odd number player 1's
 * side is the bigger one. The other side is red or blue. */
static void teams_plan(int mode, int limit, int mine, const int people[8], int n, const uint8_t *pick, int *team)
{
    int i, a, b, na, nb;
    if (limit < 1) limit = 1;
    if (limit > 8) limit = 8;
    a = mine < 0 ? 0 : mine % limit;
    b = limit < 2 ? a : a ? 0 : 1;
    na = people[a] + 1;
    nb = people[b];
    for (i = 0; i < n; i++) {
        if (mode == H2_TEAMS_BY_HAND) team[i] = pick[i] % limit;
        else if (mode == H2_TEAMS_WITH) team[i] = a;
        else if (mode == H2_TEAMS_AGAINST) team[i] = b;
        else if (na > nb) { team[i] = b; nb++; }
        else { team[i] = a; na++; }
    }
}

/* ---- the game thread ---- */
#define NONE       0xFFFFFFFFu
#define SESSION    0x535F34u                    /* the session, NULL for none: */
#define S_NETWORK  0x18u                        /*   0 this console, 1 System Link, 2 Xbox Live */
#define S_LEADER   0x50u                        /*   the console that sets the game up */
#define S_MEMBERS  0x54u                        /*   how many consoles, then each: MEMBER_SIZE, its address at +0xA */
#define S_PLAYERS  0x111Cu                      /*   which of the 16 players are there (bits), then each: PLAYER_SIZE */
#define S_MODE     0x4980u                      /*   1 the lobby, more in a match */
#define S_MOST     0x4994u                      /*   how many players it takes */
#define S_CAMPAIGN 0x4D08u                      /*   the campaign, NONE in multiplayer; then the map */
#define S_RULES    0x4DB0u                      /*   the game type: engine +0x44, flags +0x48 (1: teams) */
#define S_ME       0x72D8u                      /*   which console this one is */
#define S_STATE    0x741Cu                      /*   0 none, 3 in another console's, 5 hosting, 7 and 8 while the host changes */
#define MEMBER_SIZE 0x10Cu
#define PLAYER_SIZE 0x13Cu
#define P_MEMBER   0xCu                         /* a player: the console, the place on it, and as the host has it: */
#define P_PLACE    0x10u
#define P_NOW      0xA8u                        /*   the name (UTF-16), the team at +0x7C (8 bits, 0xFF none) */
#define USERS      0x4DA13Cu                    /* what this console's four players ask for: USER_SIZE, name and team as P_NOW's */
#define USER_SIZE  0xD0u
#define TEAM       0x7Cu
#define SIGNED_AS  0x51DB4Cu                    /* the names they signed in with, 0x40 apart */
#define MAPS       0x4ECC1Cu                    /* the menus' data: +0x17C the maps: count +0x10, list +0x14 */
#define MAP_SIZE   0xC64u                       /*   id, ..., teams by game type +0xC54 */

enum { AWAY, AT_LIST, IN_LOBBY, IN_MATCH };
typedef struct {
    int where;                                  /* on System Link's list, or hosting there */
    int split;                                  /* in a Split Screen lobby */
    int teams;                                  /* a team game is set up here: how many teams it takes, else 0 */
    int room;                                   /* extra bots there is room for */
    int joined;                                 /* the copies in the session (bits) */
    int in;                                     /* the bots that are there (bits): on this console, and the extra ones in the session */
    int me, team[BOTS];                         /* player 1's team and theirs, -1: none */
    char my_name[20], own_name[H2_LOBBY_OWN][20];
} View;
static View s_view;
static volatile LONG s_view_n;                  /* it has been taken so many times */

static void copy_mac(int n, uint8_t mac[6])     /* copy n's address (from 1): this game's, changed */
{
    memcpy(mac, s_share->host, 6);
    mac[3] ^= 0x5A;
    mac[4] ^= (uint8_t)(n * 0x3B);
    mac[5] ^= (uint8_t)n;
}
static int member_copy(uint32_t s, uint32_t m)  /* 1 to 3: that console of the session is this game's copy; 0: another PC */
{
    uint8_t mac[6];
    int n, i;
    if (m >= 16) return 0;
    for (n = 1; n <= COPIES; n++) {
        copy_mac(n, mac);
        for (i = 0; i < 6 && MEM8(s + S_MEMBERS + 4 + m * MEMBER_SIZE + 0xA + i) == mac[i]; i++) {}
        if (i == 6) return n;
    }
    return 0;
}
int h2_bot_lobby_machines(void)
{
    uint32_t s = MEM32(SESSION), m;
    int n = 0;
    if (!s_share || !s || !MEM32(s + S_STATE)) return 0;
    for (m = 0; m < MEM32(s + S_MEMBERS) && m < 16; m++) n += member_copy(s, m) != 0;
    return n;
}
static void name_at(uint32_t a, char out[20])
{
    int i;
    for (i = 0; i < 16; i++) {
        uint16_t c = MEM16(a + i * 2);
        if (!c) break;
        out[i] = c >= 32 && c < 127 ? (char)c : '?';
    }
    out[i] = 0;
}
/* how many teams the lobby's map takes with its game type, as the lobby's own team choice counts them */
static int team_limit(uint32_t s)
{
    uint32_t ui = MEM32(MAPS), t, n, at, k, type = MEM32(s + S_RULES + 0x44);
    if (!ui || !(t = MEM32(ui + 0x17C)) || type > 15) return 2;
    n = MEM32(t + 0x10);
    at = MEM32(t + 0x14);
    for (k = 0; at && k < n && k < 200; k++, at += MAP_SIZE)
        if (MEM32(at) == MEM32(s + S_CAMPAIGN + 4)) { int c = MEM8(at + 0xC54 + type); return c < 1 ? 1 : c > 8 ? 8 : c; }
    return 2;
}

void h2_bot_lobby_frame(void)
{
    static DWORD at;
    DWORD now = GetTickCount();
    uint32_t s, state, k;
    int people[8] = { 0 }, others = 0, here = 0, lobby = 0, leads = 0, extra, mode = (int)s_mode, i, u, n = 0;
    int who[BOTS], team[BOTS];
    uint8_t pick[BOTS], order[BOTS];
    char name[H2_LOBBY_EXTRA][20];
    View v;
    if (!s_share || now - at < 250) return;
    at = now;
    memset(&v, 0, sizeof v);
    v.me = -1;
    s = MEM32(SESSION);
    state = s ? MEM32(s + S_STATE) : 0;
    AcquireSRWLockShared(&s_lock);
    memcpy(pick, s_pick, sizeof pick);
    memcpy(name, s_name, sizeof name);
    ReleaseSRWLockShared(&s_lock);

    /* this console */
    name_at(MEM16(USERS) ? USERS : SIGNED_AS, v.my_name);
    for (u = 1; u <= H2_LOBBY_OWN; u++) {
        if (!(u == 1 ? h2_bot_on_pad1() : u == 2 ? h2_bot_on_pad2() : h2_bot_on_pad3())) continue;
        v.in |= 1 << (u - 1);
        name_at(MEM16(USERS + u * USER_SIZE) ? USERS + u * USER_SIZE : SIGNED_AS + u * 0x40u, v.own_name[u - 1]);
    }

    /* the session */
    if (state && MEM32(s + S_NETWORK) < 2 && MEM32(s + S_CAMPAIGN) == NONE) {
        lobby = MEM32(s + S_MODE) == 1;
        /* ours: by who sets it up, not by who hosts it. A player signed in to Xbox Live can have the game give the hosting to
         * another console as a match starts, and that could be a copy */
        leads = MEM32(s + S_LEADER) == MEM32(s + S_ME) && state != 4 && state >= 3 && state <= 8;
        if (leads && MEM32(s + S_NETWORK) == 1) v.where = lobby ? IN_LOBBY : IN_MATCH;
        if (leads && MEM32(s + S_NETWORK) == 0) v.split = lobby;
        for (k = 0; k < 16; k++) {
            uint32_t p = s + S_PLAYERS + 4 + k * PLAYER_SIZE;
            int t = MEM8(p + P_NOW + TEAM), c;
            char nm[20];
            if (!(MEM32(s + S_PLAYERS) >> k & 1)) continue;
            if (MEM32(p + P_MEMBER) == MEM32(s + S_ME)) {
                here++;
                if (MEM32(p + P_PLACE) == 0) v.me = t < 8 ? t : -1;
            } else if ((c = member_copy(s, MEM32(p + P_MEMBER))) != 0) {
                v.joined |= 1 << (c - 1);
                name_at(p + P_NOW, nm);
                for (i = (c - 1) * PER_COPY; i < c * PER_COPY; i++) if (!_stricmp(nm, name[i])) v.in |= 1 << (H2_LOBBY_OWN + i);
            } else {
                others++;
                if (t < 8) people[t]++;
            }
        }
        if (lobby && (MEM32(s + S_RULES + 0x48) & 1)) v.teams = team_limit(s);
    } else if (!state && g_h2_screen_id == 13)
        v.where = AT_LIST;
    k = s && state ? MEM32(s + S_MOST) : 16;
    v.room = (int)(k < 1 || k > 16 ? 16 : k) - here - others;
    if (v.room < 0) v.room = 0;

    /* the teams: this console's bots first, then the extra ones there is room for */
    extra = v.where >= IN_LOBBY && v.room < s_extra ? v.room : (int)s_extra;
    for (i = 0; i < BOTS; i++) {
        v.team[i] = -1;
        if (!(v.in >> i & 1) && (i < H2_LOBBY_OWN || i >= H2_LOBBY_OWN + extra)) continue;
        order[n] = pick[i];
        who[n++] = i;
    }
    teams_plan(mode, v.teams ? v.teams : 8, v.me, people, n, order, team);
    for (i = 0; i < n; i++) v.team[who[i]] = team[i];
    /* asked for. In somebody else's lobby not the even teams, which are for the one who sets the game up to make */
    if (v.teams && (leads || mode != H2_TEAMS_EVEN))
        for (u = 1; u <= H2_LOBBY_OWN; u++) {
            if (v.team[u - 1] >= 0 && MEM16(USERS + u * USER_SIZE)) h2_own_team((uint32_t)u, v.team[u - 1]);
        }
    for (i = 0; i < H2_LOBBY_EXTRA; i++) s_share->team[i] = v.teams ? v.team[H2_LOBBY_OWN + i] : -1;

    AcquireSRWLockExclusive(&s_lock);
    s_view = v;
    ReleaseSRWLockExclusive(&s_lock);
    InterlockedIncrement(&s_view_n);
}

/* ---- the menu's list ---- */
int h2_lobby_list(H2LobbyLine *l, int max, int *hosting, int *team_game)
{
    int i, n = 0, extra = (int)s_extra;
    View v;
    AcquireSRWLockShared(&s_lock);
    v = s_view;
    if (!s_view_n) { v.me = -1; for (i = 0; i < BOTS; i++) v.team[i] = -1; }
    *hosting = v.where >= IN_LOBBY;
    *team_game = v.teams;
    snprintf(l[n].name, sizeof l[n].name, "%s", v.my_name[0] ? v.my_name : "You");
    l[n].bot = -1; l[n].team = v.me; l[n++].here = 1;
    for (i = 0; i < H2_LOBBY_OWN && n < max; i++) {
        if (!(v.in >> i & 1)) continue;
        snprintf(l[n].name, sizeof l[n].name, "%s", v.own_name[i]);
        l[n].bot = i; l[n].team = v.team[i]; l[n++].here = 1;
    }
    for (i = 0; i < extra && n < max; i++) {
        snprintf(l[n].name, sizeof l[n].name, "%s", s_name[i]);
        l[n].bot = H2_LOBBY_OWN + i; l[n].team = v.team[l[n].bot]; l[n].here = !*hosting || (v.in >> l[n].bot & 1); n++;
    }
    ReleaseSRWLockShared(&s_lock);
    return n;
}
void h2_lobby_team_step(int bot, int dir)
{
    int i, limit;
    if (bot < 0 || bot >= BOTS || !s_share) return;
    AcquireSRWLockExclusive(&s_lock);
    if (s_mode != H2_TEAMS_BY_HAND) {           /* from the teams as they are */
        for (i = 0; i < BOTS; i++) if (s_view.team[i] >= 0) s_pick[i] = (uint8_t)s_view.team[i];
        InterlockedExchange(&s_mode, H2_TEAMS_BY_HAND);
    }
    limit = s_view.teams ? s_view.teams : 8;
    s_pick[bot] = (uint8_t)((s_pick[bot] % limit + (dir < 0 ? limit - 1 : 1)) % limit);
    if (s_view.team[bot] >= 0) s_view.team[bot] = s_pick[bot];          /* shown before the game thread's next look */
    ReleaseSRWLockExclusive(&s_lock);
    choices_save();
}

/* ---- the copies' folders ---- */
/* a bot's name as a server's profile takes it (h2_server.c name_clean): printable ASCII, 15 characters */
static void name_clean(const char *in, char out[20])
{
    int o = 0;
    while (*in == ' ' || *in == '\t') in++;
    for (; *in && *in != '\r' && *in != '\n' && o < 15; in++)
        if ((unsigned char)*in >= 32 && (unsigned char)*in < 127 && *in != '|' && *in != '"') out[o++] = *in;
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
}
/* the extra bots' names: data\bot_names.txt, then the built-in ones, but none of a profile this game has (the player's own,
 * and the bots' on its places) */
static void names_make(void)
{
    char used[64][20], got[H2_LOBBY_EXTRA][20], p[MAX_PATH], line[128], nm[20];
    int nu = 0, n = 0, i, k, from = 0;
    WIN32_FIND_DATAA fd;
    HANDLE h;
    FILE *f;
    snprintf(p, sizeof p, "%s\\%s\\UDATA\\4d530064\\*", s_root, h2_data_name());
    if ((h = FindFirstFileA(p, &fd)) != INVALID_HANDLE_VALUE) {
        do {
            uint16_t w[16];
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.' || nu >= 40) continue;
            snprintf(p, sizeof p, "%s\\%s\\UDATA\\4d530064\\%s\\profile", s_root, h2_data_name(), fd.cFileName);
            if (!(f = fopen(p, "rb"))) continue;
            if (!fseek(f, 8, SEEK_SET) && fread(w, 2, 16, f) == 16) {
                for (k = 0; k < 16 && w[k]; k++) used[nu][k] = w[k] < 128 ? (char)w[k] : '?';
                used[nu++][k] = 0;
            }
            fclose(f);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    snprintf(p, sizeof p, "%s\\%s\\bot_names.txt", s_root, h2_data_name());
    f = fopen(p, "r");
    while (n < H2_LOBBY_EXTRA) {
        if (f && !fgets(line, sizeof line, f)) { fclose(f); f = NULL; }
        if (!f) {
            const char *b = h2_bot_builtin_name(from++);
            if (b) snprintf(line, sizeof line, "%s", b);
            else snprintf(line, sizeof line, "Spartan-%d", 100 + from);
        }
        if (line[0] == '#') continue;
        name_clean(line, nm);
        for (i = 0; i < nu && _stricmp(used[i], nm); i++) {}
        if (!nm[0] || i < nu) continue;
        snprintf(got[n++], sizeof got[0], "%s", nm);
        snprintf(used[nu++], sizeof used[0], "%s", nm);
    }
    if (f) fclose(f);
    AcquireSRWLockExclusive(&s_lock);
    memcpy(s_name, got, sizeof s_name);
    memcpy(s_share->name, got, sizeof s_share->name);
    ReleaseSRWLockExclusive(&s_lock);
}

static void tree_delete(const char *dir)
{
    char p[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(p, sizeof p, "%s\\*", dir);
    if ((h = FindFirstFileA(p, &fd)) == INVALID_HANDLE_VALUE) return;
    do {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
        snprintf(p, sizeof p, "%s\\%s", dir, fd.cFileName);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) tree_delete(p);
        else DeleteFileA(p);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    RemoveDirectoryA(dir);
}
/* The game makes its disk cache for one console: with another console identity it calls the disc dirty and stops. A copy has
 * the identity of the player's game, so its cache is made again when that has changed. */
static void copy_identity(const char *dir)
{
    char p[MAX_PATH], now[120] = "none", was[120] = "";
    const char *e = getenv("RECOMP_XBOX_EEPROM"), *k = getenv("RECOMP_XBOX_HDKEY");
    WIN32_FILE_ATTRIBUTE_DATA a;
    FILE *f;
    if (!k || !*k) k = getenv("RECOMP_XBOX_EEPROM_KEY_FILE");       /* Android: the drive's key comes out of the EEPROM */
    if (e && *e && k && *k && GetFileAttributesExA(e, GetFileExInfoStandard, &a))
        snprintf(now, sizeof now, "a console's, %08lX%08lX", (unsigned long)a.ftLastWriteTime.dwHighDateTime,
                 (unsigned long)a.ftLastWriteTime.dwLowDateTime);
    snprintf(p, sizeof p, "%s\\identity.txt", dir);
    if ((f = fopen(p, "r")) != NULL) {
        if (!fgets(was, sizeof was, f)) was[0] = 0;
        fclose(f);
    }
    if (!strcmp(now, was)) return;
    snprintf(p, sizeof p, "%s\\Cache", dir);
    tree_delete(p);
    snprintf(p, sizeof p, "%s\\DiskConfig.bin", dir);
    DeleteFileA(p);
    snprintf(p, sizeof p, "%s\\identity.txt", dir);
    if ((f = fopen(p, "w")) != NULL) { fputs(now, f); fclose(f); }
}
/* what the bots here have learned, for a copy that has nothing yet; from then on it learns by itself */
static void copy_memory(const char *dir)
{
    char from[MAX_PATH], to[MAX_PATH], p[MAX_PATH], q[MAX_PATH];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(to, sizeof to, "%s\\bot_memory", dir);
    if (!CreateDirectoryA(to, NULL)) return;    /* it has */
    snprintf(from, sizeof from, "%s\\%s\\bot_memory", s_root, h2_data_name());
    snprintf(p, sizeof p, "%s\\*", from);
    if ((h = FindFirstFileA(p, &fd)) == INVALID_HANDLE_VALUE) return;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !strncmp(fd.cFileName, "_floor_", 7)) continue;      /* the scanned floors: all read the player's own */
        snprintf(p, sizeof p, "%s\\%s", from, fd.cFileName);
        snprintf(q, sizeof q, "%s\\%s", to, fd.cFileName);
        CopyFileA(p, q, TRUE);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}
/* the bots' difficulty goes to the copies through the file the programs on one PC share it in (h2_bot.c): the one the player
 * has set up, else bots\difficulty.txt */
static void difficulty_tell(void)
{
    static int was = -1;
    char p[MAX_PATH], v[64];
    int d = g_h2_bot_difficulty;
    FILE *f;
    if (d == was || getenv("H2_BOT_DIFFICULTY_FILE")) return;
    snprintf(p, sizeof p, "%s\\bots\\difficulty.txt", s_root);
    if ((f = fopen(p, "w")) == NULL) return;
    h2_bot_difficulty_text(d, v, sizeof v);
    fprintf(f, "%s\n", v);
    fclose(f);
    was = d;
}
static int copy_files(int n, const char *dir)
{
    char p[MAX_PATH], peers[1024] = "", diff[64];
    char (*nm)[20] = s_share->name + (n - 1) * PER_COPY;
    int i;
    FILE *f;
    /* System Link as the player's game has it now */
#ifdef _WIN32
    ini_path(p, sizeof p);
    GetPrivateProfileStringA("network", "peers", "", peers, sizeof peers, p);
#else
    snprintf(p, sizeof p, "%s\\%s\\server_address.txt", s_root, h2_data_name());         /* app_menu.c */
    if ((f = fopen(p, "r")) != NULL) {
        if (!fgets(peers, sizeof peers, f)) peers[0] = 0;
        peers[strcspn(peers, "\r\n")] = 0;
        fclose(f);
    }
#endif
    snprintf(p, sizeof p, "%s\\server.ini", dir);
    if ((f = fopen(p, "w")) == NULL) return 0;
    h2_bot_difficulty_text(g_h2_bot_difficulty, diff, sizeof diff);
    fprintf(f, "; Halo 2 Recomp dedicated server settings\n"       /* h2_server.c SRV_INI_MARK: it leaves the file as it is */
               "; The game writes this file every time it starts this copy of itself for extra bots (the menu's Bots page).\n"
               "[server]\nenabled=1\nheadless=1\njoin=1\nbots=4\nvote=0\nbot_difficulty=%s\n"
               "name=%s\nbot1=%s\nbot2=%s\nbot3=%s\n", diff, nm[0], nm[1], nm[2], nm[3]);
#ifndef _WIN32
    fprintf(f, "peers=%s\n", peers);
#endif
    fprintf(f, "[web]\nenabled=0\n");
    if (fclose(f)) return 0;
#ifdef _WIN32
    snprintf(p, sizeof p, "%s\\settings.ini", dir);
    if ((f = fopen(p, "w")) == NULL) return 0;
    {
        const char *lan = getenv("RECOMP_XBOX_TITLE_LAN_KEY");
        fprintf(f, "[network]\nsyslink_consoles=%d\nxlinkkai=%d\npublic_server=0\npeers=%s\n", lan && *lan == '1',
                halo2_settings_get()->xlinkkai != 0, peers);
    }
    if (fclose(f)) return 0;
#endif
    /* every bot knows the others by name, or it takes them for people (h2_bot.c botset_load) */
    snprintf(p, sizeof p, "%s\\bot_names.txt", dir);
    if ((f = fopen(p, "w")) == NULL) return 0;
    for (i = 0; i < H2_LOBBY_EXTRA; i++) fprintf(f, "%s\n", s_share->name[i]);
    AcquireSRWLockShared(&s_lock);
    for (i = 0; i < H2_LOBBY_OWN; i++) if (s_view.in >> i & 1) fprintf(f, "%s\n", s_view.own_name[i]);
    ReleaseSRWLockShared(&s_lock);
    fclose(f);
    return 1;
}

/* ---- starting and ending the copies (their own thread) ---- */
#ifdef _WIN32
typedef HANDLE Proc;
#define FOR_COPY "H2_COPY_"                     /* a player build takes no RECOMP_ switch from outside: h2_release.c turns these into them */
#else
typedef pid_t Proc;
#define FOR_COPY "RECOMP_"
#endif
typedef struct {
    Proc p;                                     /* 0: none. Windows: its first process (h2_frame.c), which ends last */
    DWORD started, ended, idle;                 /* idle: since when nothing is wanted of it */
    int joined, fails;
} Copy;
static Copy s_copy[COPIES];

/* what copy n needs to know, as "NAME=value" each: how many */
enum { MINE = 13 };
static char s_mine[MINE][MAX_PATH + 64];
static int copy_vars(int n)
{
    const char *lan = getenv("RECOMP_XBOX_TITLE_LAN_KEY"), *v;
    uint8_t mac[6];
    int m = 0;
    copy_mac(n, mac);
    snprintf(s_mine[m++], sizeof s_mine[0], "H2_BOT_COPY=%d", n);
    snprintf(s_mine[m++], sizeof s_mine[0], "H2_BOT_COPY_OF=%lu", (unsigned long)GetCurrentProcessId());
    snprintf(s_mine[m++], sizeof s_mine[0], FOR_COPY "XBOX_MAC=%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    if ((v = getenv("RECOMP_XBOX_EEPROM")) != NULL && *v) snprintf(s_mine[m++], sizeof s_mine[0], FOR_COPY "XBOX_EEPROM=%s", v);
    if ((v = getenv("RECOMP_XBOX_EEPROM_KEY_FILE")) != NULL && *v) snprintf(s_mine[m++], sizeof s_mine[0], FOR_COPY "XBOX_EEPROM_KEY_FILE=%s", v);
    if ((v = getenv("RECOMP_XBOX_HDKEY")) != NULL && *v) snprintf(s_mine[m++], sizeof s_mine[0], FOR_COPY "XBOX_HDKEY=%s", v);
    if ((v = getenv(lan && *lan == '1' ? "RECOMP_XBOX_TITLE_KEYS" : "RECOMP_XBOX_LAN_KEY")) != NULL && *v)
        snprintf(s_mine[m++], sizeof s_mine[0], FOR_COPY "XBOX_LAN_KEY=%s", v);         /* its first 16 bytes */
    if (!getenv("H2_BOT_DIFFICULTY_FILE")) snprintf(s_mine[m++], sizeof s_mine[0], "H2_BOT_DIFFICULTY_FILE=%s\\bots\\difficulty.txt", s_root);
#ifdef _WIN32
    snprintf(s_mine[m++], sizeof s_mine[0], "H2_SERVER_MODE=1");
#else
    snprintf(s_mine[m++], sizeof s_mine[0], "H2_BOT_COPY_FD=%d", s_share_fd);
    snprintf(s_mine[m++], sizeof s_mine[0], "H2_DIR=%s", getenv("H2_DIR") ? getenv("H2_DIR") : ".");
    if ((v = getenv("RECOMP_EXT_VMA")) != NULL) snprintf(s_mine[m++], sizeof s_mine[0], "RECOMP_EXT_VMA=%s", v);       /* app_android.c */
    if ((v = getenv("RECOMP_NET_KAI")) != NULL) snprintf(s_mine[m++], sizeof s_mine[0], "RECOMP_NET_KAI=%s", v);       /* env.txt */
#endif
    return m;
}

/* what is missing for one more copy: memory, and room for the maps it keeps in the temporary folder while it runs. One that
 * was only just started has not taken its share yet */
static int copies_fresh(DWORD now, DWORD ms)
{
    int i, n = 0;
    for (i = 0; i < COPIES; i++) n += s_copy[i].p && now - s_copy[i].started < ms;
    return n;
}

#ifdef _WIN32
static const char *copy_no_room(DWORD now)
{
    MEMORYSTATUSEX m;
    ULARGE_INTEGER left;
    char t[MAX_PATH];
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m) && m.ullAvailPhys < (1000ull << 20) * (1 + copies_fresh(now, 60000)))
        return "Not enough free memory for more extra bots (1 GB for every four)";
    if (GetTempPathA(sizeof t, t) && GetDiskFreeSpaceExA(t, &left, NULL, NULL) &&
        left.QuadPart < (2000ull << 20) * (1 + copies_fresh(now, 15000)))
        return "Not enough free disk space for more extra bots (2 GB for every four, for as long as they play)";
    return NULL;
}
static int env_order(const void *a, const void *b) { return _wcsicmp(*(wchar_t *const *)a, *(wchar_t *const *)b); }
/* the environment of a copy: this one's without what the game set up for itself, and its own m values. In wide characters: a
 * user name in the path of the temporary folder does not always fit the others */
static wchar_t *copy_env(int m)
{
    static wchar_t wide[MINE][MAX_PATH + 64];
    wchar_t *env = GetEnvironmentStringsW(), *p, *out = NULL, **list = NULL;
    int k = 0, i;
    size_t size = 1, o = 0;
    if (!env) return NULL;
    for (p = env; *p; p += wcslen(p) + 1) k++;
    list = (wchar_t **)malloc((size_t)(k + MINE) * sizeof *list);
    if (!list) { FreeEnvironmentStringsW(env); return NULL; }
    k = 0;
    for (p = env; *p; p += wcslen(p) + 1)
        if (_wcsnicmp(p, L"RECOMP", 6) && (_wcsnicmp(p, L"H2_", 3) || !_wcsnicmp(p, L"H2_BOT_DIFFICULTY_FILE=", 23))) list[k++] = p;
    for (i = 0; i < m; i++)
        if (MultiByteToWideChar(CP_ACP, 0, s_mine[i], -1, wide[i], MAX_PATH + 64)) list[k++] = wide[i];
    qsort(list, (size_t)k, sizeof *list, env_order);
    for (i = 0; i < k; i++) size += wcslen(list[i]) + 1;
    if ((out = (wchar_t *)malloc(size * sizeof *out)) != NULL) {
        for (i = 0; i < k; i++) { size_t l = wcslen(list[i]) + 1; memcpy(out + o, list[i], l * sizeof *out); o += l; }
        out[o] = 0;
    }
    SecureZeroMemory(wide, sizeof wide);
    free(list);
    FreeEnvironmentStringsW(env);
    return out;
}
static Proc proc_start(int n, const char *dir, unsigned long *id)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 16];
    wchar_t *env = GetModuleFileNameA(NULL, exe, sizeof exe) ? copy_env(copy_vars(n)) : NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD flags = CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_UNICODE_ENVIRONMENT;
    BOOL ok;
    (void)dir;
    if (!env) return NULL;
    snprintf(cmd, sizeof cmd, "\"%s\" -server", exe);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    /* out of the window's job: that one ends when the last process in it has (h2_frame.c) */
    ok = CreateProcessA(exe, cmd, NULL, NULL, FALSE, flags | CREATE_BREAKAWAY_FROM_JOB, env, s_root, &si, &pi);
    if (!ok) ok = CreateProcessA(exe, cmd, NULL, NULL, FALSE, flags, env, s_root, &si, &pi);
    free(env);
    if (!ok) { fprintf(stderr, "[BOTS] copy %d: could not be started (error %lu)\n", n, (unsigned long)GetLastError()); return NULL; }
    CloseHandle(pi.hThread);
    *id = (unsigned long)pi.dwProcessId;
    return pi.hProcess;
}
/* at once: the game process goes with the first one, whose job it is in */
static void proc_kill(Proc p)
{
    TerminateProcess(p, 0);
    WaitForSingleObject(p, 3000);
}
static int proc_ended(Proc p, unsigned long *code)
{
    DWORD v = 0;
    if (WaitForSingleObject(p, 0) != WAIT_OBJECT_0) return 0;
    GetExitCodeProcess(p, &v);
    CloseHandle(p);
    *code = v;
    return 1;
}
#else
static const char *copy_no_room(DWORD now)
{
    const char *t = getenv("TMPDIR");
    unsigned long long left = 0;
    struct statvfs d;
    char line[128];
    FILE *f = fopen("/proc/meminfo", "r");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %llu", &left) == 1) break;
    if (f) fclose(f);
    if (left && left / 1024 < 700 + 400u * (unsigned)copies_fresh(now, 60000)) return "Not enough free memory for more extra bots: close other apps";
    if (statvfs(t && *t ? t : "/tmp", &d) == 0 &&
        (unsigned long long)d.f_bavail * d.f_frsize >> 20 < 1000u * (1 + (unsigned)copies_fresh(now, 60000)))
        return "Not enough free storage for more extra bots (1 GB for every four, for as long as they play)";
    return NULL;
}
/* Run a program in a process of its own, with these three files as its input, output and errors.
 * vfork, because a fork of the whole app makes the game stutter; and by hand, not with posix_spawn. Android's puts back every
 * signal the game catches in the new process, before the program is there. Until then that process shares the game's memory, and
 * an app's runtime keeps the handlers in just that memory (ART's libsigchain answers sigaction): the game lost its own, and the
 * next access to an emulated register ended it (AYN Thor, 2026-12-30, the first frame from the first copy). The system does the
 * same by itself once the program starts, so here the new process takes its files and starts it, and touches nothing else. */
static __attribute__((noinline)) pid_t run_program(const char *prog, char **argv, char **env, int in, int out, int *why)
{
    sigset_t all, old;
    volatile int err = 0;
    pid_t p;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);   /* none of the game's handlers may run over there: bot_copy.c takes them back */
    p = vfork();
    if (p == 0) {
        if (dup2(in, 0) == 0 && dup2(out, 1) == 1 && dup2(out, 2) == 2) execve(prog, argv, env);
        err = errno;
        _exit(127);
    }
    if (p < 0) err = errno;
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    if (p > 0 && err) {                         /* it never became the program */
        int st;
        while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
        p = -1;
    }
    *why = err;
    return p;
}
static int above_errors(int fd)                 /* a file under a number past those three, closed when the program starts */
{
    int n = fd < 0 ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (fd >= 0) close(fd);
    return n;
}

/* The app's game is a library (libmain.so), and a copy of it runs in a process of its own: a small program beside the library
 * (android/bot_copy.c) loads it again and calls h2_copy_main. No Java side, window or sound: about 150 MB of memory. */
static Proc proc_start(int n, const char *dir, unsigned long *id)
{
    static char prog[MAX_PATH], lib[MAX_PATH + 32], log[MAX_PATH], name[24];
    char *argv[] = { name, NULL }, **env, *sl;
    int m = copy_vars(n), k, i, in, out, why = 0;
    pid_t p = -1;
    Dl_info me;
    if (!dladdr((void *)&h2_bot_lobby_start, &me) || !me.dli_fname || !strchr(me.dli_fname, '/')) {
        fprintf(stderr, "[BOTS] copy %d: the game's library was not found\n", n);
        return 0;
    }
    snprintf(name, sizeof name, "halo2-bots-%d", n);
    snprintf(lib, sizeof lib, "H2_BOT_COPY_LIB=%s", me.dli_fname);
    snprintf(prog, sizeof prog, "%s", me.dli_fname);
    if ((sl = strrchr(prog, '/')) != NULL) snprintf(sl + 1, sizeof prog - (size_t)(sl + 1 - prog), "libh2copy.so");
    snprintf(log, sizeof log, "%s\\logs\\start.txt", dir);                               /* what it says before its log is open */
    for (sl = log; *sl; sl++) if (*sl == '\\') *sl = '/';
    for (k = 0; environ[k]; k++) {}
    if (!(env = (char **)malloc((size_t)(k + MINE + 2) * sizeof *env))) return 0;
    for (i = k = 0; environ[i]; i++)            /* as copy_env above */
        if (strncmp(environ[i], "RECOMP", 6) && (strncmp(environ[i], "H2_", 3) || !strncmp(environ[i], "H2_BOT_DIFFICULTY_FILE=", 23)))
            env[k++] = environ[i];
    for (i = 0; i < m; i++) env[k++] = s_mine[i];
    env[k++] = lib;
    env[k] = NULL;
    in = above_errors(open("/dev/null", O_RDONLY | O_CLOEXEC));
    out = above_errors(open(log, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
    if (in < 0 || out < 0) why = errno;
    else p = run_program(prog, argv, env, in, out, &why);
    if (in >= 0) close(in);
    if (out >= 0) close(out);
    free(env);
    if (p <= 0) { fprintf(stderr, "[BOTS] copy %d: %s could not be started (%s)\n", n, prog, strerror(why)); return 0; }
    *id = (unsigned long)p;
    return p;
}
static void proc_kill(Proc p)
{
    int i;
    kill(p, SIGKILL);
    for (i = 0; i < 150; i++) {                 /* left for proc_ended to collect */
        siginfo_t si;
        memset(&si, 0, sizeof si);
        if (waitid(P_PID, (id_t)p, &si, WEXITED | WNOWAIT | WNOHANG) != 0 || si.si_pid) break;
        Sleep(20);
    }
}
static int proc_ended(Proc p, unsigned long *code)
{
    int st = 0;
    pid_t r = waitpid(p, &st, WNOHANG);
    if (!r || (r < 0 && errno == EINTR)) return 0;
    *code = r < 0 ? 0 : WIFSIGNALED(st) ? 128u + (unsigned)WTERMSIG(st) : (unsigned)WEXITSTATUS(st);
    return 1;
}
#endif

static int copy_start(int n, DWORD now)         /* from 1 */
{
    char dir[MAX_PATH], p[MAX_PATH];
    const char *why = copy_no_room(now);
    unsigned long id = 0;
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (why) {
        int i;
        for (i = 0; i < COPIES; i++) if (!s_copy[i].p) s_copy[i].fails = 3;
        halo2_overlay_notice(why, 8000);
        return 0;
    }
    snprintf(p, sizeof p, "%s\\bots", s_root);
    CreateDirectoryA(p, NULL);
    snprintf(dir, sizeof dir, "%s\\%d", p, n);
    CreateDirectoryA(dir, NULL);
    snprintf(p, sizeof p, "%s\\logs", dir);
    CreateDirectoryA(p, NULL);
    snprintf(p, sizeof p, "%s\\logs\\server.log", dir);           /* a server writes on and on in it */
    if (GetFileAttributesExA(p, GetFileExInfoStandard, &a) && a.nFileSizeLow > 1u << 20) DeleteFileA(p);
    copy_identity(dir);
    copy_memory(dir);
    difficulty_tell();
    if (!copy_files(n, dir)) { fprintf(stderr, "[BOTS] copy %d: could not write its files in %s\n", n, dir); return 0; }
    s_copy[n - 1].p = proc_start(n, dir, &id);
    SecureZeroMemory(s_mine, sizeof s_mine);
    if (!s_copy[n - 1].p) return 0;
    fprintf(stderr, "[BOTS] copy %d started (process %lu): %s, %s, %s, %s; its log is in %s\\logs\n", n, id,
            s_share->name[(n - 1) * PER_COPY], s_share->name[(n - 1) * PER_COPY + 1], s_share->name[(n - 1) * PER_COPY + 2],
            s_share->name[(n - 1) * PER_COPY + 3], dir);
    return 1;
}
static void copy_end(int n, const char *why)
{
    fprintf(stderr, "[BOTS] copy %d ended: %s\n", n, why);
    proc_kill(s_copy[n - 1].p);
}

static void copies_run(DWORD now)
{
    static int hosting, said, all_in;
    static DWORD asked, away, last, clean, lobby;
    View v;
    int extra = (int)s_extra, n, k, host, all, running = 0;
    AcquireSRWLockShared(&s_lock);
    v = s_view;
    ReleaseSRWLockShared(&s_lock);
    host = v.where >= IN_LOBBY;
    if (v.where) asked = since(now);
    if (InterlockedExchange(&s_again, 0)) { said = 0; for (n = 0; n < COPIES; n++) s_copy[n].fails = 0; }

    /* left a lobby or a match (not only between the two): the copies that were in it have lost their host */
    if (host) { hosting = 1; away = 0; }
    else if (hosting) {
        if (!away) away = since(now);
        if (now - away > 2500) {
            hosting = all_in = said = 0;
            for (n = 1; n <= COPIES; n++) if (s_copy[n - 1].p && s_copy[n - 1].joined) copy_end(n, "player 1 has left the game it was in");
        }
    }
    if (v.where == IN_LOBBY) { if (!lobby) lobby = since(now); } else lobby = 0;

    /* how many each is to have. Away from System Link they stay for 20 seconds */
    all = !asked || now - asked > 20000 ? 0 : host && v.room < extra ? v.room : extra;
    if (!all) { said = 0; for (n = 0; n < COPIES; n++) s_copy[n].fails = 0; }
    for (n = 1; n <= COPIES; n++) {
        Copy *c = &s_copy[n - 1];
        unsigned long code = 0;
        k = all - (n - 1) * PER_COPY;
        k = k < 0 ? 0 : k > PER_COPY ? PER_COPY : k;
        s_share->want[n - 1] = k;
        if (host && (v.joined >> (n - 1) & 1)) { c->joined = 1; c->fails = 0; }
        if (c->p && !k) {
            if (!c->idle) c->idle = since(now);
            /* in the lobby it leaves by itself (h2_server.c); a match it plays to the end */
            if (!c->joined || !hosting || (lobby && now - lobby > 25000 && now - c->idle > 25000)) copy_end(n, "not wanted any more");
        } else c->idle = 0;
        if (c->p && k && !c->joined && lobby && now - lobby > 120000 && now - c->started > 300000) {
            c->fails++;
            copy_end(n, "it did not come into the lobby");
        }
        if (c->p && proc_ended(c->p, &code)) {
            c->p = 0;
            c->ended = since(now);
            clean = since(now);
            if (k && !c->joined && now - c->started < 60000) c->fails++;       /* it did not get far */
            fprintf(stderr, "[BOTS] copy %d is gone (code %lu)\n", n, code);
        }
        running += c->p != 0;
    }
    if (clean && now - clean > 3000) { clean = 0; xbox_path_clean_stale_maps(); }

    /* one at a time: a start keeps the disk and a processor core busy */
    if (all && (v.where == AT_LIST || v.where == IN_LOBBY) && now - last > 4000)
        for (n = 1; n <= COPIES; n++) {
            Copy *c = &s_copy[n - 1];
            if (c->p || !s_share->want[n - 1] || c->fails >= 3 || (c->ended && now - c->ended < 3000)) continue;
            if (!running) names_make();
            last = now;
            c->joined = 0;
            if (!copy_start(n, now)) { c->fails = 3; break; }
            c->started = now;
            if (!said) {
                char t[120];
                said = 1;
                snprintf(t, sizeof t, all == 1 ? "An extra bot is on its way (about a minute)" : "%d extra bots are on their way (about a minute)", all);
                halo2_overlay_notice(t, 6000);
            }
            break;
        }
    for (n = 0, k = 0; n < COPIES; n++) k += s_copy[n].fails == 3 && s_share->want[n];
    if (k) {
        for (n = 0; n < COPIES; n++) if (s_copy[n].fails == 3) s_copy[n].fails = 4;       /* said once */
        fprintf(stderr, "[BOTS] %d cop(ies) given up; change the number of extra bots to try again\n", k);
        if (!copy_no_room(now))
#ifdef _WIN32
            halo2_overlay_notice("Some extra bots could not join: the logs are in the bots folder", 8000);
#else
            halo2_overlay_notice("Some extra bots could not join: Report a problem, on the menu's Game page, collects their logs", 8000);
#endif
    }
    if (v.where == IN_LOBBY && all) {
        for (n = 0, k = 0; n < H2_LOBBY_EXTRA; n++) k += v.in >> (H2_LOBBY_OWN + n) & 1;
        if (k >= all && !all_in) { all_in = 1; halo2_overlay_notice("The extra bots are all here", 4000); }
        else if (k < all) all_in = 0;
    }
    if (running) difficulty_tell();
    {   /* a Split Screen lobby is on this console alone */
        static int told;
        if (v.split && extra && !told) { told = 1; halo2_overlay_notice("Extra bots join System Link games: Split Screen has 4 places", 6000); }
        else if (!v.split) told = 0;
    }
}

static SRWLOCK s_run = SRWLOCK_INIT;            /* held while copies are started and ended */
static DWORD WINAPI lobby_thread(void *arg)
{
    (void)arg;
    for (;;) {
        Sleep(200);
        if (!s_view_n) continue;
        AcquireSRWLockExclusive(&s_run);
        copies_run(GetTickCount());
        ReleaseSRWLockExclusive(&s_run);
    }
}

void h2_bot_lobby_start(void)
{
    static const uint8_t none[6];
    Share *sh;
    HANDLE t;
    if (h2_server_mode() || h2_bot_copy() || s_share || !(sh = share_make())) return;
    halo2_install_root(s_root, sizeof s_root);
    choices_load();
    nvlink_own_mac(sh->host);
    s_share = sh;
    names_make();
    InterlockedExchange(&sh->ready, 1);
    fprintf(stderr, "[BOTS] %ld extra bot(s) asked for, teams %ld\n", (long)s_extra, (long)s_mode);
    if (!memcmp(sh->host, none, 6)) return;     /* no network (the offline launcher): this console's bots have teams all the same */
    if ((t = CreateThread(NULL, 0, lobby_thread, NULL, 0, NULL)) != NULL) CloseHandle(t);
}

#ifndef _WIN32
/* the game ends by itself (android/app_android.c): the copies first, and the maps they kept */
void h2_bot_lobby_quit(void)
{
    unsigned long code;
    int n, some = 0;
    if (!s_share) return;
    AcquireSRWLockExclusive(&s_run);            /* and kept: none is started any more */
    for (n = 1; n <= COPIES; n++) {
        if (!s_copy[n - 1].p) continue;
        copy_end(n, "the game is ending");
        proc_ended(s_copy[n - 1].p, &code);
        some = 1;
    }
    if (some) xbox_path_clean_stale_maps();
}

/* A copy's first function in this library, called by android/bot_copy.c in the new process: the game on a thread with the
 * same stack as the app's, below the player's game in priority, for as long as that one runs. */
int h2_game_main(int argc, char **argv);        /* linux-server/server_main.c */
static void *copy_game(void *arg)
{
    static char *argv[] = { "halo2-bots", NULL };
    (void)arg;
    _exit(h2_game_main(1, argv));
    return NULL;
}
int h2_copy_main(void)
{
    void xbox_PathQuitCleanup(void);            /* toolkit kernel_path.c */
    const char *of = getenv("H2_BOT_COPY_OF");
    pthread_attr_t a;
    pthread_t t;
    if (!h2_bot_copy() || !of || getppid() != (pid_t)atoi(of)) return 1;
    setpriority(PRIO_PROCESS, 0, 10);           /* this thread, and so every one it starts */
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 64u << 20);
    if (pthread_create(&t, &a, copy_game, NULL)) return 1;
    while (getppid() == (pid_t)atoi(of)) sleep(1);      /* the system ends it with its parent (bot_copy.c): in case it has not */
    xbox_PathQuitCleanup();
    _exit(0);
}
#endif
