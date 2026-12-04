/*
 * main.c — Point d'entrée de ocsh : la boucle REPL.
 *
 * REPL = Read-Eval-Print Loop :
 *   Read  : lire une ligne (input_read : readline ou getline)
 *   Eval  : la découper (parse_line) puis l'exécuter (run_pipeline :
 *           builtin dans le shell, ou fork + execvp + waitpid)
 *   Loop  : réafficher le prompt et recommencer, jusqu'à Ctrl-D (EOF)
 *           ou « quit ».
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "exec.h"
#include "input.h"
#include "script.h"
#include "shell.h"
#include "signals.h"

/*
 * Rappel d'historique (!!, !n), puis mémorisation et exécution.
 * Comme bash, la commande rappelée est affichée avant d'être exécutée.
 */
static void handle_line(const char *line, shell_t *sh)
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
    run_line(expanded, sh);
    free(expanded);
}

int main(void)
{
    shell_t sh;
    memset(&sh, 0, sizeof(sh)); /* $? = 0, pas de $!, historique vide */
    sh.running = 1;

    /* isatty(0) : l'entrée standard (descripteur 0) est-elle un terminal ? */
    int interactive = isatty(STDIN_FILENO);

    if (setup_shell_signals() == -1)
        return 1;
    input_init(interactive);
    run_rc_files(&sh); /* ~/.ocshrc puis ./.ocshrc */

    while (sh.running) {
        char *line;
        int r = input_read(&line, interactive);
        if (r == -1)
            break;             /* Ctrl-D ou fin du fichier */
        if (r == 0)
            continue;          /* Ctrl-C : nouveau prompt */
        handle_line(line, &sh);
        free(line);
    }

    hist_free(&sh.hist);
    input_cleanup();
    /* Comme bash, le shell quitte avec le code de la dernière commande
     * (ou avec le code donné à « quit »). */
    return sh.last_status;
}
