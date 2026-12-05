/*
 * builtins.c — Commandes internes et alias.
 *
 * Appels système utilisés : chdir() (go), getcwd() (go, path),
 * et setenv() (fonction libc qui modifie l'environnement du processus).
 */
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "builtins.h"
#include "expand.h"
#include "jobs.h"

/* Tableau des variables d'environnement du processus (défini par la libc). */
extern char **environ;

/* ------------------------------------------------------------------ */
/* go : changer de répertoire                                          */
/* ------------------------------------------------------------------ */

/*
 * Appel système : chdir(target).
 * Le noyau garde pour chaque processus son « répertoire courant ».
 * chdir modifie celui du processus QUI L'APPELLE, et lui seul.
 * Si « go » tournait dans un fils (après fork), seul le fils changerait de
 * dossier, puis mourrait : le shell (père) n'aurait pas bougé.
 * C'est pourquoi « go » DOIT être un builtin.
 */
static int change_dir(const char *target, int print_new)
{
    char old[PATH_MAX];
    char now[PATH_MAX];

    /* getcwd : demande au noyau le chemin du répertoire courant. */
    if (getcwd(old, sizeof(old)) == NULL)
        old[0] = '\0'; /* ex. : le dossier courant a été supprimé */

    if (chdir(target) == -1) {
        /* strerror(errno) est évalué AVANT l'appel à fprintf : errno
         * contient donc bien l'erreur de chdir. Équivalent de perror(). */
        fprintf(stderr, "go: %s: %s\n", target, strerror(errno));
        return 1;
    }

    if (old[0] != '\0' && setenv("OLDPWD", old, 1) == -1)
        perror("setenv");
    if (getcwd(now, sizeof(now)) == NULL) {
        perror("getcwd");
        return 1;
    }
    if (setenv("PWD", now, 1) == -1)
        perror("setenv");
    if (print_new)          /* « go - » affiche le dossier atteint, comme cd - */
        printf("%s\n", now);
    return 0;
}

/* go          -> $HOME
 * go -        -> $OLDPWD (dossier précédent)
 * go dossier  -> dossier */
static int bi_go(const command_t *cmd, shell_t *sh)
{
    (void)sh; /* paramètre inutilisé (évite un warning) */
    if (cmd->argc > 2) {
        fprintf(stderr, "go: trop d'arguments\n");
        return 1;
    }
    if (cmd->argc == 1) {
        const char *home = getenv("HOME");
        if (home == NULL) {
            fprintf(stderr, "go: HOME non défini\n");
            return 1;
        }
        return change_dir(home, 0);
    }
    if (strcmp(cmd->argv[1], "-") == 0) {
        const char *old = getenv("OLDPWD");
        if (old == NULL) {
            fprintf(stderr, "go: OLDPWD non défini\n");
            return 1;
        }
        return change_dir(old, 1);
    }
    return change_dir(cmd->argv[1], 0);
}

/* ------------------------------------------------------------------ */
/* quit, path, say, osinfo                                             */
/* ------------------------------------------------------------------ */

/* quit [code] : arrête la boucle du shell. Sans argument, le shell quitte
 * avec le code de la dernière commande (comme exit dans bash). */
static int bi_quit(const command_t *cmd, shell_t *sh)
{
    int code = sh->last_status;
    if (cmd->argc > 1) {
        char *end;
        long value = strtol(cmd->argv[1], &end, 10);
        if (end == cmd->argv[1] || *end != '\0') {
            fprintf(stderr, "quit: %s : argument numérique requis\n",
                    cmd->argv[1]);
            code = 2;
        } else {
            code = (int)(value & 0xFF); /* un code de sortie tient sur 8 bits */
        }
    }
    sh->running = 0; /* main() sortira de la boucle et libérera la mémoire */
    return code;
}

/* path : affiche le répertoire courant (appel système getcwd). */
static int bi_path(const command_t *cmd, shell_t *sh)
{
    (void)cmd;
    (void)sh;
    char buf[PATH_MAX];
    if (getcwd(buf, sizeof(buf)) == NULL) {
        perror("path: getcwd");
        return 1;
    }
    printf("%s\n", buf);
    return 0;
}

