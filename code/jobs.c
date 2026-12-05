/*
 * jobs.c — Contrôle des tâches.
 * Appels système : setpgid, tcsetpgrp, kill, waitpid (WUNTRACED),
 * sigprocmask (via block_sigchld).
 *
 * Groupe de processus : le noyau range les processus en groupes. Le
 * terminal n'envoie Ctrl-C (SIGINT) et Ctrl-Z (SIGTSTP) qu'au groupe
 * « au premier plan ». En mode interactif, chaque job a son propre groupe,
 * et le shell donne le terminal (tcsetpgrp) au job qu'il attend : Ctrl-C et
 * Ctrl-Z touchent alors le job, jamais le shell ni les tâches en « & ».
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "jobs.h"
#include "parser.h"
#include "shell.h"
#include "signals.h"

/* ------------------------------------------------------------------ */
/* Table des jobs                                                      */
/* ------------------------------------------------------------------ */

void jobs_init(shell_t *sh, int interactive)
{
    sh->job_control = 0;
    if (!interactive)
        return;
    sh->shell_pgid = getpid();
    /* setpgid(0, 0) : le shell devient chef de son propre groupe
     * (inutile s'il l'est déjà, par ex. lancé depuis bash). */
    if (getpgrp() != sh->shell_pgid && setpgid(0, 0) == -1) {
        perror("setpgid");
        return;
    }
    /* tcsetpgrp : le groupe du shell devient le groupe au premier plan
     * du terminal (celui qui reçoit les touches et Ctrl-C). */
    if (tcsetpgrp(STDIN_FILENO, sh->shell_pgid) == -1) {
        perror("tcsetpgrp");
        return;
    }
    sh->job_control = 1;
}

/* Copie de cmd sans le « & » final ni les blancs autour. */
static char *job_text(const char *cmd)
{
    size_t len = strlen(cmd);
    while (len > 0 && (cmd[len - 1] == '&' || cmd[len - 1] == ' ' ||
                       cmd[len - 1] == '\t' || cmd[len - 1] == '\n'))
        len--;
    return strndup(cmd, len);
}

/* Libère un job déjà retiré de la table. */
static void job_free(job_t *job)
{
    free(job->pids);
    free(job->cmd);
    free(job);
}

/* Ajoute job à la table ; son numéro = celui du dernier job + 1. */
static int table_insert(job_table_t *t, job_t *job)
{
    if (t->count == t->cap) {
        int new_cap = (t->cap == 0) ? 8 : t->cap * 2;
        job_t **tmp = realloc(t->items, new_cap * sizeof(job_t *));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        t->items = tmp;
        t->cap = new_cap;
    }
    job->id = (t->count == 0) ? 1 : t->items[t->count - 1]->id + 1;
    t->items[t->count++] = job;
    return 0;
}

job_t *job_add(shell_t *sh, const pid_t *pids, int n, pid_t pgid,
               const char *cmd)
{
    job_t *job = calloc(1, sizeof(job_t));
    if (job == NULL) {
        perror("calloc");
        return NULL;
    }
    job->pids = malloc(n * sizeof(pid_t));
    job->cmd = job_text(cmd);
    if (job->pids == NULL || job->cmd == NULL) {
        perror("malloc");
        job_free(job);
        return NULL;
    }
    if (table_insert(&sh->jobs, job) != 0) { /* message déjà affiché */
        job_free(job);
        return NULL;
    }
    memcpy(job->pids, pids, n * sizeof(pid_t));
    job->npids = n;
    job->remaining = n;
    job->pgid = pgid;
    job->state = JOB_RUNNING;
    return job;
}

/* Retire job de la table et le libère. */
static void job_remove(job_table_t *t, job_t *job)
{
    for (int i = 0; i < t->count; i++) {
        if (t->items[i] == job) {
            memmove(&t->items[i], &t->items[i + 1],
                    (t->count - i - 1) * sizeof(job_t *));
            t->count--;
            break;
        }
    }
    job_free(job);
}

