/*
 * exec.h — Exécution d'une commande externe dans un processus fils.
 */
#ifndef EXEC_H
#define EXEC_H

#include "parser.h"

/*
 * Lance cmd dans un nouveau processus (fork + execvp) et attend sa fin
 * (waitpid). Retourne le code de retour de la commande, qui deviendra $? :
 *   0..255   : code passé à exit() par la commande
 *   127      : commande introuvable
 *   126      : commande trouvée mais non exécutable (droits, dossier...)
 *   128 + N  : commande tuée par le signal N (ex. 130 pour Ctrl-C = SIGINT)
 */
int execute_command(const command_t *cmd);

#endif
