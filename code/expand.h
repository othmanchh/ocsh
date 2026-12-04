/*
 * expand.h — Expansions : $VAR, ${VAR}, $?, $!, $$, $(cmd) et `cmd`.
 *
 * Le parser appelle expand_dollar() chaque fois qu'il rencontre un « $ »
 * (hors guillemets simples). C'est le parser qui décide ensuite quoi faire
 * de la valeur (la garder entière entre "...", la découper sinon).
 */
#ifndef EXPAND_H
#define EXPAND_H

#include <stddef.h>
#include "shell.h"

/* Codes d'erreur (mêmes valeurs que PARSE_ERR_MEM / PARSE_ERR_SYNTAX). */
#define EXPAND_ERR_MEM    -1
#define EXPAND_ERR_SYNTAX -2

/*
 * p pointe sur un « $ ». Calcule la valeur de l'expansion qui commence là.
 * Retourne :
 *   n > 0 : nombre de caractères lus (ex. 5 pour « $HOME ») ;
 *           *value reçoit une chaîne allouée (à libérer avec free),
 *           "" si la variable n'est pas définie ;
 *   0     : ce n'est pas une expansion (ex. « $ » seul) : « $ » littéral ;
 *   EXPAND_ERR_MEM / EXPAND_ERR_SYNTAX (ex. « ${X » sans « } »).
 */
int expand_dollar(const char *p, const shell_t *sh, char **value);

/*
 * p pointe sur un « ` ». Exécute la commande jusqu'au « ` » suivant et
 * renvoie sa sortie dans *value. Retourne le nombre de caractères lus, ou
 * EXPAND_ERR_xxx (ex. « ` » non fermé).
 */
int expand_backquote(const char *p, const shell_t *sh, char **value);

/*
 * p pointe juste après un « $( ». Renvoie la position de la « ) » qui le
 * ferme (parenthèses imbriquées comptées, guillemets ignorés), ou NULL.
 */
const char *find_closing_paren(const char *p);

/* Vrai si les len premiers caractères de s forment un nom de variable
 * valide : lettres, chiffres, '_', sans chiffre au début. */
int is_valid_name(const char *s, size_t len);

#endif
