/*
 * signals.h — Gestion des signaux SIGINT (Ctrl-C) et SIGCHLD.
 */
#ifndef SIGNALS_H
#define SIGNALS_H

#include <signal.h>

/*
 * Mis à 1 par le handler de SIGINT. C'est la seule variable globale du
 * shell, et elle est justifiée : un handler de signal ne reçoit aucun
 * paramètre utile, il ne peut communiquer avec le reste du programme que
 * par une variable globale.
 *   volatile     : le compilateur doit relire la variable en mémoire à
 *                  chaque fois (elle peut changer « par magie »).
 *   sig_atomic_t : type dont la lecture/écriture ne peut pas être coupée
 *                  en deux par l'arrivée d'un signal.
 */
extern volatile sig_atomic_t g_sigint_received;

/* Installe les handlers du shell (SIGINT, SIGCHLD) et ignore SIGQUIT. */
int setup_shell_signals(void);

/*
 * À appeler dans le FILS juste après fork() : remet les signaux dans
 * l'état normal pour la commande lancée.
 *   background = 0 : SIGINT par défaut (Ctrl-C tue la commande)
 *   background = 1 : SIGINT ignoré (Ctrl-C ne tue pas les tâches en &)
 */
void reset_child_signals(int background);

/* Bloque SIGCHLD (l'ancien masque est sauvé dans *old) / restaure *old. */
void block_sigchld(sigset_t *old);
void restore_sigmask(const sigset_t *old);

#endif