void jobs_free(job_table_t *t)
{
    for (int i = 0; i < t->count; i++)
        job_free(t->items[i]);
    free(t->items);
    t->items = NULL;
    t->count = 0;
    t->cap = 0;
}

/* ------------------------------------------------------------------ */
/* Fils terminés ou stoppés                                            */
/* ------------------------------------------------------------------ */

/* Statut de waitpid -> code de retour du shell. */
static int status_code(int st)
{
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    if (WIFSIGNALED(st))
        return 128 + WTERMSIG(st);
    if (WIFSTOPPED(st))
        return 128 + WSTOPSIG(st);
    return 1;
}

/* Le processus n° i du job vient de se terminer avec le statut st. */
static void process_finished(job_t *job, int i, int st)
{
    job->pids[i] = 0;
    job->remaining--;
    if (i == job->npids - 1)       /* code du job = code du dernier */
        job->status = status_code(st);
    if (job->remaining == 0)
        job->state = JOB_DONE;
}

/* Applique un événement (pid, statut) au job qui contient ce pid. */
static void apply_event(job_table_t *t, pid_t pid, int st)
{
    for (int j = 0; j < t->count; j++) {
        job_t *job = t->items[j];
        for (int i = 0; i < job->npids; i++) {
            if (job->pids[i] != pid)
                continue;
            if (WIFSTOPPED(st)) {
                job->state = JOB_STOPPED;
                job->changed = 1;
            } else {
                process_finished(job, i, st);
                job->changed = 1;
            }
            return;
        }
    }
}

/* À appeler avec SIGCHLD bloqué : vide la liste remplie par le handler. */
static void process_events(shell_t *sh)
{
    pid_t pids[64];
    int sts[64];
    int n;
    while ((n = take_child_events(pids, sts, 64)) > 0)
        for (int i = 0; i < n; i++)
            apply_event(&sh->jobs, pids[i], sts[i]);
}

/* Noms complétés à la main avec des espaces : printf("%-9s") compte des
 * octets, et « é » occupe 2 octets en UTF-8 (les colonnes seraient
 * décalées). */
static const char *state_name(job_state_t s)
{
    if (s == JOB_RUNNING)
        return "En cours";
    return (s == JOB_STOPPED) ? "Stoppé  " : "Terminé ";
}

/* Affiche une tâche : « [n]  état  commande » (sur stderr, comme bash). */
static void print_job(const job_t *job)
{
    fprintf(stderr, "[%d]  %s  %s\n", job->id, state_name(job->state),
            job->cmd);
}

void jobs_update(shell_t *sh, int notify)
{
    sigset_t old;
    block_sigchld(&old);
    process_events(sh);
    restore_sigmask(&old);

    for (int i = 0; i < sh->jobs.count; i++) {
        job_t *job = sh->jobs.items[i];
        if (notify && job->changed)
            print_job(job);
        job->changed = 0;
        if (job->state == JOB_DONE) {
            job_remove(&sh->jobs, job);
            i--; /* la case i contient maintenant le job suivant */
        }
    }
}

/* ------------------------------------------------------------------ */
/* Premier plan                                                        */
/* ------------------------------------------------------------------ */

/*
 * kill(pid, SIGCONT) : demande au noyau de relancer un processus stoppé.
 * Avec le job control, kill(-pgid, ...) (pid négatif) envoie le signal à
 * TOUT le groupe d'un coup.
 */
static void resume_job(job_t *job)
{
    if (job->pgid > 0) {
        if (kill(-job->pgid, SIGCONT) == -1)
            perror("kill");
        return;
    }
    for (int i = 0; i < job->npids; i++)
        if (job->pids[i] != 0 && kill(job->pids[i], SIGCONT) == -1)
            perror("kill");
}

/*
 * Attend les processus du job encore vivants. WUNTRACED : waitpid revient
 * aussi quand un fils est STOPPÉ (Ctrl-Z), pas seulement quand il meurt.
 * SIGCHLD doit être bloqué (sinon le handler pourrait les récupérer).
 */
