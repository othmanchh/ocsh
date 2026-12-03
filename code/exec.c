/*
 * exec.c — Création de processus : fork(), execvp(), waitpid().
 *
 * Le schéma classique d'un shell UNIX :
 *
 *      shell (père)
 *         | fork()
 *         +-----------------> fils (copie du shell)
 *         |                     | execvp("ls", argv)
 *         |                     v
 *         |                  le code de « ls » remplace celui du shell
 *         | waitpid()           ...
 *         | (bloqué)            | exit(0)
 *         v <-------------------+  le noyau réveille le père
 *    récupère le code de retour, réaffiche le prompt
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "exec.h"

/*
 * Code exécuté UNIQUEMENT dans le fils, juste après fork().
 * Cette fonction ne retourne jamais.
 *
 * Appel système : execvp() (en réalité execve() dans le noyau).
 *   - execvp cherche le programme dans les dossiers de la variable PATH ;
 *   - le noyau charge le fichier exécutable et REMPLACE l'image mémoire du
 *     processus (code, données, pile) par celle du nouveau programme.
 *     Le PID ne change pas, les descripteurs de fichiers ouverts sont gardés.
 *   - si execvp réussit, il ne revient JAMAIS : la suite n'existe plus.
 *   - s'il revient, c'est forcément une erreur (errno dit laquelle).
 */
static void run_child(const command_t *cmd)
{
    execvp(cmd->argv[0], cmd->argv);

    /* Ici, execvp a échoué. On sauvegarde errno tout de suite car
     * fprintf pourrait le modifier. */
    int err = errno;
    if (err == ENOENT) {
        /* Convention des shells : programme introuvable => 127 */
        fprintf(stderr, "ocsh: %s: commande introuvable\n", cmd->argv[0]);
        _exit(127);
    }
    /* Autre erreur (EACCES : pas le droit d'exécuter, c'est un dossier...)
     * => convention 126. strerror(err) donne le même texte que perror(). */
    fprintf(stderr, "ocsh: %s: %s\n", cmd->argv[0], strerror(err));

    /* _exit et non exit : exit() viderait les tampons stdio hérités du père
     * (qui seraient alors écrits deux fois). _exit() termine directement le
     * processus via l'appel système, sans rien vider. */
    _exit(126);
}

/*
 * Code exécuté dans le PÈRE : attendre la fin du fils « pid ».
 *
 * Appel système : waitpid(pid, &status, 0).
 *   - bloque le shell tant que le fils n'est pas terminé ;
 *   - quand le fils meurt, le noyau garde une petite trace de lui (PID +
 *     code de retour) : c'est un ZOMBIE. waitpid lit cette trace et la
 *     supprime : le zombie disparaît. Sans waitpid, il resterait zombie.
 *   - EINTR : l'attente a été interrompue par un signal ; on recommence.
 */
static int wait_child(pid_t pid)
{
    int status;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            perror("waitpid");
            return 1;
        }
    }

    if (WIFEXITED(status))              /* le fils a fait exit(code) */
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))            /* le fils a été tué par un signal */
        return 128 + WTERMSIG(status);
    return 1;
}

/*
 * Appel système : fork().
 *   - le noyau crée un nouveau processus, copie conforme du shell
 *     (mémoire en copy-on-write, mêmes descripteurs de fichiers) ;
 *   - fork « retourne deux fois » : 0 dans le fils, le PID du fils dans
 *     le père, -1 en cas d'échec (trop de processus, plus de mémoire).
 */
int execute_command(const command_t *cmd)
{
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return 1;
    }
    if (pid == 0)
        run_child(cmd);     /* fils : devient la commande, ne revient pas */

    return wait_child(pid); /* père : attend le fils */
}
