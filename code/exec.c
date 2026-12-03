/*
 * exec.c — Création de processus et redirections.
 * Appels système : fork, execvp, waitpid, open, dup, dup2, close.
 *
 * Le schéma classique d'un shell UNIX :
 *
 *      shell (père)
 *         | fork()
 *         +-----------------> fils (copie du shell)
 *         |                     | open + dup2  (redirections)
 *         |                     | execvp("ls", argv)
 *         |                     v
 *         |                  le code de « ls » remplace celui du shell
 *         | waitpid()           ...
 *         | (bloqué)            | exit(0)
 *         v <-------------------+  le noyau réveille le père
 *    récupère le code de retour, réaffiche le prompt
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "exec.h"
#include "builtins.h"

/* ------------------------------------------------------------------ */
/* Redirections                                                        */
/* ------------------------------------------------------------------ */

/*
 * Ouvre « path » et le branche sur le descripteur target_fd (0 ou 1).
 *
 * open()  : le noyau ouvre le fichier et renvoie le plus petit descripteur
 *           libre (par ex. 3). C'est un indice dans la table des fichiers
 *           ouverts du processus.
 * dup2(fd, target_fd) : le noyau fait pointer target_fd vers le MÊME fichier
 *           que fd (en fermant d'abord l'ancien target_fd). Le programme
 *           qui écrit sur 1 (stdout) écrira donc dans le fichier, sans le
 *           savoir.
 * close(fd) : le fichier reste ouvert via target_fd ; l'ancien numéro (3)
 *           ne sert plus. Le fermer évite une « fuite » de descripteur :
 *           sinon le programme lancé par execvp hériterait d'un fd 3 inutile.
 */
static int redirect_fd(const char *path, int flags, int target_fd)
{
    /* 0644 = droits du fichier s'il est créé : rw-r--r-- */
    int fd = open(path, flags, 0644);
    if (fd == -1) {
        perror(path);
        return -1;
    }
    if (dup2(fd, target_fd) == -1) {
        perror("dup2");
        close(fd);
        return -1;
    }
    close(fd);
    return 0;
}

/*
 * Applique les redirections de cmd au processus COURANT.
 *   <   : O_RDONLY                       (lecture seule)
 *   >   : O_WRONLY | O_CREAT | O_TRUNC   (crée ou vide le fichier)
 *   >>  : O_WRONLY | O_CREAT | O_APPEND  (crée, ou écrit à la fin)
 */
static int apply_redirections(const command_t *cmd)
{
    if (cmd->in_file != NULL &&
        redirect_fd(cmd->in_file, O_RDONLY, STDIN_FILENO) == -1)
        return -1;
    if (cmd->out_file != NULL) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        if (redirect_fd(cmd->out_file, flags, STDOUT_FILENO) == -1)
            return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Builtins avec redirection (dans le processus du shell)              */
/* ------------------------------------------------------------------ */

/*
 * Un builtin tourne dans le shell lui-même (pas de fork). Pour
 * « say hello > f.txt », on doit donc rediriger le stdout DU SHELL, puis
 * le remettre comme avant, sinon tout ce que le shell affiche ensuite
 * irait dans f.txt.
 *
 * dup(1)  : crée une copie de stdout (ex. fd 3 -> le terminal) pour le
 *           garder de côté pendant la redirection.
 * dup2(saved, 1) : remet le terminal sur le descripteur 1.
 * close(saved)   : la copie de sauvegarde ne sert plus.
 */
static int run_builtin_redirected(const command_t *cmd, shell_t *sh)
{
    if (cmd->in_file == NULL && cmd->out_file == NULL)
        return run_builtin(cmd, sh); /* cas simple : aucune redirection */

    fflush(stdout); /* vider le tampon AVANT de changer la destination */
    int saved_in = dup(STDIN_FILENO);
    int saved_out = dup(STDOUT_FILENO);
    if (saved_in == -1 || saved_out == -1) {
        perror("dup");
        if (saved_in != -1) close(saved_in);
        if (saved_out != -1) close(saved_out);
        return 1;
    }

    int status = 1; /* si la redirection échoue, le builtin ne tourne pas */
    if (apply_redirections(cmd) == 0)
        status = run_builtin(cmd, sh);

    fflush(stdout); /* écrire ce que le builtin a produit DANS le fichier */
    if (dup2(saved_in, STDIN_FILENO) == -1 ||
        dup2(saved_out, STDOUT_FILENO) == -1)
        perror("dup2");
    close(saved_in);
    close(saved_out);
    return status;
}

/* ------------------------------------------------------------------ */
/* Commandes externes : fork + execvp + waitpid                        */
/* ------------------------------------------------------------------ */

/*
 * Code exécuté UNIQUEMENT dans le fils, juste après fork().
 * Cette fonction ne retourne jamais.
 *
 * 1. Les redirections : faites dans le fils, elles ne touchent pas le
 *    shell (chaque processus a sa propre table de descripteurs).
 * 2. execvp() (execve() dans le noyau) : cherche le programme dans PATH,
 *    puis le noyau REMPLACE l'image mémoire du processus (code, données,
 *    pile) par celle du nouveau programme. Le PID ne change pas et les
 *    descripteurs ouverts sont conservés : les redirections restent donc
 *    actives. Si execvp réussit, il ne revient JAMAIS.
 */
static void run_child(const command_t *cmd)
{
    if (apply_redirections(cmd) == -1)
        _exit(1);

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
static int execute_external(const command_t *cmd)
{
    /* Le tampon de stdout (ex. sortie de « say » pas encore écrite) serait
     * copié dans le fils : on le vide avant, pour garder l'ordre d'affichage. */
    fflush(stdout);

    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return 1;
    }
    if (pid == 0)
        run_child(cmd);     /* fils : devient la commande, ne revient pas */

    return wait_child(pid); /* père : attend le fils */
}

/* Point d'entrée : alias -> builtin (sans fork) ou commande externe. */
int run_command(command_t *cmd, shell_t *sh)
{
    if (cmd->argc == 0) { /* ex. « > f » : redirection sans commande */
        fprintf(stderr, "ocsh: commande manquante avant la redirection\n");
        return 2;
    }
    if (apply_alias(cmd) != 0)
        return 1;
    if (is_builtin(cmd->argv[0]))
        return run_builtin_redirected(cmd, sh);
    return execute_external(cmd);
}
