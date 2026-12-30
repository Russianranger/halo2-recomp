/* h2_bot_lobby.h -- the extra bots and everybody's teams (h2_bot_lobby.c; Windows and Android). After h2_layout.h. */
#ifndef H2_BOT_LOBBY_H
#define H2_BOT_LOBBY_H

#include <stdint.h>

#define H2_LOBBY_OWN   3        /* bots beside player 1 on this console's own places (Y on Choose Profile) */
#define H2_LOBBY_EXTRA 12       /* and those the hidden copies play, four each: with player 1 that is Halo 2's 16 */

/* how the bots are put on teams */
enum { H2_TEAMS_EVEN, H2_TEAMS_AGAINST, H2_TEAMS_WITH, H2_TEAMS_BY_HAND, H2_TEAMS_MODES };

/* ---- the player's game ---- */
void h2_bot_lobby_start(void);                  /* main.c, server_main.c, once the network is up */
void h2_bot_lobby_quit(void);                   /* Android, as the game ends (on Windows the copies see to it themselves) */
void h2_bot_lobby_frame(void);                  /* the game thread, every frame (h2_server.c h2_server_frame) */
int  h2_bot_lobby_machines(void);               /* the game thread: how many of this PC's copies are in its session */
int  h2_lobby_extra(void);                      /* how many extra bots are asked for, and by how many to change it: */
int  h2_lobby_extra_add(int by);                /* the new number */
int  h2_lobby_teams(void);
void h2_lobby_teams_set(int mode);
/* one line of the menu's list: player 1 (bot -1), a bot on this console (bot 0-2), an extra one (bot 3-14) */
typedef struct { char name[20]; int bot, team, here; } H2LobbyLine;     /* team -1: none; here: 0 for one still on its way */
int  h2_lobby_list(H2LobbyLine *l, int max, int *hosting, int *team_game);
void h2_lobby_team_step(int bot, int dir);      /* another team for that bot: the teams are then set by hand */
extern const char *const h2_team_names[8];

/* ---- an extra bots' copy (h2_server.c) ---- */
#ifdef H2_BOT_LOBBY
int  h2_copy_want(void);                        /* the players it is to have now, 0: it is to end */
int  h2_copy_team(const char *name);            /* the team of one of them, -1: as the game has it */
const uint8_t *h2_copy_host(void);              /* the player's game's address; NULL: not known */
#else                                           /* there are none (h2_layout.h h2_bot_copy) */
static __inline int h2_copy_want(void) { return 4; }
static __inline int h2_copy_team(const char *name) { (void)name; return -1; }
static __inline const uint8_t *h2_copy_host(void) { return 0; }
#endif

#endif
