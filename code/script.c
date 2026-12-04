/*
 * script.c — Exécution de fichiers de commandes.
 * Appels système : open (avec O_CLOEXEC), stat, read (via getline).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "script.h"
#include "exec.h"

/*
 * open(path, O_RDONLY | O_CLOEXEC) : O_CLOEXEC (« close on exec ») demande
 * au noyau de fermer AUTOMATIQUEMENT ce descripteur lors d'un execvp.
 * Sans lui, toutes les commandes lancées depuis le fichier hériteraient
 * d'un descripteur ouvert sur ce fichier (fuite de descripteur).
 * fdopen() « habille » ensuite le descripteur d'un FILE* pour getline.
 */
static FILE *open_script(const char *path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd == -1)
        return NULL;
    FILE *f = fdopen(fd, "r");
    if (f == NULL) {
        perror("fdopen");
        close(fd);
    }
    return f;
}

int run_file(const char *path, shell_t *sh)
{
    FILE *f = open_script(path);
    if (f == NULL)
        return -1;

    char *line = NULL;
    size_t cap = 0;
    while (sh->running && getline(&line, &cap, f) != -1)
        run_line(line, sh); /* le '\n' final est traité comme un blanc */

    free(line);
    fclose(f); /* ferme aussi le descripteur */
    return 0;
}

/*
 * Exécute path s'il existe. *info reçoit son identité (périphérique +
 * numéro d'inode, via stat) pour reconnaître le même fichier plus tard.
 */
static int run_rc(const char *path, shell_t *sh, struct stat *info)
{
    if (stat(path, info) == -1)
        return 0; /* pas de fichier : rien à faire */
    if (run_file(path, sh) == -1) {
        perror(path);
        return 0;
    }
    return 1;
}

void run_rc_files(shell_t *sh)
{
    struct stat home_info;
    struct stat local_info;
    int home_done = 0;

    const char *home = getenv("HOME");
    if (home != NULL) {
        char path[4096];
        snprintf(path, sizeof(path), "%s/.ocshrc", home);
        home_done = run_rc(path, sh, &home_info);
    }
    /* ./.ocshrc, sauf si c'est le même fichier (on est dans $HOME). */
    if (!sh->running || stat(".ocshrc", &local_info) == -1)
        return;
    if (home_done && local_info.st_dev == home_info.st_dev &&
        local_info.st_ino == home_info.st_ino)
        return;
    run_rc(".ocshrc", sh, &local_info);
}
