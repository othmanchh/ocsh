/*
 * input.c — Lecture d'une ligne : readline (si disponible) ou getline.
 *
 * Dans les deux cas, la lecture finit par l'appel système read() sur le
 * descripteur 0. readline met en plus le terminal en mode « non canonique »
 * (il reçoit chaque touche, au lieu d'une ligne entière) pour pouvoir
 * gérer les flèches et Tab.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "input.h"
#include "signals.h"

#ifdef USE_READLINE
#include <readline/readline.h>
#include <readline/history.h>
#include "builtins.h"
#endif

/* Retire le '\n' final laissé par getline(). */
static void strip_newline(char *line)
{
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] == '\n')
        line[len - 1] = '\0';
}

/* Version sans readline : getline lit une ligne de n'importe quelle
 * longueur (le tampon est alloué et agrandi avec realloc). */
static int read_with_getline(char **line, int interactive,
                             const char *prompt)
{
    size_t cap = 0;
    *line = NULL;
    if (interactive) {
        fputs(prompt, stdout);
        fflush(stdout); /* le prompt n'a pas de '\n' : forcer l'affichage */
    }
    if (getline(line, &cap, stdin) != -1) {
        strip_newline(*line);
        return 1;
    }
    free(*line);
    *line = NULL;
    if (g_sigint_received) {
        /* Ctrl-C : le handler de SIGINT a interrompu read() (EINTR, car
         * pas de SA_RESTART). On efface l'erreur et on recommence. */
        clearerr(stdin);
        putchar('\n');
        return 0;
    }
    if (ferror(stdin))
        perror("getline");     /* vraie erreur de lecture */
    else if (interactive)
        putchar('\n');         /* Ctrl-D : passer à la ligne */
    return -1;
}

#ifdef USE_READLINE
/* ------------------------------------------------------------------ */
/* Version readline                                                    */
/* ------------------------------------------------------------------ */

/*
 * Appelée par readline quand son read() a été interrompu par un signal
 * (EINTR). Contrairement au handler de SIGINT, cette fonction tourne dans
 * le déroulement normal du programme : on peut y appeler readline sans
 * danger. Si c'est Ctrl-C : on abandonne la saisie et on réaffiche un
 * prompt vide sur une nouvelle ligne ; readline continue ensuite à lire.
 */
static int on_signal_event(void)
{
    if (g_sigint_received) {
        g_sigint_received = 0;
        rl_replace_line("", 0); /* efface ce qui était tapé          */
        rl_crlf();              /* passe à la ligne                  */
        rl_on_new_line();       /* readline : nouvelle ligne d'écran */
        rl_redisplay();         /* réaffiche « ocsh> »               */
    }
    return 0;
}

/*
 * Générateur appelé par readline : renvoie (state = 0, 1, 2...) chaque nom
 * de commande ocsh qui commence par text, puis NULL. readline impose
 * cette forme ; les variables static gardent la position entre 2 appels.
 */
static char *command_generator(const char *text, int state)
{
    static size_t index;
    static size_t len;
    const char *name;

    if (state == 0) {
        index = 0;
        len = strlen(text);
    }
    while ((name = command_name(index)) != NULL) {
        index++;
        if (strncmp(name, text, len) == 0)
            return strdup(name); /* readline fera le free */
    }
    return NULL;
}

/* Vrai si le mot qui commence en start est un nom de commande : début de
 * ligne, ou juste après « -> ». */
static int is_command_position(int start)
{
    int i = start - 1;
    while (i >= 0 && (rl_line_buffer[i] == ' ' || rl_line_buffer[i] == '\t'))
        i--;
    return i < 0 || (i >= 1 && rl_line_buffer[i] == '>' &&
                     rl_line_buffer[i - 1] == '-');
}

/* Tab : nom de commande ocsh si possible, sinon noms de fichiers. */
static char **ocsh_completion(const char *text, int start, int end)
{
    (void)end;
    if (is_command_position(start))
        return rl_completion_matches(text, command_generator);
    return NULL; /* NULL : readline complète avec les noms de fichiers */
}

/* Version readline de input_read (mêmes valeurs de retour, sauf 0 :
 * Ctrl-C est entièrement géré dans on_signal_event). */
static int read_with_readline(char **line, const char *prompt)
{
    /* Affiche le prompt et lit la ligne. Ctrl-C est géré à l'intérieur
     * de readline (on_signal_event) : readline ne rend la main qu'avec
     * une ligne validée par Entrée, ou NULL pour Ctrl-D. */
    *line = readline(prompt);
    if (*line == NULL)         /* Ctrl-D (readline passe déjà à la ligne) */
        return -1;
    return 1;
}
#endif

void input_init(int interactive)
{
#ifdef USE_READLINE
    if (!interactive)
        return;
    rl_catch_signals = 0;  /* SIGINT est géré par NOTRE handler (signals.c) */
    rl_signal_event_hook = on_signal_event;
    rl_attempted_completion_function = ocsh_completion;
#else
    (void)interactive;
#endif
}

int input_read(char **line, int interactive, const char *prompt)
{
    g_sigint_received = 0;
#ifdef USE_READLINE
    if (interactive)
        return read_with_readline(line, prompt);
#endif
    return read_with_getline(line, interactive, prompt);
}

void input_remember(const char *line)
{
#ifdef USE_READLINE
    if (line[0] != '\0')
        add_history(line);
#else
    (void)line;
#endif
}

void input_cleanup(void)
{
#ifdef USE_READLINE
    clear_history();
#endif
}
