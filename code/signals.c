/*
 * signals.c — Signaux : sigaction(), sigprocmask(), waitpid(WNOHANG).
 *
 * Un signal est une notification asynchrone envoyée par le noyau à un
 * processus. Ctrl-C au clavier : le pilote du terminal demande au noyau
 * d'envoyer SIGINT à tous les processus du premier plan (le shell ET la
 * commande en cours). Fin d'un fils : le noyau envoie SIGCHLD au père.
 *
 * Quand un signal arrive, le noyau interrompt le processus, exécute le
 * handler, puis le processus reprend où il en était.
 */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "signals.h"

volatile sig_atomic_t g_sigint_received = 0;

/*
 * Liste des fils récupérés par le handler de SIGCHLD, en attente d'être
 * traités par le programme principal (jobs.c). Variables globales
 * justifiées : c'est le seul moyen pour un handler de transmettre des
 * informations. Le programme principal ne les lit qu'avec SIGCHLD bloqué :
 * le handler ne peut donc pas les modifier en même temps.
 */
#define MAX_EVENTS 256
static pid_t g_event_pid[MAX_EVENTS];
static int g_event_status[MAX_EVENTS];
static volatile sig_atomic_t g_event_count = 0;

/*
 * Handler de SIGINT : on note seulement que Ctrl-C a été pressé.
 * Un handler doit être minimal : printf, malloc... sont interdits ici
 * (pas « async-signal-safe ») car le signal a pu couper le programme au
 * milieu d'un printf ou d'un malloc.
 */
static void on_sigint(int sig)
{
    (void)sig;
    g_sigint_received = 1;
}

/*
 * Handler de SIGCHLD : récupère TOUS les fils terminés (les tâches en
 * arrière-plan), pour qu'aucun ne reste zombie.
 *   - waitpid(-1, ...) : n'importe quel fils ;
 *   - WNOHANG          : ne pas bloquer s'il n'y en a plus ;
 *   - WUNTRACED        : signaler aussi les fils STOPPÉS (ex. kill -STOP) ;
 *   - la boucle while  : plusieurs fils peuvent mourir en même temps mais
 *     le noyau ne garde qu'UN SIGCHLD en attente (les signaux ne
 *     s'empilent pas). Un seul waitpid laisserait donc des zombies.
 * Chaque fils récupéré est noté (pid, statut) pour mettre à jour les jobs
 * plus tard, hors du handler.
 * waitpid peut modifier errno : on le restaure pour ne pas perturber le
 * code que le signal a interrompu.
 */
static void on_sigchld(int sig)
{
    (void)sig;
    int saved_errno = errno;
    int st;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG | WUNTRACED)) > 0) {
        if (g_event_count < MAX_EVENTS) {
            g_event_pid[g_event_count] = pid;
            g_event_status[g_event_count] = st;
            g_event_count++;
        }
    }
    errno = saved_errno;
}

int take_child_events(pid_t *pids, int *statuses, int max)
{
    int n = (g_event_count < max) ? g_event_count : max;
    for (int i = 0; i < n; i++) {
        pids[i] = g_event_pid[i];
        statuses[i] = g_event_status[i];
    }
    /* décaler les événements restants au début de la liste */
    for (int i = n; i < g_event_count; i++) {
        g_event_pid[i - n] = g_event_pid[i];
        g_event_status[i - n] = g_event_status[i];
    }
    g_event_count -= n;
    return n;
}

/* Installe handler pour sig avec les options flags. */
static int install(int sig, void (*handler)(int), int flags)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handler;
    sigemptyset(&sa.sa_mask); /* aucun signal bloqué en plus pendant le handler */
    sa.sa_flags = flags;
    if (sigaction(sig, &sa, NULL) == -1) {
        perror("sigaction");
        return -1;
    }
    return 0;
}

/*
 * SIGINT  : PAS de SA_RESTART. Ainsi, un Ctrl-C au prompt interrompt le
 *           read() de getline (erreur EINTR) : main() le voit et réaffiche
 *           le prompt. Le shell, lui, ne meurt pas.
 * SIGCHLD : SA_RESTART : la fin d'une tâche en arrière-plan ne doit PAS
 *           interrompre la lecture de la commande : le noyau relance read().
 * SIGQUIT : Ctrl-\ ignoré par le shell (sinon il serait tué).
 * En mode interactif (contrôle des tâches), le shell ignore aussi :
 *   SIGTSTP : Ctrl-Z ne doit pas stopper le shell lui-même ;
 *   SIGTTOU : sinon tcsetpgrp() stopperait le shell quand il reprend le
 *             terminal alors qu'il n'est pas au premier plan ;
 *   SIGTTIN : idem pour une lecture du terminal.
 */
int setup_shell_signals(int interactive)
{
    if (install(SIGINT, on_sigint, 0) == -1 ||
        install(SIGCHLD, on_sigchld, SA_RESTART) == -1 ||
        install(SIGQUIT, SIG_IGN, 0) == -1)
        return -1;
    if (interactive && (install(SIGTSTP, SIG_IGN, 0) == -1 ||
                        install(SIGTTOU, SIG_IGN, 0) == -1 ||
                        install(SIGTTIN, SIG_IGN, 0) == -1))
        return -1;
    return 0;
}

/*
 * Dans le fils, avant execvp. Pourquoi est-ce nécessaire ?
 *   - Un signal IGNORÉ (SIG_IGN) reste ignoré après execvp : sans ce
 *     reset, la commande ne pourrait pas être tuée par Ctrl-\.
 *   - Le masque des signaux bloqués est aussi conservé par execvp : le
 *     fils hériterait de SIGCHLD bloqué (voir block_sigchld).
 *   - Les builtins lancés dans un fils (« say a -> wc ») n'appellent pas
 *     execvp : ils garderaient sinon les handlers du shell.
 * En arrière-plan, SIGINT est ignoré : Ctrl-C est destiné à la commande
 * au premier plan, pas aux tâches lancées avec & (règle POSIX).
 */
void reset_child_signals(int background)
{
    void (*int_action)(int) = background ? SIG_IGN : SIG_DFL;
    install(SIGINT, int_action, 0);
    install(SIGQUIT, int_action, 0);
    install(SIGCHLD, SIG_DFL, 0);
    install(SIGTSTP, SIG_DFL, 0);
    install(SIGTTIN, SIG_DFL, 0);
    install(SIGTTOU, SIG_DFL, 0);

    sigset_t empty;
    sigemptyset(&empty);
    if (sigprocmask(SIG_SETMASK, &empty, NULL) == -1)
        perror("sigprocmask");
}

/*
 * Pendant que le shell attend une commande au premier plan avec
 * waitpid(pid), on bloque SIGCHLD. Sinon le handler (waitpid(-1)) pourrait
 * récupérer ce fils AVANT nous : waitpid(pid) échouerait (ECHILD) et le
 * code de retour serait perdu. Bloquer ne perd pas le signal : le noyau le
 * garde « en attente » et le délivre dès qu'on le débloque.
 */
void block_sigchld(sigset_t *old)
{
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &set, old) == -1)
        perror("sigprocmask");
}

void restore_sigmask(const sigset_t *old)
{
    if (sigprocmask(SIG_SETMASK, old, NULL) == -1)
        perror("sigprocmask");
}
