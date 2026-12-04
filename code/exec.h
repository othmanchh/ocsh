/*
 * exec.h — Exécution d'une ligne : builtins, alias, pipes, arrière-plan.
 */
#ifndef EXEC_H
#define EXEC_H

#include "parser.h"
#include "shell.h"

/*
 * Exécute la pipeline pl et retourne son code de retour (qui deviendra $?).
 * Pour « a -> b -> c », c'est le code de la DERNIÈRE commande (c).
 * Avec « & », retourne 0 immédiatement (sans attendre).
 *   0..255   : code passé à exit() par la commande
 *   1        : échec d'une redirection (fichier introuvable, protégé...)
 *   126      : commande trouvée mais non exécutable (droits, dossier...)
 *   127      : commande introuvable
 *   128 + N  : commande tuée par le signal N (ex. 130 pour Ctrl-C = SIGINT)
 */
int run_pipeline(pipeline_t *pl, shell_t *sh);

/*
 * Analyse puis exécute une ligne complète, et met à jour sh->last_status.
 * Une ligne vide ne change pas $?. Erreur de syntaxe : $? = 2.
 */
void run_line(const char *line, shell_t *sh);

/*
 * Substitution de commande $(cmdline) : exécute cmdline dans un fils
 * (sous-shell) et retourne sa sortie standard, sans les '\n' finaux.
 * Retourne une chaîne allouée (à libérer avec free), ou NULL si erreur.
 */
char *capture_output(const char *cmdline, const shell_t *sh);

#endif
