/*
 * control.c — if / while / for : construction d'un arbre puis exécution.
 *
 * Aucun appel système direct ici : chaque commande simple est exécutée par
 * run_line() (exec.c), donc par fork/execvp/waitpid ou par un builtin.
 * La « condition » d'un if ou d'un while est une commande : elle est vraie
 * si son code de retour ($?) vaut 0.
 *
 *   if C; then A; else B; fi    ->  noeud IF    { cond = C, body = A, else_body = B }
 *   while C; do A; done         ->  noeud WHILE { cond = C, body = A }
 *   for x in m1 m2; do A; done  ->  noeud FOR   { var = x, words = "m1 m2", body = A }
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "control.h"
#include "exec.h"
#include "expand.h"
#include "parser.h"
#include "signals.h"

typedef enum { NODE_CMD, NODE_IF, NODE_WHILE, NODE_FOR } node_type_t;

struct node;

typedef struct {
    struct node **items;
    int count;
    int cap;
} node_list_t;

typedef struct node {
    node_type_t type;
    const char *text;      /* CMD : la commande ; FOR : les mots après « in » */
    char *var;             /* FOR : nom de la variable (copie allouée)       */
    node_list_t cond;      /* IF, WHILE : la condition                        */
    node_list_t body;      /* IF : branche then ; WHILE, FOR : le corps       */
    node_list_t else_body; /* IF : branche else (peut être vide)              */
} node_t;

/* Position de lecture dans le tableau d'instructions. */
typedef struct {
    char **st;
    int n;
    int i;
} cursor_t;

static int parse_node(cursor_t *c, node_t **out);
static void free_list(node_list_t *l);

/* ------------------------------------------------------------------ */
/* Outils                                                              */
/* ------------------------------------------------------------------ */

/* Vrai si c est un espace ou une tabulation. */
static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

int starts_with_keyword(const char *stmt, const char *kw)
{
    size_t len = strlen(kw);
    return strncmp(stmt, kw, len) == 0 &&
           (stmt[len] == '\0' || is_blank(stmt[len]));
}

/* Affiche « erreur de syntaxe : msg word » et retourne -1 (échec). */
static int syntax_error(const char *msg, const char *word)
{
    fprintf(stderr, "ocsh: erreur de syntaxe : %s%s%s\n", msg,
            word ? " " : "", word ? word : "");
    return -1;
}

/* Ajoute un noeud à la fin d'une liste (le tableau double si plein). */
static int list_add(node_list_t *l, node_t *node)
{
    if (l->count == l->cap) {
        int new_cap = (l->cap == 0) ? 4 : l->cap * 2;
        node_t **tmp = realloc(l->items, new_cap * sizeof(node_t *));
        if (tmp == NULL) {
            perror("realloc");
            return -1;
        }
        l->items = tmp;
        l->cap = new_cap;
    }
    l->items[l->count++] = node;
    return 0;
}

/* Libère un noeud et, récursivement, toutes ses sous-listes. */
static void free_node(node_t *node)
{
    if (node == NULL)
        return;
    free(node->var);
    free_list(&node->cond);
    free_list(&node->body);
    free_list(&node->else_body);
    free(node);
}

/* Libère tous les noeuds d'une liste, puis le tableau lui-même. */
static void free_list(node_list_t *l)
{
    for (int i = 0; i < l->count; i++)
        free_node(l->items[i]);
    free(l->items);
}

/* ------------------------------------------------------------------ */
/* Construction de l'arbre (analyse « descendante récursive »)         */
/* ------------------------------------------------------------------ */

/* Vrai si l'instruction courante est le mot-clé kw. */
static int at_keyword(const cursor_t *c, const char *kw)
{
    return kw != NULL && c->i < c->n && starts_with_keyword(c->st[c->i], kw);
}

