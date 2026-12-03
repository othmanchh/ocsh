/*
 * shell.h — État du shell partagé entre les modules.
 *
 * Plutôt que des variables globales, main() crée UNE structure shell_t
 * et la passe (par pointeur) aux fonctions qui en ont besoin.
 */
#ifndef SHELL_H
#define SHELL_H

typedef struct shell {
    int last_status; /* code de retour de la dernière commande ($?)  */
    int running;     /* 1 tant que le shell tourne ; « quit » met 0   */
} shell_t;

#endif
