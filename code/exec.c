/*
 * exec.c — Création de processus, redirections et tubes.
 * Appels système : fork, execvp, waitpid, pipe, open, dup, dup2, close, read.
 *
 * Exemple : « show f.txt -> wc -l »
 *
 *            pipe() : le noyau crée un tampon avec 2 extrémités
 *              fds[1] (écriture) ====> fds[0] (lecture)
 *
 *   shell --fork--> fils 1 : dup2(fds[1], 1) ; execvp("cat")   stdout -> tube
 *         --fork--> fils 2 : dup2(fds[0], 0) ; execvp("wc")    stdin  <- tube
 *         le shell ferme fds[0] et fds[1], puis waitpid() sur les 2 fils.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "exec.h"
#include "builtins.h"
#include "jobs.h"
#include "script.h"
#include "signals.h"

/* ------------------------------------------------------------------ */
/* Redirections vers des fichiers                                      */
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
/* Builtin seul, au premier plan : dans le processus du shell          */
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
/* Dans le fils                                                        */
/* ------------------------------------------------------------------ */

/*
 * execvp() (execve() dans le noyau) : cherche le programme dans PATH, puis
 * le noyau REMPLACE l'image mémoire du processus (code, données, pile) par
 * celle du nouveau programme. Le PID ne change pas et les descripteurs
 * ouverts sont conservés : tubes et redirections restent donc actifs.
 * Si execvp réussit, il ne revient JAMAIS.
 */
static void exec_or_die(const command_t *cmd)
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

/* Branche le descripteur fd sur target (0 ou 1), puis ferme fd.
 * fd == -1 signifie « pas de tube de ce côté » : rien à faire. */
static void plug(int fd, int target)
{
    if (fd == -1)
        return;
    if (dup2(fd, target) == -1) {
        perror("dup2");
        _exit(1);
    }
    close(fd); /* le tube reste accessible via target : fd ne sert plus */
}

/*
 * Contrôle des tâches (mode interactif seulement). Le fils entre dans le
 * groupe de processus du job :
 *   setpgid(0, pgid) : pgid == 0 -> nouveau groupe dont il est le chef
 *                      (1re commande) ; sinon il rejoint ce groupe.
 *   tcsetpgrp        : un job au premier plan reçoit le terminal (Ctrl-C,
 *                      Ctrl-Z, lecture du clavier). Le père le fait aussi :
 *                      peu importe qui passe en premier.
 * Fait AVANT reset_child_signals : SIGTTOU est encore ignoré, sinon
 * tcsetpgrp depuis un groupe en arrière-plan stopperait le fils.
 */
static void join_job_group(const shell_t *sh, pid_t pgid, int background)
{
    if (!sh->job_control)
        return;
    if (setpgid(0, pgid) == -1)
        perror("setpgid");
    if (!background && tcsetpgrp(STDIN_FILENO, getpgrp()) == -1)
        perror("tcsetpgrp");
}

/*
 * Code exécuté UNIQUEMENT dans le fils numéro i de la pipeline.
 *   in_fd   : extrémité LECTURE du tube précédent (ou -1 pour le 1er)
 *   fds[1]  : extrémité ÉCRITURE du tube suivant  (ou -1 pour le dernier)
 *   fds[0]  : extrémité LECTURE du tube suivant : c'est la commande
 *             suivante qui la lit, pas nous => on la ferme.
 * Ordre important : tubes d'abord, fichiers ensuite. Dans
 * « say hi > f -> wc », la redirection vers f remplace donc le tube.
 */
static void child_process(const pipeline_t *pl, int i, shell_t *sh,
                          int in_fd, const int fds[2], pid_t pgid)
{
    const command_t *cmd = &pl->cmds[i];

    join_job_group(sh, pgid, pl->background);
    /* SIGINT n'est ignoré pour une tâche « & » que SANS contrôle des
     * tâches : tous les processus sont alors dans le groupe du shell et
     * recevraient Ctrl-C. Avec le contrôle des tâches, la tâche a son
     * propre groupe : elle ne reçoit pas Ctrl-C en arrière-plan, mais doit
     * pouvoir le recevoir si « fg » la remet au premier plan. */
    reset_child_signals(pl->background && !sh->job_control);
    if (fds[0] != -1)
        close(fds[0]);
    plug(in_fd, STDIN_FILENO);
    plug(fds[1], STDOUT_FILENO);
    if (apply_redirections(cmd) == -1)
        _exit(1);

    if (is_builtin(cmd->argv[0])) {  /* ex. « say a -> wc » */
        int status = run_builtin(cmd, sh);
        fflush(stdout);              /* _exit ne vide pas les tampons */
        _exit(status);
    }
    exec_or_die(cmd);
}

/* ------------------------------------------------------------------ */
/* Dans le père (le shell)                                             */
/* ------------------------------------------------------------------ */

/*
 * Père : range le fils pid dans le groupe du job (même appel que dans le
 * fils, pour ne pas dépendre de l'ordre d'exécution). EACCES : le fils a
 * déjà fait execvp ; il s'est alors déjà rangé lui-même.
 */
