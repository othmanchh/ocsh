/*
 * main.c — Point d'entrée de ocsh.
 *
 *   ./ocsh               mode interactif : boucle REPL
 *   ./ocsh script.ocsh   mode script : exécute le fichier puis quitte
 *
 * REPL = Read-Eval-Print Loop :
 *   Read  : lire une ligne (input_read : readline ou getline)
 *   Eval  : la découper en instructions (script_feed), puis exécuter
 *           chaque commande (run_line : builtin dans le shell, ou
 *           fork + execvp + waitpid)
 *   Loop  : réafficher le prompt et recommencer, jusqu'à Ctrl-D (EOF)
 *           ou « quit ».
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "input.h"
#include "script.h"
#include "shell.h"
#include "signals.h"

/*
 * Rappel d'historique (!!, !n), puis mémorisation et exécution.
 * Comme bash, la commande rappelée est affichée avant d'être exécutée.
 */
static void handle_line(const char *line, script_t *sc, shell_t *sh)
{
    char *expanded = hist_expand(&sh->hist, line);
    if (expanded == NULL) {
        sh->last_status = 1; /* « !42 » n'existe pas */
        return;
    }
    if (strcmp(expanded, line) != 0)
        printf("%s\n", expanded);

    hist_add(&sh->hist, expanded);
    input_remember(expanded);
    script_feed(sc, expanded, sh);
    free(expanded);
}

/* Boucle interactive (ou lecture de l'entrée standard). */
static void repl(shell_t *sh, int interactive)
{
    script_t sc = { NULL, 0, 0, 0 };

    run_rc_files(sh); /* ~/.ocshrc puis ./.ocshrc */
    while (sh->running) {
        jobs_update(sh, interactive); /* « [1] Terminé ... » avant le prompt */
        const char *prompt = script_pending(&sc) ? PROMPT_MORE : PROMPT;
        char *line;
        int r = input_read(&line, interactive, prompt);
        if (r == -1)
            break;               /* Ctrl-D ou fin de l'entrée */
        if (r == 0) {
            script_clear(&sc);   /* Ctrl-C : on abandonne le bloc en cours */
            continue;
        }
        handle_line(line, &sc, sh);
        free(line);
    }
    script_finish(&sc, sh);      /* bloc pas fermé à la fin : erreur */
}

/*
 * Point d'entrée. Prépare l'état du shell (shell_t), installe les
 * signaux (sigaction) et, en mode interactif, le contrôle des tâches.
 * Avec un argument : exécute le script puis quitte ; sinon : boucle REPL.
 * Retourne le code de la dernière commande (comme bash), ou 127 si le
 * script n'existe pas.
 */
int main(int argc, char **argv)
{
    shell_t sh;
    memset(&sh, 0, sizeof(sh)); /* $? = 0, pas de $!, historique vide */
    sh.running = 1;

    /* isatty(0) : l'entrée standard (descripteur 0) est-elle un terminal ? */
    int interactive = (argc < 2) && isatty(STDIN_FILENO);

    if (setup_shell_signals(interactive) == -1)
        return 1;
    jobs_init(&sh, interactive); /* groupes de processus si interactif */

    if (argc >= 2) {             /* mode script : ./ocsh fichier */
        if (run_file(argv[1], &sh) == -1) {
            perror(argv[1]);
            return 127;          /* comme bash : script introuvable */
        }
    } else {
        input_init(interactive);
        repl(&sh, interactive);
        input_cleanup();
    }

    hist_free(&sh.hist);
    jobs_free(&sh.jobs);
    /* Comme bash, le shell quitte avec le code de la dernière commande
     * (ou avec le code donné à « quit »). */
    return sh.last_status;
}
