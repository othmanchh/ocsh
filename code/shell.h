/*
 * shell.h — État du shell partagé entre les modules.
 *
 * Plutôt que des variables globales, main() crée UNE structure shell_t
 * et la passe (par pointeur) aux fonctions qui en ont besoin.
 */
#ifndef SHELL_H
#define SHELL_H

#include <sys/types.h>
#include "history.h"
#include "jobs.h"

typedef struct shell {
    int last_status;   /* code de retour de la dernière commande ($?)    */
    int running;       /* 1 tant que le shell tourne ; « quit » met 0     */
    pid_t last_bg_pid; /* PID de la dernière commande lancée avec & ($!) */
    history_t hist;    /* commandes déjà tapées (« past », « !! »)       */
    job_table_t jobs;  /* tâches lancées (« jobs », « fg », « bg »)      */
    int job_control;   /* 1 : mode interactif, groupes de processus      */
    pid_t shell_pgid;  /* groupe de processus du shell                   */
} shell_t;

#endif
