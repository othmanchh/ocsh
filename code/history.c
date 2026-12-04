/*
 * history.c — Historique des commandes tapées.
 *
 * Aucun appel système : un simple tableau de chaînes en mémoire.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "history.h"

/* Vrai si la ligne ne contient que des blancs. */
static int is_empty_line(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return *s == '\0';
}

void hist_add(history_t *h, const char *line)
{
    if (is_empty_line(line))
        return;
    char *copy = strdup(line);
    if (copy == NULL) {
        perror("strdup");
        return;
    }
    if (h->count == HISTORY_MAX) {
        /* Tableau plein : on oublie la plus ancienne et on décale tout. */
        free(h->lines[0]);
        memmove(&h->lines[0], &h->lines[1],
                (HISTORY_MAX - 1) * sizeof(char *));
        h->count--;
    }
    h->lines[h->count++] = copy;
}

/* Colle entry et rest dans une nouvelle chaîne allouée. */
static char *concat(const char *entry, const char *rest)
{
    size_t size = strlen(entry) + strlen(rest) + 1;
    char *s = malloc(size);
    if (s == NULL) {
        perror("malloc");
        return NULL;
    }
    snprintf(s, size, "%s%s", entry, rest);
    return s;
}

char *hist_expand(const history_t *h, const char *line)
{
    const char *entry;
    const char *rest;

    if (line[0] == '!' && line[1] == '!') {              /* !! */
        entry = (h->count > 0) ? h->lines[h->count - 1] : NULL;
        rest = line + 2;
    } else if (line[0] == '!' && isdigit((unsigned char)line[1])) { /* !n */
        char *end;
        long n = strtol(line + 1, &end, 10);
        entry = (n >= 1 && n <= h->count) ? h->lines[n - 1] : NULL;
        rest = end;
    } else {
        return strdup(line);   /* pas de rappel : ligne inchangée */
    }

    if (entry == NULL) {
        fprintf(stderr, "ocsh: %s : commande introuvable dans l'historique\n",
                line);
        return NULL;
    }
    return concat(entry, rest);
}

void hist_print(const history_t *h, int n)
{
    int first = (n > 0 && n < h->count) ? h->count - n : 0;
    for (int i = first; i < h->count; i++)
        printf("%5d  %s\n", i + 1, h->lines[i]);
}

void hist_free(history_t *h)
{
    for (int i = 0; i < h->count; i++)
        free(h->lines[i]);
    h->count = 0;
}
