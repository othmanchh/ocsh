/*
 * exec.h — Exécution d'une commande : builtin, alias ou programme externe.
 */
#ifndef EXEC_H
#define EXEC_H

#include "parser.h"
#include "shell.h"

/*
 * Exécute cmd et retourne son code de retour (qui deviendra $?) :
 *   0..255   : code passé à exit() par la commande
 *   1        : échec d'une redirection (fichier introuvable, protégé...)
 *   2        : commande vide (ex. « > f » tout seul)
 *   126      : commande trouvée mais non exécutable (droits, dossier...)
 *   127      : commande introuvable
 *   128 + N  : commande tuée par le signal N (ex. 130 pour Ctrl-C = SIGINT)
 */
int run_command(command_t *cmd, shell_t *sh);

#endif
