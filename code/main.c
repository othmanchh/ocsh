/*
 * main.c — Point d'entrée de ocsh : la boucle REPL.
 *
 * REPL = Read-Eval-Print Loop :
 *   Read  : lire une ligne sur l'entrée standard (getline)
 *   Eval  : la découper (parse_line) puis l'exécuter (run_pipeline :
 *           builtin dans le shell, ou fork + execvp + waitpid)
 *   Loop  : réafficher le prompt et recommencer, jusqu'à Ctrl-D (EOF)
 *           ou « quit ».
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "parser.h"
#include "exec.h"
#include "shell.h"
#include "signals.h"

#define PROMPT "ocsh> "

/*
 * Affiche le prompt, seulement en mode interactif.
 * Si l'entrée vient d'un fichier ou d'un tube (ex. : echo ls | ./ocsh),
 * on n'affiche rien, comme bash : la sortie reste propre pour les tests.
 */
static void print_prompt(int interactive)
{
    if (!interactive)
        return;
    fputs(PROMPT, stdout);
    /* stdout vers un terminal est bufferisé « par ligne » : comme le prompt
     * ne finit pas par '\n', il faut forcer l'écriture avec fflush. */
    fflush(stdout);
}

/* Retire le '\n' final laissé par getline(). */
static void strip_newline(char *line)
{
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] == '\n')
        line[len - 1] = '\0';
}

/*
 * Découpe puis exécute une ligne, et met à jour sh->last_status ($?).
 * Une ligne vide ne change pas le dernier code de retour.
 */
static void process_line(const char *line, shell_t *sh)
{
    pipeline_t pl;
    int ret = parse_line(line, &pl, sh);
    if (ret == PARSE_ERR_SYNTAX) {
        sh->last_status = 2; /* convention des shells : erreur de syntaxe */
        return;
    }
    if (ret != PARSE_OK) {
        sh->last_status = 1; /* plus de mémoire, déjà signalé par perror */
        return;
    }
    if (pl.count > 0)
        sh->last_status = run_pipeline(&pl, sh);
    free_pipeline(&pl);
}

/*
 * Lit une ligne avec getline. Retourne :
 *    1 : une ligne a été lue
 *    0 : Ctrl-C pendant la saisie -> il faut réafficher le prompt
 *   -1 : fin de l'entrée (Ctrl-D) ou erreur -> quitter
 *
 * getline lit une ligne ENTIÈRE, quelle que soit sa longueur (elle
 * agrandit le tampon avec realloc). En interne, la libc fait des appels
 * système read() sur le descripteur 0.
 */
static int read_line(char **line, size_t *cap, int interactive)
{
    g_sigint_received = 0;
    if (getline(line, cap, stdin) != -1) {
        strip_newline(*line);
        return 1;
    }
    if (g_sigint_received) {
        /* Ctrl-C : le handler de SIGINT a interrompu read() (EINTR, car
         * pas de SA_RESTART). On efface l'erreur et on recommence. */
        clearerr(stdin);
        putchar('\n');
        return 0;
    }
    if (ferror(stdin))
        perror("getline");     /* vraie erreur de lecture */
    else if (interactive)
        putchar('\n');         /* Ctrl-D : passer à la ligne */
    return -1;
}

int main(void)
{
    char *line = NULL;  /* tampon alloué (et agrandi) par getline */
    size_t cap = 0;     /* taille actuelle de ce tampon           */
    shell_t sh = { 0, 1, 0 }; /* last_status = 0, running = 1, last_bg_pid */

    /* isatty(0) : l'entrée standard (descripteur 0) est-elle un terminal ? */
    int interactive = isatty(STDIN_FILENO);

    if (setup_shell_signals() == -1)
        return 1;

    while (sh.running) {
        print_prompt(interactive);
        int r = read_line(&line, &cap, interactive);
        if (r == -1)
            break;
        if (r == 1)
            process_line(line, &sh);
    }

    free(line);
    /* Comme bash, le shell quitte avec le code de la dernière commande
     * (ou avec le code donné à « quit »). */
    return sh.last_status;
}