static int wait_job(job_t *job)
{
    for (int i = 0; i < job->npids; i++) {
        int st;
        if (job->pids[i] == 0)
            continue;                    /* déjà terminé */
        if (waitpid(job->pids[i], &st, WUNTRACED) == -1) {
            if (errno == EINTR) {
                i--;                     /* interrompu : on recommence */
                continue;
            }
            perror("waitpid");
            st = 0;
        }
        if (WIFSTOPPED(st)) {            /* Ctrl-Z */
            job->state = JOB_STOPPED;
            return status_code(st);
        }
        process_finished(job, i, st);
    }
    job->state = JOB_DONE;
    return job->status;
}

/* tcsetpgrp : donne le terminal au groupe pgid (si job control). */
static void give_terminal(const shell_t *sh, pid_t pgid)
{
    if (sh->job_control && tcsetpgrp(STDIN_FILENO, pgid) == -1)
        perror("tcsetpgrp");
}

int job_wait_fg(shell_t *sh, job_t *job, int resume)
{
    sigset_t old;
    block_sigchld(&old);
    process_events(sh);                  /* fils déjà récupérés ? */
    give_terminal(sh, job->pgid);        /* Ctrl-C/Ctrl-Z -> le job */
    if (resume)
        resume_job(job);
    job->state = JOB_RUNNING;
    int status = (job->remaining > 0) ? wait_job(job) : job->status;
    give_terminal(sh, sh->shell_pgid);   /* le shell reprend le terminal */
    restore_sigmask(&old);

    if (job->state == JOB_STOPPED) {
        fputc('\n', stderr);
        print_job(job);
        job->changed = 0;
        return status;
    }
    if (status == 128 + SIGINT)          /* Ctrl-C : le terminal a affiché */
        fputc('\n', stderr);             /* « ^C » sans retour à la ligne  */
    job_remove(&sh->jobs, job);
    return status;
}

/* ------------------------------------------------------------------ */
/* Commandes internes                                                  */
/* ------------------------------------------------------------------ */

/* Job désigné par « %n » ou « n » ; sans argument : le plus récent. */
static job_t *find_job(const command_t *cmd, shell_t *sh)
{
    job_table_t *t = &sh->jobs;
    if (cmd->argc < 2) {
        if (t->count == 0)
            fprintf(stderr, "%s: aucune tâche\n", cmd->argv[0]);
        return (t->count > 0) ? t->items[t->count - 1] : NULL;
    }
    const char *arg = cmd->argv[1];
    int id = atoi(arg[0] == '%' ? arg + 1 : arg);
    for (int i = 0; i < t->count; i++)
        if (t->items[i]->id == id)
            return t->items[i];
    fprintf(stderr, "%s: %s : tâche introuvable\n", cmd->argv[0], arg);
    return NULL;
}

/*
 * Les trois commandes commencent par jobs_update : une tâche a pu se
 * terminer pendant que l'utilisateur tapait la commande. En mode
 * interactif, elle est alors signalée (« [1]  Terminé ... ») avant d'être
 * retirée de la table ; sinon « fg » répondrait « aucune tâche » sans
 * explication.
 */
int builtin_jobs(const command_t *cmd, shell_t *sh)
{
    (void)cmd;
    jobs_update(sh, sh->job_control);
    for (int i = 0; i < sh->jobs.count; i++)
        print_job(sh->jobs.items[i]);
    return 0;
}

int builtin_fg(const command_t *cmd, shell_t *sh)
{
    jobs_update(sh, sh->job_control);
    job_t *job = find_job(cmd, sh);
    if (job == NULL)
        return 1;
    printf("%s\n", job->cmd);
    fflush(stdout);
    return job_wait_fg(sh, job, 1);
}

int builtin_bg(const command_t *cmd, shell_t *sh)
{
    jobs_update(sh, sh->job_control);
    job_t *job = find_job(cmd, sh);
    if (job == NULL)
        return 1;
    if (job->state == JOB_RUNNING) {
        fprintf(stderr, "bg: la tâche %d est déjà en cours\n", job->id);
        return 0;
    }
    resume_job(job);
    job->state = JOB_RUNNING;
    fprintf(stderr, "[%d]  %s &\n", job->id, job->cmd);
    return 0;
}
