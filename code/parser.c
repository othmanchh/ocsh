/*
 * parser.c — Découpage d'une ligne en tokens, puis en pipeline.
 *
 * Aucun appel système ici : tout se passe en mode utilisateur (user space).
 * On utilise seulement malloc/realloc/free (fonctions de la libc qui gèrent
 * le tas ; elles ne demandent de la mémoire au noyau que de temps en temps).
 *
 * Règles de découpage (étape 1) :
 *   - les blancs séparent les mots ; -> < > >> & sont des opérateurs ;
 *   - '...'  : tout est littéral (ni $, ni opérateur, ni blanc spécial) ;
 *   - "..."  : $ est remplacé, mais blancs et opérateurs restent du texte ;
 *   - \x     : hors guillemets, x est pris littéralement ;
 *   - $(cmd) et `cmd` : remplacés par la sortie de cmd ;
 *   - # en début de mot : commentaire jusqu'à la fin de la ligne ;
 *   - $VAR non entre guillemets : la valeur est redécoupée sur les blancs
 *     (comme bash) : avec L="a  b", « say $L » reçoit 2 arguments ;
 *     sauf dans une affectation (X=$L garde « a  b » entier).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"
#include "expand.h"

/* Les différentes sortes de tokens. */
typedef enum {
    TOK_WORD,         /* un mot : nom de commande, argument, fichier */
    TOK_PIPE,         /* -> */
    TOK_BACKGROUND,   /* &  */
    TOK_REDIR_IN,     /* <  */
    TOK_REDIR_OUT,    /* >  */
    TOK_REDIR_APPEND  /* >> */
} token_type_t;

typedef struct {
    token_type_t type;
    char *text;       /* texte du token (copie allouée avec malloc) */
} token_t;

typedef struct {
    token_t *items;
    int count;
    int cap;
} token_list_t;

/*
 * État du découpage. Le mot en cours est construit caractère par caractère
 * dans word (tableau qui grandit), car guillemets et variables font qu'un
 * mot n'est plus un simple morceau de la ligne.
 */
typedef struct {
    token_list_t toks;  /* tokens déjà terminés                          */
    char *word;         /* mot en cours de construction                  */
    size_t len;         /* longueur du mot en cours                      */
    size_t cap;         /* taille allouée de word                        */
    int has_word;       /* 1 si un mot est commencé (même vide : "")     */
    const shell_t *sh;  /* pour $? et $!                                  */
} lexer_t;

/* Affiche « erreur de syntaxe : msg » et retourne PARSE_ERR_SYNTAX. */
static int syntax_error(const char *msg)
{
    fprintf(stderr, "ocsh: erreur de syntaxe : %s\n", msg);
    return PARSE_ERR_SYNTAX;
}

/* ------------------------------------------------------------------ */
/* Étape 1 : tokenize                                                  */
/* ------------------------------------------------------------------ */

/* Vrai si c est un séparateur de mots (espace, tabulation, fin de ligne). */
static int is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/*
 * Vrai si un opérateur commence en p. Un mot s'arrête aussi sur un
 * opérateur : on peut donc écrire « a->b » ou « say hi>f » sans espaces.
 * Pour « - », il faut regarder le caractère SUIVANT : « -l » est un mot,
 * « -> » est le pipe.
 */
static int starts_operator(const char *p)
{
    return p[0] == '<' || p[0] == '>' || p[0] == '&' ||
           (p[0] == '-' && p[1] == '>');
}

/*
 * Reconnaît l'opérateur qui commence en p, remplit *type et retourne sa
 * longueur. On teste les opérateurs de 2 caractères (« -> », « >> ») AVANT
 * celui de 1 caractère (« > ») : sinon « >> » serait lu comme deux « > ».
 */
static size_t read_operator(const char *p, token_type_t *type)
{
    if (p[0] == '-' && p[1] == '>') {
        *type = TOK_PIPE;
        return 2;
    }
    if (p[0] == '>' && p[1] == '>') {
        *type = TOK_REDIR_APPEND;
        return 2;
    }
    if (p[0] == '>')
        *type = TOK_REDIR_OUT;
    else if (p[0] == '<')
        *type = TOK_REDIR_IN;
    else
        *type = TOK_BACKGROUND;
    return 1;
}

