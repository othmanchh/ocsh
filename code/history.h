/*
 * history.h — Historique des commandes : « past », « !! », « !n ».
 *
 * Les fonctions sont préfixées par hist_ pour ne pas entrer en conflit
 * avec celles de la bibliothèque readline (add_history, history_expand...).
 */
#ifndef HISTORY_H
#define HISTORY_H

#define HISTORY_MAX 1000 /* au-delà, la plus ancienne commande est oubliée */

typedef struct history {
    char *lines[HISTORY_MAX]; /* lines[0] = la plus ancienne */
    int count;
} history_t;

/* Ajoute une copie de line (les lignes vides sont ignorées). */
void hist_add(history_t *h, const char *line);

/*
 * Rappel d'une commande, seulement au début de la ligne :
 *   « !! »      -> la commande précédente
 *   « !n »      -> la commande numéro n (voir « past »)
 * Le reste de la ligne est gardé : « !! -> wc » marche.
 * Retourne une nouvelle ligne allouée (à libérer avec free), ou NULL si
 * la commande demandée n'existe pas (message déjà affiché).
 */
char *hist_expand(const history_t *h, const char *line);

/* Affiche l'historique numéroté (les n dernières si n > 0, sinon tout). */
void hist_print(const history_t *h, int n);

/* Libère toutes les lignes. */
void hist_free(history_t *h);

#endif
