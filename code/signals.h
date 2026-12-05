/*
 * signals.h — Gestion des signaux SIGINT (Ctrl-C) et SIGCHLD.
 */
#ifndef SIGNALS_H
#define SIGNALS_H

#include <signal.h>
#include <sys/types.h>

/*
 * Mis à 1 par le handler de SIGINT. Avec la liste des fils récupérés par
 * le handler de SIGCHLD (signals.c), ce sont les seules variables globales
 * du shell, et elles sont justifiées : un handler de signal ne reçoit aucun
 * paramètre utile, il ne peut communiquer avec le reste du programme que
 * par des variables globales.
 *   volatile     : le compilateur doit relire la variable en mémoire à
 *                  chaque fois (elle peut changer « par magie »).
 *   sig_atomic_t : type dont la lecture/écriture ne peut pas être coupée
 *                  en deux par l'arrivée d'un signal.
 */
extern volatile sig_atomic_t g_sigint_received;

/*
 * Installe les handlers du shell (SIGINT, SIGCHLD) et ignore SIGQUIT.
 * interactive = 1 : ignore aussi SIGTSTP (Ctrl-Z), SIGTTIN et SIGTTOU,
 * pour le contrôle des tâches.
 */
int setup_shell_signals(int interactive);

/*
 * Le handler de SIGCHLD récupère les fils terminés ou stoppés et note
 * (pid, statut) dans une liste. Cette fonction copie au plus max
 * événements dans pids[] / statuses[], les retire de la liste et renvoie
 * leur nombre. À appeler avec SIGCHLD bloqué.
 */
int take_child_events(pid_t *pids, int *statuses, int max);

/*
 * À appeler dans le FILS juste après fork() : remet les signaux dans
 * l'état normal pour la commande lancée.
 *   background = 0 : SIGINT par défaut (Ctrl-C tue la commande)
 *   background = 1 : SIGINT ignoré (tâche en & sans contrôle des tâches :
 *                    elle est dans le groupe du shell, Ctrl-C ne doit pas
 *                    la tuer)
 * SIGTSTP, SIGTTIN, SIGTTOU reviennent au comportement par défaut.
 */
void reset_child_signals(int background);

/* Bloque SIGCHLD (l'ancien masque est sauvé dans *old) / restaure *old. */
void block_sigchld(sigset_t *old);
void restore_sigmask(const sigset_t *old);

#endif