/* Copie les len premiers caractères de start dans une nouvelle chaîne. */
static char *copy_text(const char *start, size_t len)
{
    char *s = malloc(len + 1); /* +1 pour le '\0' final */
    if (s == NULL) {
        perror("malloc");
        return NULL;
    }
    memcpy(s, start, len);
    s[len] = '\0';
    return s;
}

/* Ajoute un token à la liste (le tableau double de taille si plein). */
static int push_token(token_list_t *toks, token_type_t type,
                      const char *start, size_t len)
{
    if (toks->count == toks->cap) {
        int new_cap = (toks->cap == 0) ? 8 : toks->cap * 2;
        token_t *tmp = realloc(toks->items, new_cap * sizeof(token_t));
        if (tmp == NULL) {
            perror("realloc");
            return PARSE_ERR_MEM;
        }
        toks->items = tmp;
        toks->cap = new_cap;
    }
    char *text = copy_text(start, len);
    if (text == NULL)
        return PARSE_ERR_MEM;
    toks->items[toks->count].type = type;
    toks->items[toks->count].text = text;
    toks->count++;
    return PARSE_OK;
}

/* Libère le texte de chaque token, puis le tableau. */
static void free_tokens(token_list_t *toks)
{
    for (int i = 0; i < toks->count; i++)
        free(toks->items[i].text);
    free(toks->items);
}

/* Ajoute un caractère au mot en cours (le tampon double si plein). */
static int add_char(lexer_t *lx, char c)
{
    if (lx->len + 1 >= lx->cap) { /* +1 : garder la place du '\0' */
        size_t new_cap = (lx->cap == 0) ? 32 : lx->cap * 2;
        char *tmp = realloc(lx->word, new_cap);
        if (tmp == NULL) {
            perror("realloc");
            return PARSE_ERR_MEM;
        }
        lx->word = tmp;
        lx->cap = new_cap;
    }
    lx->word[lx->len++] = c;
    lx->has_word = 1;
    return PARSE_OK;
}

/* Termine le mot en cours (s'il y en a un) et l'ajoute aux tokens. */
static int end_word(lexer_t *lx)
{
    if (!lx->has_word)
        return PARSE_OK;
    int ret = push_token(&lx->toks, TOK_WORD,
                         lx->len ? lx->word : "", lx->len);
    lx->len = 0;
    lx->has_word = 0;
    return ret;
}

/*
 * Ajoute la valeur d'une variable au mot en cours.
 *   quoted = 1 (entre "...") : la valeur est copiée telle quelle ;
 *   quoted = 0 : chaque blanc de la valeur termine le mot (découpage).
 * Une variable vide non entre guillemets ne crée donc aucun mot.
 */
static int add_value(lexer_t *lx, const char *value, int quoted)
{
    for (const char *v = value; *v != '\0'; v++) {
        int ret = (!quoted && is_blank(*v)) ? end_word(lx) : add_char(lx, *v);
        if (ret != PARSE_OK)
            return ret;
    }
    return PARSE_OK;
}

/*
 * Vrai si le mot en cours commence par « NOM= » et que c'est le premier mot
 * d'une commande : c'est une affectation. Comme dans bash, la valeur n'est
 * alors pas découpée : X=$(wc -l < f) garde les espaces de la sortie.
 */
static int in_assignment(const lexer_t *lx)
{
    const token_list_t *t = &lx->toks;
    int first_word = (t->count == 0 || t->items[t->count - 1].type == TOK_PIPE);
    const char *eq = (lx->len > 0) ? memchr(lx->word, '=', lx->len) : NULL;
    return first_word && eq != NULL &&
           is_valid_name(lx->word, (size_t)(eq - lx->word));
}

/*
 * « $... » ou « `...` » : calcule la valeur (expand.c) puis l'ajoute au
 * mot en cours.
 */
static int read_dollar(lexer_t *lx, const char **pp, int quoted)
{
    char *value;
    int used = (**pp == '`') ? expand_backquote(*pp, lx->sh, &value)
                             : expand_dollar(*pp, lx->sh, &value);
    if (used < 0)
        return used; /* EXPAND_ERR_xxx == PARSE_ERR_xxx */
    if (used == 0) { /* « $ » seul : caractère normal */
        (*pp)++;
        return add_char(lx, '$');
    }
    int ret = add_value(lx, value, quoted || in_assignment(lx));
    free(value);
    *pp += used;
    return ret;
}

