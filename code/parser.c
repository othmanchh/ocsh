/*
 * parser.c — Découpage d'une ligne en tokens, puis en pipeline.
 *
 * Aucun appel système ici : tout se passe en mode utilisateur (user space).
 * On utilise seulement malloc/realloc/free (fonctions de la libc qui gèrent
 * le tas ; elles ne demandent de la mémoire au noyau que de temps en temps).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"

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
            return -1;
        }
        toks->items = tmp;
        toks->cap = new_cap;
    }
    char *text = copy_text(start, len);
    if (text == NULL)
        return -1;
    toks->items[toks->count].type = type;
    toks->items[toks->count].text = text;
    toks->count++;
    return 0;
}

static void free_tokens(token_list_t *toks)
{
    for (int i = 0; i < toks->count; i++)
        free(toks->items[i].text);
    free(toks->items);
}

/* Découpe la ligne en tokens. Retourne 0, ou -1 si plus de mémoire. */
static int tokenize(const char *line, token_list_t *toks)
{
    const char *p = line;
    while (*p != '\0') {
        if (is_blank(*p)) {                 /* blanc : on le saute */
            p++;
            continue;
        }
        const char *start = p;
        token_type_t type = TOK_WORD;
        if (starts_operator(p)) {           /* opérateur : -> < > >> & */
            p += read_operator(p, &type);
        } else {                            /* mot : jusqu'au blanc/opérateur */
            while (*p != '\0' && !is_blank(*p) && !starts_operator(p))
                p++;
        }
        if (push_token(toks, type, start, (size_t)(p - start)) != 0)
            return -1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Étape 2 : construire la pipeline à partir des tokens                */
/* ------------------------------------------------------------------ */

static int syntax_error(const char *msg)
{
    fprintf(stderr, "ocsh: erreur de syntaxe : %s\n", msg);
    return PARSE_ERR_SYNTAX;
}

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

int parse_line(const char *line, pipeline_t *pl)
{
    memset(pl, 0, sizeof(*pl)); /* pointeurs à NULL, compteurs à 0 */
    token_list_t toks = { NULL, 0, 0 };

    int ret = PARSE_ERR_MEM;
    if (tokenize(line, &toks) == 0)
        ret = build_pipeline(&toks, pl);

    free_tokens(&toks);   /* les tokens ne servent plus : tout est copié */
    if (ret != PARSE_OK)
        free_pipeline(pl);
    return ret;
}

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
    memset(pl, 0, sizeof(*pl));
}
