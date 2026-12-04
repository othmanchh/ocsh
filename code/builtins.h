/*
 * builtins.h — Commandes internes (builtins) et alias de ocsh.
 *
 * Un builtin est exécuté DANS le processus du shell, sans fork().
 * C'est obligatoire pour les commandes qui doivent modifier le shell
 * lui-même : « go » (répertoire courant), « quit » (arrêter le shell),
 * « export » (environnement transmis aux futurs fils).
 */
#ifndef BUILTINS_H
#define BUILTINS_H

#include "parser.h"
#include "shell.h"

#include <stddef.h>

/* i-ème nom de commande ocsh (builtins puis alias), NULL après le dernier.
 * Sert à la complétion avec Tab. */
const char *command_name(size_t i);

/* Vrai si name est un builtin de ocsh (go, quit, path, say...). */
int is_builtin(const char *name);

/* Exécute le builtin cmd->argv[0]. Retourne son code de retour. */
int run_builtin(const command_t *cmd, shell_t *sh);

/* Vrai si word a la forme NOM=valeur (NOM valide). */
int is_assignment(const char *word);

/* Exécute l'affectation NOM=valeur (setenv). Retourne 0 ou 1 (erreur). */
int set_variable(const char *word);

/*
 * Si cmd->argv[0] est un alias (list, show, copy...), le remplace par la
 * vraie commande (ls, cat, cp...). Les arguments ne changent pas.
 * Retourne 0, ou -1 si plus de mémoire.
 */
int apply_alias(command_t *cmd);

#endif
