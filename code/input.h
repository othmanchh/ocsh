/*
 * input.h — Lecture d'une ligne au clavier.
 *
 * Si ocsh est compilé avec readline (USE_READLINE, détecté par le
 * Makefile) et que l'entrée est un terminal : édition de la ligne,
 * flèches haut/bas pour l'historique, complétion avec Tab.
 * Sinon : simple getline(), sans complétion.
 */
#ifndef INPUT_H
#define INPUT_H

#define PROMPT      "ocsh> " /* prompt normal                         */
#define PROMPT_MORE "> "     /* bloc if/while/for pas encore fermé    */

/* Configure readline (complétion, Ctrl-C). À appeler une fois au début. */
void input_init(int interactive);

/*
 * Affiche prompt (si interactive) et lit une ligne, sans le '\n' final.
 * Retourne :
 *    1 : *line reçoit la ligne (allouée : à libérer avec free)
 *    0 : Ctrl-C pendant la saisie -> il faut réafficher le prompt
 *   -1 : fin de l'entrée (Ctrl-D) ou erreur -> quitter
 */
int input_read(char **line, int interactive, const char *prompt);

/* Mémorise la ligne pour les flèches haut/bas (readline seulement). */
void input_remember(const char *line);

/* Libère la mémoire de readline à la fin. */
void input_cleanup(void);

#endif
