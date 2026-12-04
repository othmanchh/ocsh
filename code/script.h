/*
 * script.h — Exécution d'un fichier de commandes (.ocshrc, scripts).
 */
#ifndef SCRIPT_H
#define SCRIPT_H

#include "shell.h"

/*
 * Exécute le fichier path ligne par ligne, comme si chaque ligne était
 * tapée au clavier (sans prompt ni historique). S'arrête sur « quit ».
 * Retourne 0, ou -1 si le fichier ne peut pas être ouvert.
 */
int run_file(const char *path, shell_t *sh);

/* Exécute $HOME/.ocshrc puis ./.ocshrc (s'ils existent ; une seule fois
 * si c'est le même fichier). */
void run_rc_files(shell_t *sh);

#endif
