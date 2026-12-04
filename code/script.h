/*
 * script.h — Lecture de commandes ligne par ligne : séparateurs « ; » et
 * « & », blocs if/while/for sur plusieurs lignes, fichiers de script et
 * .ocshrc.
 */
#ifndef SCRIPT_H
#define SCRIPT_H

#include "shell.h"

/*
 * Instructions en attente. Tant qu'un bloc (if/while/for) n'est pas fermé,
 * les instructions sont gardées ici ; dès que tout est fermé (depth == 0),
 * elles sont exécutées.
 */
typedef struct script {
    char **stmts; /* instructions déjà découpées (copies allouées)   */
    int count;
    int cap;
    int depth;    /* blocs ouverts (if, while, for) pas encore fermés */
} script_t;

/* Ajoute une ligne ; exécute dès qu'un ensemble complet est prêt. */
void script_feed(script_t *sc, const char *line, shell_t *sh);

/* Vrai si un bloc est commencé mais pas fini (prompt « > »). */
int script_pending(const script_t *sc);

/* Fin de l'entrée : un bloc pas fermé est une erreur ($? = 2). Libère. */
void script_finish(script_t *sc, shell_t *sh);

/* Oublie les instructions en attente (ex. Ctrl-C au prompt « > »). */
void script_clear(script_t *sc);

/*
 * Exécute un texte complet (une ou plusieurs instructions, blocs compris),
 * par exemple le contenu de $(...). Un bloc pas fermé est une erreur.
 */
void run_commands(const char *text, shell_t *sh);

/*
 * Exécute le fichier path ligne par ligne, comme si chaque ligne était
 * tapée au clavier (sans prompt ni historique). S'arrête sur « quit » ou
 * Ctrl-C. Retourne 0, ou -1 si le fichier ne peut pas être ouvert.
 */
int run_file(const char *path, shell_t *sh);

/* Exécute $HOME/.ocshrc puis ./.ocshrc (s'ils existent ; une seule fois
 * si c'est le même fichier). */
void run_rc_files(shell_t *sh);

#endif
