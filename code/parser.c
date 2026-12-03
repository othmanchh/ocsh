/*
 * parser.c — Découpage d'une ligne en mots (tokenizer).
 *
 * Aucun appel système ici : tout se passe en mode utilisateur (user space).
 * On utilise seulement malloc/realloc/free (fonctions de la libc qui gèrent
 * le tas ; elles ne demandent de la mémoire au noyau que de temps en temps).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"

/* Vrai si c est un séparateur de mots (espace, tabulation, fin de ligne). */
static int is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/*
 * Ajoute une copie du mot [start, start + len) à la fin de cmd->argv.
 * Le tableau grandit en doublant sa taille : ainsi une ligne de
 * 10 000 caractères (ou 5 000 mots) ne pose aucun problème.
 * Retourne 0 si OK, -1 si l'allocation échoue.
 */
static int add_word(command_t *cmd, const char *start, size_t len)
{
    /* +2 : une case pour le nouveau mot ET une case pour le NULL final. */
    if (cmd->argc + 2 > cmd->cap) {
        int new_cap = (cmd->cap == 0) ? 8 : cmd->cap * 2;
        char **tmp = realloc(cmd->argv, new_cap * sizeof(char *));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        cmd->argv = tmp;
        cmd->cap = new_cap;
    }

    char *word = malloc(len + 1); /* +1 pour le '\0' final */
    if (word == NULL) {
        perror("malloc");
        return -1;
    }
    memcpy(word, start, len);
    word[len] = '\0';

    cmd->argv[cmd->argc] = word;
    cmd->argc++;
    cmd->argv[cmd->argc] = NULL; /* execvp exige un tableau terminé par NULL */
    return 0;
}

/*
 * Parcourt la ligne caractère par caractère :
 *   1. on saute les blancs ;
 *   2. on avance jusqu'au prochain blanc : c'est un mot ;
 *   3. on copie ce mot dans argv.
 */
int parse_line(const char *line, command_t *cmd)
{
    cmd->argv = NULL;
    cmd->argc = 0;
    cmd->cap = 0;

    const char *p = line;
    while (*p != '\0') {
        while (is_blank(*p))          /* 1. sauter les blancs */
            p++;
        if (*p == '\0')
            break;                    /* fin de ligne : plus de mots */

        const char *start = p;        /* 2. début du mot */
        while (*p != '\0' && !is_blank(*p))
            p++;

        if (add_word(cmd, start, (size_t)(p - start)) != 0) { /* 3. */
            free_command(cmd);
            return -1;
        }
    }
    return 0;
}

void free_command(command_t *cmd)
{
    for (int i = 0; i < cmd->argc; i++)
        free(cmd->argv[i]);
    free(cmd->argv); /* free(NULL) est autorisé : rien à faire si vide */
    cmd->argv = NULL;
    cmd->argc = 0;
    cmd->cap = 0;
}
