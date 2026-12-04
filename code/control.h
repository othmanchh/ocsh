/*
 * control.h — Structures de contrôle : if / while / for.
 *
 * Les lignes ont déjà été découpées (script.c) en « instructions » :
 * soit un mot-clé seul (if, then, else, fi, while, do, done), soit un
 * en-tête « for VAR in mots... », soit une commande ordinaire.
 * Exemple : « if test -f a; then say oui; fi » donne
 *     [if] [test -f a] [then] [say oui] [fi]
 */
#ifndef CONTROL_H
#define CONTROL_H

#include "shell.h"

/* Vrai si l'instruction stmt commence par le mot-clé kw (mot entier). */
int starts_with_keyword(const char *stmt, const char *kw);

/*
 * Construit l'arbre des instructions stmts[0..count-1] (blocs complets)
 * puis l'exécute. En cas d'erreur de syntaxe : message, $? = 2, et rien
 * n'est exécuté.
 */
void control_run(char **stmts, int count, shell_t *sh);

#endif
