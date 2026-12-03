/*
 * parser.h — Découpage d'une ligne de commande en mots.
 *
 * Jalon 1 : on découpe simplement sur les espaces et les tabulations.
 * Les opérateurs (->, >, >>, <, &) et les guillemets viendront aux jalons
 * suivants.
 */
#ifndef PARSER_H
#define PARSER_H

/*
 * Une commande simple, par exemple « ls -l /tmp ».
 * argv a exactement le format attendu par execvp() :
 *   argv[0] = "ls", argv[1] = "-l", argv[2] = "/tmp", argv[3] = NULL
 */
typedef struct command {
    char **argv; /* tableau de mots, terminé par NULL                */
    int argc;    /* nombre de mots (sans compter le NULL final)       */
    int cap;     /* nombre de cases allouées dans argv (pour realloc) */
} command_t;

/*
 * Découpe « line » en mots et remplit « cmd ».
 * Retourne 0 si tout va bien, -1 si une allocation mémoire a échoué.
 * Une ligne vide donne cmd->argc == 0.
 * L'appelant doit toujours libérer avec free_command().
 */
int parse_line(const char *line, command_t *cmd);

/* Libère toute la mémoire allouée par parse_line(). */
void free_command(command_t *cmd);

#endif
