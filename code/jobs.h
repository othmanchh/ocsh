/*
 * jobs.h — Contrôle des tâches (« job control ») : jobs, fg, bg, Ctrl-Z.
 *
 * Chaque ligne lancée avec fork (« sleep 100 », « a -> b -> c », « x & »)
 * devient un JOB : un numéro [1], [2]..., la liste de ses processus et
 * son état (en cours, stoppé par Ctrl-Z, terminé).
 */
#ifndef JOBS_H
#define JOBS_H

#include <sys/types.h>

/* Déclarations anticipées : shell.h inclut ce fichier, et parser.h inclut
 * shell.h ; inclure ces en-têtes ici créerait une boucle d'inclusions. */
struct shell;
struct command;

typedef enum { JOB_RUNNING, JOB_STOPPED, JOB_DONE } job_state_t;

typedef struct job {
    int id;            /* numéro affiché : [1], [2]...                    */
    pid_t pgid;        /* groupe de processus (0 sans job control)         */
    pid_t *pids;       /* PID de chaque commande ; 0 = déjà terminée       */
    int npids;
    int remaining;     /* processus pas encore terminés                    */
    int status;        /* code de retour (celui de la dernière commande)   */
    job_state_t state;
    int changed;       /* état changé en arrière-plan : à signaler         */
    char *cmd;         /* texte de la commande, pour l'affichage           */
} job_t;

typedef struct job_table {
    job_t **items;
    int count;
    int cap;
} job_table_t;

/*
 * Mode interactif : place le shell dans son propre groupe de processus et
 * lui donne le terminal. Active sh->job_control.
 */
void jobs_init(struct shell *sh, int interactive);

/* Enregistre un nouveau job (état « en cours »). NULL si plus de mémoire. */
job_t *job_add(struct shell *sh, const pid_t *pids, int n, pid_t pgid,
               const char *cmd);

/*
 * Met le job au premier plan et attend qu'il se termine ou soit stoppé
 * (Ctrl-Z). resume = 1 : le relancer d'abord avec SIGCONT (pour fg).
 * Retourne son code de retour (128 + n° du signal si stoppé ou tué).
 * Un job terminé est retiré de la table.
 */
int job_wait_fg(struct shell *sh, job_t *job, int resume);

/*
 * Traite les fils récupérés par le handler de SIGCHLD et met les jobs à
 * jour. notify = 1 : affiche les jobs terminés ou stoppés en arrière-plan.
 * Les jobs terminés sont retirés de la table.
 */
void jobs_update(struct shell *sh, int notify);

/* Libère toute la table. */
void jobs_free(job_table_t *t);

/* Les commandes internes jobs, fg [n], bg [n]. */
int builtin_jobs(const struct command *cmd, struct shell *sh);
int builtin_fg(const struct command *cmd, struct shell *sh);
int builtin_bg(const struct command *cmd, struct shell *sh);

#endif