/* '...' : copie littérale jusqu'au guillemet fermant. */
static int read_single_quoted(lexer_t *lx, const char **pp)
{
    const char *p = *pp + 1; /* après le ' ouvrant */
    lx->has_word = 1;        /* '' est un mot vide, mais un mot */
    while (*p != '\0' && *p != '\'') {
        if (add_char(lx, *p) != PARSE_OK)
            return PARSE_ERR_MEM;
        p++;
    }
    if (*p != '\'')
        return syntax_error("guillemet simple non fermé");
    *pp = p + 1;
    return PARSE_OK;
}

/* "..." : $ est remplacé ; \ protège seulement $ " \ et ` */
static int read_double_quoted(lexer_t *lx, const char **pp)
{
    const char *p = *pp + 1; /* après le " ouvrant */
    lx->has_word = 1;
    while (*p != '\0' && *p != '"') {
        int ret;
        if (*p == '\\' && p[1] != '\0' && strchr("$\"\\`", p[1]) != NULL) {
            ret = add_char(lx, p[1]);
            p += 2;
        } else if (*p == '$' || *p == '`') {
            ret = read_dollar(lx, &p, 1);
        } else {
            ret = add_char(lx, *p);
            p++;
        }
        if (ret != PARSE_OK)
            return ret;
    }
    if (*p != '"')
        return syntax_error("guillemet double non fermé");
    *pp = p + 1;
    return PARSE_OK;
}

/* Lit un morceau de mot qui commence en *pp et avance *pp. */
static int read_word_part(lexer_t *lx, const char **pp)
{
    const char *p = *pp;
    if (*p == '\'')
        return read_single_quoted(lx, pp);
    if (*p == '"')
        return read_double_quoted(lx, pp);
    if (*p == '$' || *p == '`')
        return read_dollar(lx, pp, 0);
    if (*p == '\\' && p[1] != '\0') { /* \x : x littéral */
        *pp = p + 2;
        return add_char(lx, p[1]);
    }
    *pp = p + 1;
    return add_char(lx, *p);
}

/* Découpe la ligne en tokens (dans lx->toks). */
static int tokenize(const char *line, lexer_t *lx)
{
    const char *p = line;
    int ret = PARSE_OK;
    while (*p != '\0' && ret == PARSE_OK) {
        if (*p == '#' && !lx->has_word) { /* « # » en début de mot :     */
            break;                        /* commentaire jusqu'à la fin  */
        } else if (is_blank(*p)) {        /* blanc : fin du mot en cours */
            ret = end_word(lx);
            p++;
        } else if (starts_operator(p)) {  /* opérateur : -> < > >> & */
            token_type_t type;
            const char *start = p;
            ret = end_word(lx);
            p += read_operator(p, &type);
            if (ret == PARSE_OK)
                ret = push_token(&lx->toks, type, start, (size_t)(p - start));
        } else {                          /* morceau de mot */
            ret = read_word_part(lx, &p);
        }
    }
    if (ret == PARSE_OK)
        ret = end_word(lx);               /* dernier mot de la ligne */
    return ret;
}

/* ------------------------------------------------------------------ */
/* Étape 2 : construire la pipeline à partir des tokens                */
/* ------------------------------------------------------------------ */

/* Ajoute une copie de word à la fin de cmd->argv (terminé par NULL). */
static int add_word(command_t *cmd, const char *word)
{
    /* +2 : une case pour le nouveau mot ET une case pour le NULL final. */
    if (cmd->argc + 2 > cmd->cap) {
        int new_cap = (cmd->cap == 0) ? 8 : cmd->cap * 2;
        char **tmp = realloc(cmd->argv, new_cap * sizeof(char *));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        cmd->argv = tmp;
        cmd->cap = new_cap;
    }
    char *copy = copy_text(word, strlen(word));
    if (copy == NULL)
        return -1;
    cmd->argv[cmd->argc] = copy;
    cmd->argc++;
    cmd->argv[cmd->argc] = NULL; /* execvp exige un tableau terminé par NULL */
    return 0;
}

/* Ajoute une commande vide à la fin de la pipeline. */
static int add_command(pipeline_t *pl)
{
    if (pl->count == pl->cap) {
        int new_cap = (pl->cap == 0) ? 4 : pl->cap * 2;
        command_t *tmp = realloc(pl->cmds, new_cap * sizeof(command_t));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        pl->cmds = tmp;
        pl->cap = new_cap;
    }
    memset(&pl->cmds[pl->count], 0, sizeof(command_t));
    pl->count++;
    return 0;
}

