/* bot_copy.c - the program of an extra bots' copy of the game (src/h2_bot_lobby.c starts it).
 *
 * The Android app's game is a library, libmain.so. Beside the player's game, a lobby's extra bots play in copies of it, and
 * each copy is a process of its own: this program, which loads the same library again and starts the game there without the
 * app around it. No Java side, window, sound or controllers, so a copy takes about as much as the dedicated server does.
 *
 * Android runs a program only from the folder the app's libraries are unpacked to, and unpacks only files named lib*.so there
 * (build_apk.sh; the manifest's extractNativeLibs): that is why this one is called libh2copy.so. */
#include <dirent.h>
#include <dlfcn.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <unistd.h>

int main(void)
{
    const char *lib = getenv("H2_BOT_COPY_LIB"), *share = getenv("H2_BOT_COPY_FD");
    int keep = share ? atoi(share) : -1;
    int (*run)(void);
    sigset_t none;
    void *h;
    DIR *d;
    struct dirent *e;

    prctl(PR_SET_PDEATHSIG, SIGKILL);           /* however the player's game ends, this ends with it */
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);      /* the game starts this with every signal held back (run_program) */
    setvbuf(stderr, NULL, _IONBF, 0);
    /* the app's open files and sockets came along; only what the two share stays */
    if ((d = opendir("/proc/self/fd")) != NULL) {
        while ((e = readdir(d)) != NULL) {
            int fd = atoi(e->d_name);
            if (fd > 2 && fd != keep && fd != dirfd(d)) close(fd);
        }
        closedir(d);
    }
    if (!lib || !(h = dlopen(lib, RTLD_NOW)) || !(run = (int (*)(void))dlsym(h, "h2_copy_main"))) {
        const char *why = dlerror();
        fprintf(stderr, "[BOTS] the game's library could not be loaded: %s\n", !lib ? "it was not named" : why ? why : "?");
        return 1;
    }
    return run();
}
