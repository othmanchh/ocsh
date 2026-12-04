/*
 * parser.h — Découpage d'une ligne de commande.
 *
 * Deux étapes :
 *   1. tokenize : la ligne devient une liste de « tokens » (mots et
 *      opérateurs). Ex. : show f->wc -l>out  ->  [show] [f] [->] [wc] [-l] [>] [out]
 *   2. build    : les tokens deviennent une pipeline_t, c'est-à-dire une
 *      suite de commandes (argv + redirections) reliées par des tubes.
 *
 * Opérateurs reconnus : ->  <  >  >>  &
 * Guillemets '...' et "...", antislash \, variables $VAR ${VAR} $? $! $$.
 */
#ifndef PARSER_H
#define PARSER_H

#include "shell.h"

/* Codes de retour de parse_line() */
#define PARSE_OK          0
#define PARSE_ERR_MEM    -1 /* malloc a échoué                       */
#define PARSE_ERR_SYNTAX -2 /* ex. : « > » sans fichier, « -> » en tête */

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
 * Une ligne complète : « a -> b -> c & ».
 * count == 0 signifie ligne vide.
 */
typedef struct pipeline {
    command_t *cmds; /* cmds[0] -> cmds[1] -> ... -> cmds[count-1]   */
    int count;       /* nombre de commandes                           */
    int cap;         /* nombre de cases allouées dans cmds            */
    int background;  /* 1 si la ligne se termine par « & »            */
    char *text;      /* copie de la ligne (affichée par « jobs »)     */
} pipeline_t;

/*
 * Analyse « line » et remplit « pl ». Les variables sont remplacées
 * pendant l'analyse (sh fournit $? et $!). Retourne PARSE_OK, PARSE_ERR_MEM
 * ou PARSE_ERR_SYNTAX (le message d'erreur est déjà affiché).
 * En cas de succès, l'appelant doit libérer avec free_pipeline().
 */
int parse_line(const char *line, pipeline_t *pl, const shell_t *sh);

/* Libère toute la mémoire de pl (toutes les commandes). */
void free_pipeline(pipeline_t *pl);

#endif