/* say mot1 mot2 ... : affiche les mots séparés par un espace. */
static int bi_say(const command_t *cmd, shell_t *sh)
{
    (void)sh;
    for (int i = 1; i < cmd->argc; i++) {
        if (i > 1)
            putchar(' ');
        fputs(cmd->argv[i], stdout);
    }
    putchar('\n');
    return 0;
}

/* past [n] : affiche l'historique numéroté (les n dernières commandes). */
static int bi_past(const command_t *cmd, shell_t *sh)
{
    int n = 0;
    if (cmd->argc > 1) {
        char *end;
        n = (int)strtol(cmd->argv[1], &end, 10);
        if (end == cmd->argv[1] || *end != '\0' || n < 0) {
            fprintf(stderr, "past: %s : nombre attendu\n", cmd->argv[1]);
            return 1;
        }
    }
    hist_print(&sh->hist, n);
    return 0;
}

/* osinfo : affiche le nom du cours (commande ajoutée par le sujet). */
static int bi_osinfo(const command_t *cmd, shell_t *sh)
{
    (void)cmd;
    (void)sh;
    printf("Systèmes d'Exploitation -- UIR/ESIN\n");
    return 0;
}

/* ------------------------------------------------------------------ */
/* export et affectation NOM=valeur                                    */
/* ------------------------------------------------------------------ */

int is_assignment(const char *word)
{
    const char *eq = strchr(word, '=');
    return eq != NULL && is_valid_name(word, (size_t)(eq - word));
}

/*
 * « NOM=valeur » : ajoute/modifie NOM dans l'environnement du shell avec
 * setenv(). L'environnement est copié dans chaque fils par fork() et
 * conservé par execvp() : la variable sera donc visible par toutes les
 * commandes lancées ensuite. Retourne 0, ou 1 si erreur.
 */
int set_variable(const char *word)
{
    if (!is_assignment(word)) {
        fprintf(stderr, "ocsh: « %s » : syntaxe attendue NOM=valeur\n", word);
        return 1;
    }
    const char *eq = strchr(word, '=');
    char *name = strndup(word, (size_t)(eq - word)); /* partie avant '=' */
    if (name == NULL || setenv(name, eq + 1, 1) == -1) {
        perror("setenv");
        free(name);
        return 1;
    }
    free(name);
    return 0;
}

/* export NOM=valeur ... ; sans argument : affiche tout l'environnement. */
static int bi_export(const command_t *cmd, shell_t *sh)
{
    (void)sh;
    if (cmd->argc == 1) {
        for (char **e = environ; *e != NULL; e++)
            printf("%s\n", *e);
        return 0;
    }
    int status = 0;
    for (int i = 1; i < cmd->argc; i++)
        if (set_variable(cmd->argv[i]) != 0)
            status = 1;
    return status;
}

/* ------------------------------------------------------------------ */
/* Tables des builtins et des alias                                    */
/* ------------------------------------------------------------------ */

/* Type « pointeur vers une fonction builtin ». */
typedef int (*builtin_fn)(const command_t *cmd, shell_t *sh);

static int bi_info(const command_t *cmd, shell_t *sh);

static const struct {
    const char *name;
    builtin_fn fn;
    const char *help;
} BUILTINS[] = {
    { "go",     bi_go,     "go [dossier|-]   changer de répertoire (cd)" },
    { "quit",   bi_quit,   "quit [code]      quitter le shell (exit)" },
    { "path",   bi_path,   "path             afficher le répertoire (pwd)" },
    { "say",    bi_say,    "say mots...      afficher du texte (echo)" },
    { "info",   bi_info,   "info             afficher cette aide (help)" },
    { "past",   bi_past,   "past [n]         historique numéroté (history)" },
    { "osinfo", bi_osinfo, "osinfo           afficher le nom du cours" },
    { "jobs",   builtin_jobs, "jobs             lister les tâches" },
    { "fg",     builtin_fg, "fg [n]           tâche n au premier plan" },
    { "bg",     builtin_bg, "bg [n]           relancer la tâche n en fond" },
    { "export", bi_export, "export VAR=val   définir une variable" },
};
#define NB_BUILTINS (sizeof(BUILTINS) / sizeof(BUILTINS[0]))

