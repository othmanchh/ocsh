/*
 * script.c — Découpage des lignes en instructions, blocs, fichiers.
 * Appels système : open (avec O_CLOEXEC), stat, read (via getline).
 *
 * Une ligne peut contenir plusieurs instructions séparées par « ; » ou
 * « & » (le « & » reste avec l'instruction de gauche) :
 *     sleep 5 & say a; say b    ->   [sleep 5 &] [say a] [say b]
 * Les mots-clés then, do, else, if, while sont détachés de la commande
 * qui les suit :   do say $x   ->   [do] [say $x]
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "script.h"
#include "control.h"
#include "expand.h"
#include "signals.h"

/* Vrai si c est un blanc (espace, tabulation, fin de ligne). */
static int is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/* ------------------------------------------------------------------ */
/* Instructions en attente                                             */
/* ------------------------------------------------------------------ */

/* Ajoute une copie de [start, end) aux instructions en attente. */
static int push_stmt(script_t *sc, const char *start, const char *end)
{
    if (sc->count == sc->cap) {
        int new_cap = (sc->cap == 0) ? 8 : sc->cap * 2;
        char **tmp = realloc(sc->stmts, new_cap * sizeof(char *));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        sc->stmts = tmp;
        sc->cap = new_cap;
    }
    char *copy = strndup(start, (size_t)(end - start));
    if (copy == NULL) {
        perror("strndup");
        return -1;
    }
    sc->stmts[sc->count++] = copy;
    return 0;
}

/* Met à jour la profondeur des blocs. Retourne -1 si un « fi » ou un
 * « done » ferme un bloc qui n'a jamais été ouvert. */
static int update_depth(script_t *sc, const char *stmt)
{
    if (starts_with_keyword(stmt, "if") || starts_with_keyword(stmt, "while")
        || starts_with_keyword(stmt, "for"))
        sc->depth++;
    else if (starts_with_keyword(stmt, "fi") ||
             starts_with_keyword(stmt, "done"))
        sc->depth--;
    if (sc->depth < 0) {
        fprintf(stderr, "ocsh: erreur de syntaxe : « %s » inattendu\n", stmt);
        return -1;
    }
    return 0;
}

/*
 * Ajoute le morceau [start, end) : retire les blancs autour, détache un
 * éventuel mot-clé de tête (if, while, then, do, else), puis recommence
 * sur le reste (« then if x » -> [then] [if] [x]).
 */
static int add_piece(script_t *sc, const char *start, const char *end)
{
    static const char *const heads[] = { "if", "while", "then", "do", "else" };

    while (start < end && is_blank(*start))
        start++;
    while (end > start && is_blank(end[-1]))
        end--;
    if (start == end)
        return 0; /* morceau vide (ex. « ;; ») */

    for (size_t i = 0; i < sizeof(heads) / sizeof(heads[0]); i++) {
        size_t len = strlen(heads[i]);
        if ((size_t)(end - start) > len && strncmp(start, heads[i], len) == 0
            && is_blank(start[len])) {
            if (push_stmt(sc, start, start + len) != 0 ||
                update_depth(sc, sc->stmts[sc->count - 1]) != 0)
                return -1;
            return add_piece(sc, start + len, end);
        }
    }
    if (push_stmt(sc, start, end) != 0)
        return -1;
    return update_depth(sc, sc->stmts[sc->count - 1]);
}

/* ------------------------------------------------------------------ */
/* Découpage d'une ligne sur « ; » et « & »                            */
/* ------------------------------------------------------------------ */

/*
 * Dans '...', "...", $(...), `...` et après \, les caractères « ; », « & »
 * et « # » ne sont pas des séparateurs : on saute ces zones en entier.
 * Chaque fonction reçoit p sur le premier caractère de la zone et renvoie
 * la position juste après, ou NULL si la zone n'est jamais fermée.
 */
static const char *skip_protected(const char *p);

/* Vrai si une zone protégée ('...', "...", `...`, \x ou $(...))
 * commence en p. */
static int is_protected_start(const char *p)
{
    return *p == '\'' || *p == '"' || *p == '`' || *p == '\\' ||
           (*p == '$' && p[1] == '(');
}

/* "..." : peut contenir \" et des $(...) ou `...` */
static const char *skip_double_quoted(const char *p)
{
    p++; /* après le " ouvrant */
    while (*p != '\0' && *p != '"') {
        if (*p == '\\' && p[1] != '\0') {
            p += 2;
        } else if ((*p == '$' && p[1] == '(') || *p == '`') {
            p = skip_protected(p);
            if (p == NULL)
                return NULL;
        } else {
            p++;
        }
    }
    return (*p == '"') ? p + 1 : NULL;
}

/* Saute la zone protégée qui commence en p (voir le commentaire plus
 * haut) ; retourne la position juste après, ou NULL si non fermée. */
static const char *skip_protected(const char *p)
{
    const char *end;
    if (*p == '"')
        return skip_double_quoted(p);
    if (*p == '\\')                        /* \x : 2 caractères */
        return (p[1] != '\0') ? p + 2 : p + 1;
    if (*p == '$')                         /* $( ... ) */
        end = find_closing_paren(p + 2);
    else                                   /* '...' ou `...` */
        end = strchr(p + 1, *p);
    return (end != NULL) ? end + 1 : NULL;
}

/*
 * ocsh ne gère ni « && », ni « || », ni le pipe « | » de bash (son pipe
 * s'écrit « -> »). Plutôt que de les interpréter de travers (« false &&
 * say oui » lancerait « false & » puis « say oui »), la ligne est refusée
 * avec un message clair. Retourne toujours -1.
 */