static void set_child_group(const shell_t *sh, pid_t pid, pid_t pgid)
{
    if (sh->job_control && setpgid(pid, pgid) == -1 && errno != EACCES)
        perror("setpgid");
}

/*
 * Lance les commandes de pl, reliées par des tubes. Remplit pids[] et
 * *pgid (groupe du job = PID de la 1re commande, si job control), et
 * retourne le nombre de fils réellement créés (< pl->count si erreur).
 *
 * Règle d'or : chaque extrémité de tube doit être fermée dans TOUS les
 * processus qui ne l'utilisent pas. Un lecteur (ex. wc) ne reçoit la fin
 * de fichier (EOF) que lorsque PLUS AUCUN processus n'a l'extrémité
 * d'écriture ouverte. Si le shell oubliait de fermer fds[1], wc
 * attendrait pour toujours.
 */
static int launch_stages(const pipeline_t *pl, shell_t *sh, pid_t *pids,
                         pid_t *pgid)
{
    int in_fd = -1; /* lecture du tube précédent (-1 : stdin normal) */
    int launched = 0;

    for (int i = 0; i < pl->count; i++) {
        int fds[2] = { -1, -1 };
        /* pipe() : le noyau crée un tube ; fds[0] = lecture, fds[1] = écriture.
         * Pas de tube après la dernière commande (elle écrit sur stdout). */
        if (i < pl->count - 1 && pipe(fds) == -1) {
            perror("pipe");
            break;
        }
        pid_t pid = fork();
        if (pid == -1) {
            perror("fork");
            if (fds[0] != -1) { close(fds[0]); close(fds[1]); }
            break;
        }
        if (pid == 0) /* fils : ne revient jamais */
            child_process(pl, i, sh, in_fd, fds, *pgid);

        if (*pgid == 0 && sh->job_control)
            *pgid = pid;  /* la 1re commande est le chef du groupe */
        set_child_group(sh, pid, *pgid);
        pids[launched++] = pid;
        /* Père : le fils i a sa propre copie de in_fd et fds[1] ; le shell
         * ne lit ni n'écrit dans les tubes, il ferme donc ses copies. */
        if (in_fd != -1)
            close(in_fd);
        if (fds[1] != -1)
            close(fds[1]);
        in_fd = fds[0]; /* gardé pour le fils suivant (il le lira) */
    }
    if (in_fd != -1)    /* seulement en cas d'erreur au milieu de la boucle */
        close(in_fd);
    return launched;
}

/*
 * waitpid(pid, &status, 0) : bloque le shell jusqu'à la fin du fils pid.
 * Quand un fils meurt, le noyau garde une trace (PID + code) : c'est un
 * ZOMBIE. waitpid lit cette trace et la supprime.
 * EINTR : l'attente a été interrompue par un signal (Ctrl-C) ; on recommence.
 * (Sert pour $(...) ; les jobs sont attendus par jobs.c.)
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
 * Lance les fils et les enregistre comme un job, puis attend (premier
 * plan, jobs.c) ou rend la main (arrière-plan). SIGCHLD est bloqué pendant
 * le lancement : le handler ne doit pas récupérer un fils avant qu'il soit
 * enregistré dans la table des jobs.
 */
static int run_forked(const pipeline_t *pl, shell_t *sh)
{
    pid_t *pids = malloc(pl->count * sizeof(pid_t));
    if (pids == NULL) {
        perror("malloc");
        return 1;
    }
    /* Vider stdout AVANT fork : sinon un texte encore dans le tampon (ex.
     * sortie d'un « say ») serait copié dans chaque fils. */
    fflush(stdout);

    sigset_t old;
    pid_t pgid = 0;
    block_sigchld(&old);
    int launched = launch_stages(pl, sh, pids, &pgid);
    job_t *job = (launched > 0) ? job_add(sh, pids, launched, pgid, pl->text)
                                : NULL;
    restore_sigmask(&old); /* les SIGCHLD en attente sont délivrés ici */
    free(pids);
    if (job == NULL)
        return 1;

    int status;
    if (pl->background) {
        /* Arrière-plan : on n'attend pas. Le handler de SIGCHLD fera le
         * waitpid quand la tâche se terminera. */
        sh->last_bg_pid = job->pids[job->npids - 1];
        fprintf(stderr, "[%d] %d\n", job->id, (int)sh->last_bg_pid);
        status = 0;
    } else {
        status = job_wait_fg(sh, job, 0);
    }
    return (launched < pl->count) ? 1 : status;
}