static const struct {
    const char *alias;
    const char *real;
} ALIASES[] = {
    { "list", "ls" },    { "show", "cat" },  { "copy", "cp" },
    { "move", "mv" },    { "del", "rm" },    { "newdir", "mkdir" },
    { "newfile", "touch" },
};
#define NB_ALIASES (sizeof(ALIASES) / sizeof(ALIASES[0]))

/*
 * info : liste les commandes internes (avec leur aide, tirée du tableau
 * BUILTINS), les alias et la syntaxe des opérateurs. Les tableaux sont
 * parcourus : ajouter un builtin met donc l'aide à jour automatiquement.
 */
static int bi_info(const command_t *cmd, shell_t *sh)
{
    (void)cmd;
    (void)sh;
    printf("Commandes internes :\n");
    for (size_t i = 0; i < NB_BUILTINS; i++)
        printf("  %s\n", BUILTINS[i].help);
    printf("Alias (traduits puis exécutés avec fork + execvp) :\n");
    for (size_t i = 0; i < NB_ALIASES; i++)
        printf("  %-8s -> %s\n", ALIASES[i].alias, ALIASES[i].real);
    printf("Redirections : cmd > fichier, cmd >> fichier, cmd < fichier\n");
    printf("Pipe         : cmd1 -> cmd2 -> cmd3\n");
    printf("Arrière-plan : cmd &\n");
    printf("Variables    : NOM=valeur, $NOM, ${NOM}, $? (dernier code),\n"
           "               $! (PID du dernier &), $$ (PID du shell)\n");
    printf("Guillemets   : '...' littéral, \"...\" avec expansion de $\n");
    printf("Substitution : $(commande) ou `commande` (sortie de la commande)\n");
    printf("Historique   : !! (commande précédente), !n (commande n)\n");
    printf("Commentaire  : # jusqu'à la fin de la ligne\n");
    printf("Séparateurs  : cmd1 ; cmd2   et   cmd1 & cmd2\n");
    printf("Conditions   : if cmd; then ...; else ...; fi\n");
    printf("Boucles      : while cmd; do ...; done   for x in mots; do ...; done\n");
    printf("Script       : ocsh fichier.ocsh\n");
    printf("Tâches       : Ctrl-Z stoppe la commande, puis jobs / fg / bg\n");
    return 0;
}

const char *command_name(size_t i)
{
    if (i < NB_BUILTINS)
        return BUILTINS[i].name;
    if (i < NB_BUILTINS + NB_ALIASES)
        return ALIASES[i - NB_BUILTINS].alias;
    return NULL;
}

int is_builtin(const char *name)
{
    for (size_t i = 0; i < NB_BUILTINS; i++)
        if (strcmp(name, BUILTINS[i].name) == 0)
            return 1;
    return 0;
}

int run_builtin(const command_t *cmd, shell_t *sh)
{
    for (size_t i = 0; i < NB_BUILTINS; i++)
        if (strcmp(cmd->argv[0], BUILTINS[i].name) == 0)
            return BUILTINS[i].fn(cmd, sh);
    return 127; /* impossible si is_builtin() a été vérifié avant */
}

int apply_alias(command_t *cmd)
{
    for (size_t i = 0; i < NB_ALIASES; i++) {
        if (strcmp(cmd->argv[0], ALIASES[i].alias) == 0) {
            char *real = strdup(ALIASES[i].real);
            if (real == NULL) {
                perror("strdup");
                return -1;
            }
            free(cmd->argv[0]);   /* « list » est remplacé par « ls » */
            cmd->argv[0] = real;
            return 0;
        }
    }
    return 0; /* pas un alias : rien à faire */
}
