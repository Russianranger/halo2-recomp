/*
 * h2_layout.h -- where an install keeps its programs, game files and data.
 *
 *   installed (Setup, the release ZIP):   <install>\halo2_recomp.exe, config.exe, ...
 *                                          <install>\game_files\   the disc's files (halo2_import)
 *                                          <install>\data\         settings, key map, saves, identity, logs
 *   development tree:                     <tree>\build-ninja\halo2_recomp.exe, ...
 *                                          <tree>\game\, <tree>\SaveData\
 *
 * The program tells the two apart by the folder it runs from (build-ninja or
 * not), so the game, Config.exe (and its XBOX LIVE tab) and the updater agree without
 * a build switch. The install is portable: nothing outside its folder.
 * Beside data\ are server\ (the dedicated server's) and bots\1 .. bots\3 (the extra bots' copies of the game).
 */
#ifndef H2_LAYOUT_H
#define H2_LAYOUT_H

#include <windows.h>
#include <stdio.h>
#include <string.h>

/* 1 when this program runs from a development tree's build-ninja folder */
static __inline int h2_dev_layout(void)
{
    static int dev = -1;
    if (dev < 0) {
        char p[MAX_PATH], *sl;
        dev = 0;
        if (GetModuleFileNameA(NULL, p, sizeof p) && (sl = strrchr(p, '\\')) != NULL) {
            *sl = 0;
            if ((sl = strrchr(p, '\\')) != NULL && _stricmp(sl + 1, "build-ninja") == 0) dev = 1;
        }
    }
    return dev;
}

/* 1 when this is the Windows dedicated server: -server on the command line (h2server.exe, the "Halo 2 Recomp
 * Server" shortcut). The server shares the game files but keeps all its data in <install>\server, so its
 * profiles, settings, identity and logs never mix with the player's own (user, 2026-12-09). The Linux server
 * has an install folder of its own and keeps data. */
static __inline int h2_server_mode(void)
{
#ifdef H2_LINUX_SERVER
    return 0;
#else
    static int on = -1;
    if (on < 0) {
        const char *c = GetCommandLineA(), *p;
        on = GetEnvironmentVariableA("H2_SERVER_MODE", NULL, 0) > 0;   /* a hand-over or restart of the server */
        for (p = c; p && (p = strstr(p, "-server")) != NULL; p += 7)
            if (p > c && (p[-1] == ' ' || p[-1] == '"' || p[-1] == '-') && (!p[7] || p[7] == ' ' || p[7] == '"')) on = 1;
        if (on) SetEnvironmentVariableA("H2_SERVER_MODE", "1");      /* every process this one starts */
    }
    return on;
#endif
}

/* The programs that start hidden copies of themselves for the lobby's extra bots (h2_bot_lobby.c): the game on Windows and
 * the Android app */
#if defined(_WIN32) || (defined(H2_ANDROID) && defined(H2_APP) && !defined(H2_DOWNLOADER))
#define H2_BOT_LOBBY 1
#endif

/* 1 to 3 when this process is one of those copies (they run as servers that join: h2_server.c), else 0 */
#define H2_BOT_COPIES 3
static __inline int h2_bot_copy(void)
{
#ifdef H2_BOT_LOBBY
    static int n = -1;
    if (n < 0) {
        char v[8] = "";
        n = GetEnvironmentVariableA("H2_BOT_COPY", v, sizeof v) == 1 && v[0] >= '1' && v[0] <= '0' + H2_BOT_COPIES ? v[0] - '0' : 0;
    }
    return n;
#else
    return 0;
#endif
}

/* the player's own folder, whichever program this is */
static __inline const char *h2_player_data_name(void) { return h2_dev_layout() ? "SaveData" : "data"; }
static __inline const char *h2_data_name(void)
{
#ifdef _WIN32
    static const char *const copy[H2_BOT_COPIES] = { "bots\\1", "bots\\2", "bots\\3" };
#else
    static const char *const copy[H2_BOT_COPIES] = { "bots/1", "bots/2", "bots/3" };
#endif
    if (h2_bot_copy()) return copy[h2_bot_copy() - 1];
    if (h2_server_mode()) return "server";
    return h2_player_data_name();
}
static __inline const char *h2_game_name(void) { return h2_dev_layout() ? "game" : "game_files"; }

/* <root>\ with its backslash, for code without settings.c's halo2_install_root: the program's folder, or the one above
 * build-ninja\ */
static __inline void h2_install_dir(char *out, size_t n)
{
    char *sl;
    if (!GetModuleFileNameA(NULL, out, (DWORD)n)) out[0] = 0;
    if (h2_dev_layout() && (sl = strrchr(out, '\\')) != NULL) *sl = 0;
    if ((sl = strrchr(out, '\\')) != NULL) sl[1] = 0;
}

/* <root>\<program>: a program beside the game (build-ninja\ in a development tree) */
static __inline void h2_bin_path(const char *root, const char *program, char *out, size_t n)
{
    if (h2_dev_layout()) snprintf(out, n, "%s\\build-ninja\\%s", root, program);
    else snprintf(out, n, "%s\\%s", root, program);
}

/* <root>\<data>\<rel> ("" for the data folder itself) */
static __inline void h2_data_path(const char *root, const char *rel, char *out, size_t n)
{
    if (rel && *rel) snprintf(out, n, "%s\\%s\\%s", root, h2_data_name(), rel);
    else snprintf(out, n, "%s\\%s", root, h2_data_name());
}

#endif
