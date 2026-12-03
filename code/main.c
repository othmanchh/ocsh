/*
 * main.c — Point d'entrée de ocsh : la boucle REPL.
 *
 * REPL = Read-Eval-Print Loop :
 *   Read  : lire une ligne sur l'entrée standard (getline)
 *   Eval  : la découper en mots (parse_line) puis l'exécuter
 *           (execute_command : fork + execvp + waitpid)
 *   Loop  : réafficher le prompt et recommencer, jusqu'à Ctrl-D (EOF).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "parser.h"
#include "exec.h"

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
 * Découpe puis exécute une ligne. Retourne le nouveau code de retour ($?).
 * Une ligne vide ne change pas le dernier code de retour.
 */
static int process_line(const char *line, int last_status)
{
    command_t cmd;
    if (parse_line(line, &cmd) != 0)
        return 1; /* erreur mémoire, déjà signalée par perror */

    int status = last_status;
    if (cmd.argc > 0)
        status = execute_command(&cmd);

    free_command(&cmd);
    return status;
}

int main(void)
{
    char *line = NULL;  /* tampon alloué (et agrandi) par getline */
    size_t cap = 0;     /* taille actuelle de ce tampon           */
    int last_status = 0;

    /* isatty(0) : l'entrée standard (descripteur 0) est-elle un terminal ? */
    int interactive = isatty(STDIN_FILENO);

    for (;;) {
        print_prompt(interactive);

        /* getline lit une ligne ENTIÈRE, quelle que soit sa longueur
         * (elle agrandit le tampon avec realloc si besoin). En interne,
         * la libc fait des appels système read() sur le descripteur 0. */
        ssize_t n = getline(&line, &cap, stdin);
        if (n == -1) {
            if (ferror(stdin))
                perror("getline");     /* vraie erreur de lecture */
            else if (interactive)
                putchar('\n');         /* Ctrl-D : passer à la ligne */
            break;
        }

        strip_newline(line);
        last_status = process_line(line, last_status);
    }

    free(line);
    /* Comme bash, le shell quitte avec le code de la dernière commande. */
    return last_status;
}
