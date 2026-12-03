/*
 * parser.h — Découpage d'une ligne de commande.
 *
 * Deux étapes :
 *   1. tokenize : la ligne devient une liste de « tokens » (mots et
 *      opérateurs). Ex. : say hi>f.txt  ->  [say] [hi] [>] [f.txt]
 *   2. build    : les tokens deviennent une command_t (argv + redirections).
 *
 * Jalon 2 : opérateurs <, >, >>. Les pipes (->), & et les guillemets
 * viendront aux jalons suivants.
 */
#ifndef PARSER_H
#define PARSER_H

/* Codes de retour de parse_line() */
#define PARSE_OK          0
#define PARSE_ERR_MEM    -1 /* malloc a échoué                     */
#define PARSE_ERR_SYNTAX -2 /* ex. : « > » sans nom de fichier après */

/*
 * Une commande simple, par exemple « wc -l < in.txt > out.txt ».
 * argv a exactement le format attendu par execvp() :
 *   argv[0] = "wc", argv[1] = "-l", argv[2] = NULL
 */
typedef struct command {
    char **argv;    /* tableau de mots, terminé par NULL                */
    int argc;       /* nombre de mots (sans compter le NULL final)       */
    int cap;        /* nombre de cases allouées dans argv (pour realloc) */
    char *in_file;  /* fichier après « < », ou NULL                      */
    char *out_file; /* fichier après « > » ou « >> », ou NULL            */
    int append;     /* 1 pour « >> » (ajout), 0 pour « > » (écrasement)  */
} command_t;

/*
 * Analyse « line » et remplit « cmd ». Retourne PARSE_OK, PARSE_ERR_MEM
 * ou PARSE_ERR_SYNTAX (le message d'erreur est déjà affiché).
 * En cas de succès, l'appelant doit libérer avec free_command().
 */
int parse_line(const char *line, command_t *cmd);

/* Libère toute la mémoire de cmd (argv, mots, noms de fichiers). */
void free_command(command_t *cmd);

#endif
