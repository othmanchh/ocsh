/*
 * expand.c — Calcul de la valeur des variables.
 *
 * $(cmd) et `cmd` sont exécutées par capture_output() (exec.c).
 *
 * Toutes les variables de ocsh sont des variables d'ENVIRONNEMENT :
 * getenv() lit le tableau environ du processus (aucun appel système, c'est
 * de la mémoire du processus). Comme fork() copie ce tableau et execvp()
 * le transmet au nouveau programme, chaque variable est aussi visible par
 * les commandes lancées.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "expand.h"
#include "exec.h"

/* Premier caractère d'un nom de variable : lettre ou '_'. */
static int is_name_start(char c)
{
    return isalpha((unsigned char)c) || c == '_';
}

/* Caractère suivant d'un nom de variable : lettre, chiffre ou '_'. */
static int is_name_char(char c)
{
    return isalnum((unsigned char)c) || c == '_';
}

int is_valid_name(const char *s, size_t len)
{
    if (len == 0 || !is_name_start(s[0]))
        return 0;
    for (size_t i = 1; i < len; i++)
        if (!is_name_char(s[i]))
            return 0;
    return 1;
}

/* Copie allouée de s ; une variable non définie (NULL) donne "". */
static char *copy_or_empty(const char *s)
{
    char *copy = strdup(s != NULL ? s : "");
    if (copy == NULL)
        perror("strdup");
    return copy;
}

/* Nombre -> chaîne allouée (pour $?, $!, $$). */
static char *number_to_string(long n)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%ld", n);
    return copy_or_empty(buf);
}

/* Valeur de la variable dont le nom fait len caractères à partir de name. */
static char *lookup(const char *name, size_t len)
{
    char *key = strndup(name, len); /* getenv veut une chaîne terminée */
    if (key == NULL) {
        perror("strndup");
        return NULL;
    }
    char *value = copy_or_empty(getenv(key));
    free(key);
    return value;
}

/* « ${NOM} » : p pointe sur le « $ ». */
static int expand_braces(const char *p, char **value)
{
    const char *name = p + 2;            /* après « ${ » */
    const char *end = strchr(name, '}');
    if (end == NULL) {
        fprintf(stderr, "ocsh: erreur de syntaxe : « ${ » sans « } »\n");
        return EXPAND_ERR_SYNTAX;
    }
    size_t len = (size_t)(end - name);
    if (!is_valid_name(name, len)) {
        fprintf(stderr, "ocsh: ${%.*s} : nom de variable invalide\n",
                (int)len, name);
        return EXPAND_ERR_SYNTAX;
    }
    *value = lookup(name, len);
    return *value ? (int)(len + 3) : EXPAND_ERR_MEM; /* $ { nom } */
}

/*
 * Cherche la « ) » qui ferme le « $( » : on compte les parenthèses pour
 * accepter $(say $(path)), et on ignore celles entre guillemets.
 */
const char *find_closing_paren(const char *p)
{
    int depth = 1;
    char quote = 0;
    for (; *p != '\0'; p++) {
        if (quote != 0) {
            if (*p == quote)
                quote = 0;         /* fin de la zone entre guillemets */
        } else if (*p == '\'' || *p == '"') {
            quote = *p;
        } else if (*p == '(') {
            depth++;
        } else if (*p == ')' && --depth == 0) {
            return p;
        }
    }
    return NULL;
}

/* Exécute la commande [start, end) et met sa sortie dans *value. */
static int substitute(const char *start, const char *end, const shell_t *sh,
                      char **value)
{
    char *cmdline = strndup(start, (size_t)(end - start));
    if (cmdline == NULL) {
        perror("strndup");
        return EXPAND_ERR_MEM;
    }
    *value = capture_output(cmdline, sh);
    free(cmdline);
    return (*value != NULL) ? 0 : EXPAND_ERR_MEM;
}

/* « $(commande) » : p pointe sur le « $ ». */
static int expand_command(const char *p, const shell_t *sh, char **value)
{
    const char *end = find_closing_paren(p + 2);
    if (end == NULL) {
        fprintf(stderr, "ocsh: erreur de syntaxe : « $( » sans « ) »\n");
        return EXPAND_ERR_SYNTAX;
    }
    int ret = substitute(p + 2, end, sh, value);
    return (ret < 0) ? ret : (int)(end - p + 1);
}

int expand_backquote(const char *p, const shell_t *sh, char **value)
{
    const char *end = strchr(p + 1, '`');
    if (end == NULL) {
        fprintf(stderr, "ocsh: erreur de syntaxe : « ` » non fermé\n");
        return EXPAND_ERR_SYNTAX;
    }
    int ret = substitute(p + 1, end, sh, value);
    return (ret < 0) ? ret : (int)(end - p + 1);
}

int expand_dollar(const char *p, const shell_t *sh, char **value)
{
    char c = p[1]; /* le caractère après « $ » */
    int used = 2;  /* « $? », « $! », « $$ » font 2 caractères */

    *value = NULL;
    if (c == '?') {                        /* code de la dernière commande */
        *value = number_to_string(sh->last_status);
    } else if (c == '!') {                 /* PID du dernier « & »       */
        *value = (sh->last_bg_pid > 0) ? number_to_string(sh->last_bg_pid)
                                       : copy_or_empty(NULL);
    } else if (c == '$') {                 /* PID du shell (getpid)      */
        *value = number_to_string((long)getpid());
    } else if (c == '{') {
        return expand_braces(p, value);
    } else if (c == '(') {                 /* $(commande)                */
        return expand_command(p, sh, value);
    } else if (is_name_start(c)) {         /* $NOM : le plus long nom    */
        size_t len = 1;
        while (is_name_char(p[1 + len]))
            len++;
        *value = lookup(p + 1, len);
        used = (int)(len + 1);
    } else {
        return 0;                          /* « $ » tout seul : littéral */
    }
    return (*value != NULL) ? used : EXPAND_ERR_MEM;
}