static int unsupported_operator(const char *p)
{
    if (p[0] == '|' && p[1] != '|')
        fprintf(stderr, "ocsh: erreur de syntaxe : « | » n'est pas un "
                        "opérateur de ocsh (le pipe s'écrit « -> »)\n");
    else
        fprintf(stderr, "ocsh: erreur de syntaxe : « %.2s » n'est pas géré "
                        "par ocsh (utiliser if ... then ... fi)\n", p);
    return -1;
}

/* Découpe la ligne en morceaux et les ajoute (add_piece). */
static int split_line(script_t *sc, const char *line)
{
    const char *start = line;
    const char *p = line;
    while (*p != '\0') {
        if (is_protected_start(p)) {
            const char *next = skip_protected(p);
            if (next == NULL) {          /* guillemet non fermé : tout le */
                p += strlen(p);          /* reste ira à run_line, qui     */
                break;                   /* signalera l'erreur            */
            }
            p = next;
        } else if (*p == '#' && (p == line || is_blank(p[-1]))) {
            break;                       /* commentaire : fin de la ligne */
        } else if (*p == '|' || (*p == '&' && p[1] == '&')) {
            return unsupported_operator(p); /* | || && : refusés */
        } else if (*p == ';' || *p == '&') {
            const char *end = (*p == '&') ? p + 1 : p; /* garder le & */
            if (add_piece(sc, start, end) != 0)
                return -1;
            p++;
            start = p;
        } else {
            p++;
        }
    }
    return add_piece(sc, start, p);
}

/* ------------------------------------------------------------------ */
/* Interface                                                           */
/* ------------------------------------------------------------------ */

void script_clear(script_t *sc)
{
    for (int i = 0; i < sc->count; i++)
        free(sc->stmts[i]);
    sc->count = 0;
    sc->depth = 0;
}

int script_pending(const script_t *sc)
{
    return sc->depth > 0;
}

void script_feed(script_t *sc, const char *line, shell_t *sh)
{
    if (split_line(sc, line) != 0) {
        sh->last_status = 2;
        script_clear(sc);
        return;
    }
    if (sc->depth == 0 && sc->count > 0) { /* tout est fermé : on exécute */
        control_run(sc->stmts, sc->count, sh);
        script_clear(sc);
    }
}

void script_finish(script_t *sc, shell_t *sh)
{
    if (sc->depth > 0) {
        fprintf(stderr, "ocsh: erreur de syntaxe : fin du texte avant "
                        "« fi » ou « done »\n");
        sh->last_status = 2;
    }
    script_clear(sc);
    free(sc->stmts);
    sc->stmts = NULL;
    sc->cap = 0;
}

void run_commands(const char *text, shell_t *sh)
{
    script_t sc = { NULL, 0, 0, 0 };
    script_feed(&sc, text, sh);
    script_finish(&sc, sh);
}

/* ------------------------------------------------------------------ */
/* Fichiers                                                            */
/* ------------------------------------------------------------------ */

/*
 * open(path, O_RDONLY | O_CLOEXEC) : O_CLOEXEC (« close on exec ») demande
 * au noyau de fermer AUTOMATIQUEMENT ce descripteur lors d'un execvp.
 * Sans lui, toutes les commandes lancées depuis le fichier hériteraient
 * d'un descripteur ouvert sur ce fichier (fuite de descripteur).
 * fdopen() « habille » ensuite le descripteur d'un FILE* pour getline.
 */
static FILE *open_script(const char *path)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd == -1)
        return NULL;
    FILE *f = fdopen(fd, "r");
    if (f == NULL) {
        perror("fdopen");
        close(fd);
    }
    return f;
}

int run_file(const char *path, shell_t *sh)
{
    FILE *f = open_script(path);
    if (f == NULL)
        return -1;

    script_t sc = { NULL, 0, 0, 0 };
    char *line = NULL;
    size_t cap = 0;
    g_sigint_received = 0;
    while (sh->running && !g_sigint_received &&
           getline(&line, &cap, f) != -1)
        script_feed(&sc, line, sh); /* le '\n' final est un blanc */
    script_finish(&sc, sh);

    free(line);
    fclose(f); /* ferme aussi le descripteur */
    return 0;
}

/*
 * Exécute path s'il existe. *info reçoit son identité (périphérique +
 * numéro d'inode, via stat) pour reconnaître le même fichier plus tard.
 */
static int run_rc(const char *path, shell_t *sh, struct stat *info)
{
    if (stat(path, info) == -1)
        return 0; /* pas de fichier : rien à faire */
    if (run_file(path, sh) == -1) {
        perror(path);
        return 0;
    }
    return 1;
}

void run_rc_files(shell_t *sh)
{
    struct stat home_info;
    struct stat local_info;
    int home_done = 0;

    const char *home = getenv("HOME");
    if (home != NULL) {
        char path[4096];
        snprintf(path, sizeof(path), "%s/.ocshrc", home);
        home_done = run_rc(path, sh, &home_info);
    }
    /* ./.ocshrc, sauf si c'est le même fichier (on est dans $HOME). */
    if (!sh->running || stat(".ocshrc", &local_info) == -1)
        return;
    if (home_done && local_info.st_dev == home_info.st_dev &&
        local_info.st_ino == home_info.st_ino)
        return;
    run_rc(".ocshrc", sh, &local_info);
}
