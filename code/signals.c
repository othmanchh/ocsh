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
 *   - la boucle while  : plusieurs fils peuvent mourir en même temps mais
 *     le noyau ne garde qu'UN SIGCHLD en attente (les signaux ne
 *     s'empilent pas). Un seul waitpid laisserait donc des zombies.
 * waitpid peut modifier errno : on le restaure pour ne pas perturber le
 * code que le signal a interrompu.
 */
static void on_sigchld(int sig)
{
    (void)sig;
    int saved_errno = errno;
    int st;
    while (waitpid(-1, &st, WNOHANG) > 0)
        ; /* rien d'autre à faire : le zombie est supprimé */
    errno = saved_errno;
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
 *           SA_NOCLDSTOP : pas de SIGCHLD quand un fils est seulement stoppé.
 * SIGQUIT : Ctrl-\ ignoré par le shell (sinon il serait tué).
 */
int setup_shell_signals(void)
{
    if (install(SIGINT, on_sigint, 0) == -1)
        return -1;
    if (install(SIGCHLD, on_sigchld, SA_RESTART | SA_NOCLDSTOP) == -1)
        return -1;
    if (install(SIGQUIT, SIG_IGN, 0) == -1)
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