/* Consomme le mot-clé kw, ou erreur s'il n'est pas là. */
static int expect(cursor_t *c, const char *kw)
{
    if (!at_keyword(c, kw))
        return syntax_error("mot-clé attendu :", kw);
    c->i++;
    return 0;
}

/*
 * Lit des instructions et les ajoute à l'arbre jusqu'au mot-clé stop1 ou
 * stop2 (non consommé). stop1 == NULL : jusqu'à la fin.
 */
static int parse_list(cursor_t *c, node_list_t *l, const char *stop1,
                      const char *stop2)
{
    while (c->i < c->n) {
        if (at_keyword(c, stop1) || at_keyword(c, stop2))
            return 0;
        node_t *node;
        if (parse_node(c, &node) != 0 || list_add(l, node) != 0) {
            free_node(node);
            return -1;
        }
    }
    if (stop1 != NULL)
        return syntax_error("fin inattendue, mot-clé attendu :", stop1);
    return 0;
}

/* if COND then LISTE [else LISTE] fi  (« if » déjà consommé) */
static int parse_if(cursor_t *c, node_t *node)
{
    node->type = NODE_IF;
    if (parse_list(c, &node->cond, "then", NULL) || expect(c, "then") ||
        parse_list(c, &node->body, "else", "fi"))
        return -1;
    if (at_keyword(c, "else")) {
        c->i++;
        if (parse_list(c, &node->else_body, "fi", NULL))
            return -1;
    }
    return expect(c, "fi");
}

/* while COND do LISTE done  (« while » déjà consommé) */
static int parse_while(cursor_t *c, node_t *node)
{
    node->type = NODE_WHILE;
    if (parse_list(c, &node->cond, "do", NULL) || expect(c, "do") ||
        parse_list(c, &node->body, "done", NULL))
        return -1;
    return expect(c, "done");
}

/* for VAR in MOTS... do LISTE done  (stmt = « for VAR in MOTS... ») */
static int parse_for(cursor_t *c, node_t *node, const char *stmt)
{
    node->type = NODE_FOR;
    const char *p = stmt + 3;               /* après « for » */
    while (is_blank(*p))
        p++;
    const char *name = p;
    while (*p != '\0' && !is_blank(*p))
        p++;
    if (!is_valid_name(name, (size_t)(p - name)))
        return syntax_error("nom de variable invalide après", "for");
    node->var = strndup(name, (size_t)(p - name));
    if (node->var == NULL)
        return -1;
    while (is_blank(*p))
        p++;
    if (!starts_with_keyword(p, "in"))
        return syntax_error("« in » attendu après", "for VAR");
    node->text = p + 2;                     /* les mots après « in » */
    c->i++;
    if (expect(c, "do") || parse_list(c, &node->body, "done", NULL))
        return -1;
    return expect(c, "done");
}

/* Un mot-clé qui ne peut pas commencer une instruction. */
static int is_misplaced_keyword(const char *stmt)
{
    static const char *const words[] = { "then", "else", "fi", "do", "done" };
    for (size_t i = 0; i < sizeof(words) / sizeof(words[0]); i++)
        if (starts_with_keyword(stmt, words[i]))
            return 1;
    return 0;
}