/*
 * Enregistre une redirection. Si la même redirection apparaît deux fois
 * (« say x > a > b »), la dernière gagne : on libère l'ancien nom.
 */
static int set_redirection(command_t *cmd, token_type_t type, const char *file)
{
    char *copy = copy_text(file, strlen(file));
    if (copy == NULL)
        return -1;
    if (type == TOK_REDIR_IN) {
        free(cmd->in_file);
        cmd->in_file = copy;
    } else {
        free(cmd->out_file);
        cmd->out_file = copy;
        cmd->append = (type == TOK_REDIR_APPEND);
    }
    return 0;
}

/*
 * Traite le token n° *i pour la commande en cours (la dernière de pl).
 * Pour une redirection, consomme aussi le nom de fichier (*i avance).
 */
static int handle_token(const token_list_t *toks, int *i, pipeline_t *pl)
{
    const token_t *t = &toks->items[*i];
    command_t *cur = &pl->cmds[pl->count - 1];

    switch (t->type) {
    case TOK_WORD:
        return add_word(cur, t->text) == 0 ? PARSE_OK : PARSE_ERR_MEM;
    case TOK_PIPE:
        if (cur->argc == 0)
            return syntax_error("commande manquante avant « -> »");
        return add_command(pl) == 0 ? PARSE_OK : PARSE_ERR_MEM;
    case TOK_BACKGROUND:
        if (*i != toks->count - 1)
            return syntax_error("« & » doit être à la fin de la ligne");
        pl->background = 1;
        return PARSE_OK;
    default: /* redirection : le token suivant doit être un mot */
        if (*i + 1 >= toks->count || toks->items[*i + 1].type != TOK_WORD) {
            fprintf(stderr, "ocsh: erreur de syntaxe : nom de fichier "
                            "attendu après « %s »\n", t->text);
            return PARSE_ERR_SYNTAX;
        }
        (*i)++; /* le nom de fichier est consommé */
        return set_redirection(cur, t->type, toks->items[*i].text) == 0
                   ? PARSE_OK : PARSE_ERR_MEM;
    }
}

/*
 * Étape 2 : transforme la liste de tokens en pipeline_t. On commence
 * une première commande, puis chaque token est traité par handle_token
 * (« -> » commence la commande suivante). Retourne PARSE_OK ou un code
 * d'erreur ; une commande sans nom (« say a -> », « > f ») est refusée.
 */
static int build_pipeline(const token_list_t *toks, pipeline_t *pl)
{
    if (toks->count == 0)
        return PARSE_OK; /* ligne vide : pipeline vide (count == 0) */
    if (add_command(pl) != 0)
        return PARSE_ERR_MEM;

    for (int i = 0; i < toks->count; i++) {
        int ret = handle_token(toks, &i, pl);
        if (ret != PARSE_OK)
            return ret;
    }
    /* Chaque commande doit avoir un nom : refuse « say a -> », « > f », « & » */
    if (pl->cmds[pl->count - 1].argc == 0)
        return syntax_error("commande manquante");
    return PARSE_OK;
}

int parse_line(const char *line, pipeline_t *pl, const shell_t *sh)
{
    memset(pl, 0, sizeof(*pl)); /* pointeurs à NULL, compteurs à 0 */
    lexer_t lx;
    memset(&lx, 0, sizeof(lx));
    lx.sh = sh;

    int ret = tokenize(line, &lx);
    if (ret == PARSE_OK)
        ret = build_pipeline(&lx.toks, pl);
    if (ret == PARSE_OK && (pl->text = strdup(line)) == NULL) {
        perror("strdup");
        ret = PARSE_ERR_MEM;
    }

    free_tokens(&lx.toks); /* les tokens ne servent plus : tout est copié */
    free(lx.word);
    if (ret != PARSE_OK)
        free_pipeline(pl);
    return ret;
}

/* Libère les mots de argv, le tableau argv et les noms de fichiers. */
static void free_command(command_t *cmd)
{
    for (int i = 0; i < cmd->argc; i++)
        free(cmd->argv[i]);
    free(cmd->argv); /* free(NULL) est autorisé : rien à faire si vide */
    free(cmd->in_file);
    free(cmd->out_file);
}

void free_pipeline(pipeline_t *pl)
{
    for (int i = 0; i < pl->count; i++)
        free_command(&pl->cmds[i]);
    free(pl->cmds);
    free(pl->text);
    memset(pl, 0, sizeof(*pl));
}