int run_pipeline(pipeline_t *pl, shell_t *sh)
{
    if (pl->count == 0)
        return sh->last_status;

    /* « NOM=valeur » seul sur la ligne : affectation dans le shell. */
    const command_t *first = &pl->cmds[0];
    if (pl->count == 1 && !pl->background && first->argc == 1 &&
        first->in_file == NULL && first->out_file == NULL &&
        is_assignment(first->argv[0]))
        return set_variable(first->argv[0]);

    for (int i = 0; i < pl->count; i++)
        if (apply_alias(&pl->cmds[i]) != 0)
            return 1;

    /* Un builtin SEUL au premier plan tourne dans le shell (go, quit,
     * export doivent modifier le shell). Dans un pipe ou en arrière-plan,
     * il tourne dans un fils, comme dans bash. */
    if (pl->count == 1 && !pl->background && is_builtin(pl->cmds[0].argv[0]))
        return run_builtin_redirected(&pl->cmds[0], sh);

    return run_forked(pl, sh);
}

void run_line(const char *line, shell_t *sh)
{
    pipeline_t pl;
    int ret = parse_line(line, &pl, sh);
    if (ret == PARSE_ERR_SYNTAX) {
        sh->last_status = 2; /* convention des shells : erreur de syntaxe */
        return;
    }
    if (ret != PARSE_OK) {
        sh->last_status = 1; /* plus de mémoire, déjà signalé par perror */
        return;
    }
    if (pl.count > 0)
        sh->last_status = run_pipeline(&pl, sh);
    free_pipeline(&pl);
}

/* ------------------------------------------------------------------ */
/* Substitution de commande : $(...) et `...`                          */
/* ------------------------------------------------------------------ */

/*
 * Lit TOUT ce qui arrive sur fd jusqu'à la fin (EOF), dans une chaîne
 * allouée qui grandit au besoin.
 * read(fd, buf, n) : appel système qui copie au plus n octets du tube
 * (mémoire du noyau) vers buf. Il bloque tant que le tube est vide ;
 * il renvoie 0 (EOF) quand le tube est vide ET qu'aucun processus n'a
 * plus l'extrémité d'écriture ouverte.
 */
static char *read_all(int fd)
{
    size_t len = 0;
    size_t cap = 256;
    char *buf = malloc(cap);
    if (buf == NULL) {
        perror("malloc");
        return NULL;
    }
    for (;;) {
        if (len + 1 == cap) { /* plein (on garde 1 place pour '\0') */
            char *tmp = realloc(buf, cap * 2);
            if (tmp == NULL) {
                perror("realloc");
                break;
            }
            buf = tmp;
            cap *= 2;
        }
        ssize_t n = read(fd, buf + len, cap - len - 1);
        if (n == 0)
            break;                     /* EOF : le fils a fini d'écrire */
        if (n == -1) {
            if (errno == EINTR)
                continue;              /* interrompu par un signal */
            perror("read");
            break;
        }
        len += (size_t)n;
    }
    buf[len] = '\0';
    return buf;
}

/* Code du fils : sous-shell dont stdout est l'entrée du tube. */
static void capture_child(const char *cmdline, const shell_t *sh, int fds[2],
                          const sigset_t *old_mask)
{
    restore_sigmask(old_mask);
    close(fds[0]);                     /* le fils ne lit pas le tube */
    if (dup2(fds[1], STDOUT_FILENO) == -1) {
        perror("dup2");
        _exit(1);
    }
    close(fds[1]);                     /* reste accessible via le fd 1 */

    shell_t sub = *sh;                 /* copie de l'état : un sous-shell */
    sub.job_control = 0;               /* pas de groupes dans un sous-shell */
    run_commands(cmdline, &sub);       /* accepte « ; », if, for, while */
    fflush(stdout);                    /* _exit ne vide pas les tampons */
    _exit(sub.last_status);
}

/*
 * Ordre IMPORTANT dans le père :
 *   1. close(fds[1]) : sinon le père garde lui-même une extrémité
 *      d'écriture et read() n'obtiendra jamais EOF (blocage) ;
 *   2. lire TOUT, PUIS waitpid. Dans l'autre ordre, si la sortie dépasse
 *      la taille du tube (64 Ko sous Linux), le fils se bloque dans
 *      write() en attendant qu'on lise, et nous dans waitpid en attendant
 *      qu'il finisse : interblocage.
 */
char *capture_output(const char *cmdline, const shell_t *sh)
{
    int fds[2];
    if (pipe(fds) == -1) {
        perror("pipe");
        return NULL;
    }
    fflush(stdout); /* sinon le fils écrirait notre tampon dans le tube */
    sigset_t old;
    block_sigchld(&old); /* le handler ne doit pas « voler » ce fils */
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        close(fds[0]);
        close(fds[1]);
        restore_sigmask(&old);
        return NULL;
    }
    if (pid == 0)
        capture_child(cmdline, sh, fds, &old);

    close(fds[1]);                     /* 1. */
    char *out = read_all(fds[0]);      /* 2. lire jusqu'à EOF... */
    close(fds[0]);
    wait_child(pid);                   /* ...puis récupérer le fils */
    restore_sigmask(&old);

    size_t len = (out != NULL) ? strlen(out) : 0;
    while (len > 0 && out[len - 1] == '\n') /* comme bash : on retire */
        out[--len] = '\0';                  /* les '\n' de la fin     */
    return out;
}