/* Lit UNE instruction (simple ou bloc complet) en position c->i. */
static int parse_node(cursor_t *c, node_t **out)
{
    const char *stmt = c->st[c->i];
    node_t *node = calloc(1, sizeof(node_t)); /* tout à zéro / NULL */
    *out = node;
    if (node == NULL) {
        perror("calloc");
        return -1;
    }
    if (is_misplaced_keyword(stmt))
        return syntax_error("mot-clé inattendu :", stmt);
    if (starts_with_keyword(stmt, "for"))
        return parse_for(c, node, stmt);
    c->i++;
    if (strcmp(stmt, "if") == 0)
        return parse_if(c, node);
    if (strcmp(stmt, "while") == 0)
        return parse_while(c, node);
    node->type = NODE_CMD;                  /* commande ordinaire */
    node->text = stmt;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Exécution de l'arbre                                                */
/* ------------------------------------------------------------------ */

static void exec_list(const node_list_t *l, shell_t *sh);

/* Ctrl-C ou « quit » doivent arrêter les boucles et les blocs. */
static int must_stop(const shell_t *sh)
{
    return !sh->running || g_sigint_received;
}

/*
 * if : exécute la condition ; si son code de retour vaut 0 (« vrai »),
 * exécute la branche then, sinon la branche else (si elle existe).
 */
static void exec_if(const node_t *node, shell_t *sh)
{
    exec_list(&node->cond, sh);
    if (must_stop(sh))
        return;
    if (sh->last_status == 0)
        exec_list(&node->body, sh);
    else if (node->else_body.count > 0)
        exec_list(&node->else_body, sh);
    else
        sh->last_status = 0; /* comme bash : aucun bloc exécuté -> 0 */
}

/*
 * while : répète « condition puis corps » tant que la condition réussit
 * (code 0). S'arrête aussi sur Ctrl-C ou quit (must_stop). Le code final
 * est celui de la dernière commande du corps.
 */
static void exec_while(const node_t *node, shell_t *sh)
{
    int status = 0;
    for (;;) {
        exec_list(&node->cond, sh);
        if (must_stop(sh) || sh->last_status != 0)
            break;
        exec_list(&node->body, sh);
        status = sh->last_status;
        if (must_stop(sh))
            return;
    }
    if (!must_stop(sh))
        sh->last_status = status; /* code de la dernière commande du corps */
}

/*
 * Les mots de « for x in ... » sont découpés et remplacés ($VAR, $(cmd),
 * guillemets) exactement comme les arguments d'une commande : on réutilise
 * donc parse_line() et on lit argv.
 */
static void exec_for(const node_t *node, shell_t *sh)
{
    pipeline_t pl;
    if (parse_line(node->text, &pl, sh) != PARSE_OK) {
        sh->last_status = 2;
        return;
    }
    int status = 0;
    const command_t *words = (pl.count > 0) ? &pl.cmds[0] : NULL;
    for (int i = 0; words != NULL && i < words->argc; i++) {
        if (setenv(node->var, words->argv[i], 1) == -1) {
            perror("setenv");
            break;
        }
        exec_list(&node->body, sh);
        status = sh->last_status;
        if (must_stop(sh))
            break;
    }
    free_pipeline(&pl);
    if (!must_stop(sh))
        sh->last_status = status;
}

/*
 * Exécute les noeuds d'une liste dans l'ordre. Une commande simple passe
 * par run_line : ses $VAR sont donc développées AU MOMENT où elle
 * s'exécute (après les affectations qui la précèdent).
 */
static void exec_list(const node_list_t *l, shell_t *sh)
{
    for (int i = 0; i < l->count && !must_stop(sh); i++) {
        const node_t *node = l->items[i];
        switch (node->type) {
        case NODE_CMD:
            run_line(node->text, sh);
            /* Commande tuée par Ctrl-C (code 130) : on fait comme si le
             * shell avait reçu Ctrl-C lui-même (avec le job control, seule
             * la commande au premier plan reçoit le signal). */
            if (sh->last_status == 128 + SIGINT)
                g_sigint_received = 1;
            break;
        case NODE_IF:    exec_if(node, sh);        break;
        case NODE_WHILE: exec_while(node, sh);     break;
        case NODE_FOR:   exec_for(node, sh);       break;
        }
    }
}

void control_run(char **stmts, int count, shell_t *sh)
{
    cursor_t c = { stmts, count, 0 };
    node_list_t root = { NULL, 0, 0 };

    if (parse_list(&c, &root, NULL, NULL) != 0)
        sh->last_status = 2;   /* erreur de syntaxe : on n'exécute rien */
    else
        exec_list(&root, sh);
    free_list(&root);
}
