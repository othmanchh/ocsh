/*
 * shell.h — État du shell partagé entre les modules.
 *
 * Plutôt que des variables globales, main() crée UNE structure shell_t
 * et la passe (par pointeur) aux fonctions qui en ont besoin.
 */
#ifndef SHELL_H
#define SHELL_H

#include <sys/types.h>

typedef struct shell {
    int last_status;   /* code de retour de la dernière commande ($?)    */
    int running;       /* 1 tant que le shell tourne ; « quit » met 0     */
    pid_t last_bg_pid; /* PID de la dernière commande lancée avec & ($!) */
} shell_t;

#endif
