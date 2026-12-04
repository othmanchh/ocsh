# ocsh — un mini-shell en C

Projet 3 du cours Systèmes d'Exploitation (UIR/ESIN).

`ocsh` est un petit shell écrit en C99/POSIX qui utilise directement les
appels système `fork`, `execvp`, `waitpid` (puis `pipe`, `dup2`, `open`,
`chdir`, `kill`, `sigaction` dans les jalons suivants).

> Document en cours de rédaction : il sera complété à chaque jalon.

## État d'avancement

| Jalon | Contenu | État |
|-------|---------|------|
| 1 | REPL : lecture → découpage → fork → execvp → wait | fait |
| 2 | Builtins, alias, redirections `>` `>>` `<` | fait |
| 3 | Pipes `->`, arrière-plan `&`, SIGINT/SIGCHLD | fait |
| 4 | Variables et expansion | fait |
| 5 | `$(...)`, `.ocshrc`, historique, complétion | à faire |
| 6 | Mode script (if/for/while), jobs | à faire |

## Prérequis

- Un système POSIX (Linux visé ; testé aussi sous macOS)
- `cc` (gcc ou clang) et `make`

## Compilation et exécution

```sh
cd code
make          # produit ./ocsh
./ocsh        # lance le shell interactif (Ctrl-D pour quitter)
make test     # lance les tests de tests/
make debug    # version avec AddressSanitizer / UBSan
make clean
```

## Organisation

```
code/      sources C + Makefile
tests/     scripts de test mN.sh (un par jalon)
docs/      documentation
```

## Commandes

### Commandes internes (exécutées dans le shell, sans `fork`)

| ocsh | équivalent bash | rôle |
|------|-----------------|------|
| `go [dossier\|-]` | `cd` | sans argument : `$HOME` ; `-` : dossier précédent (`$OLDPWD`) |
| `quit [code]` | `exit` | sans code : code de la dernière commande |
| `path` | `pwd` | affiche le répertoire courant |
| `say mots...` | `echo` | affiche les mots séparés par un espace |
| `info` | `help` | liste les commandes de ocsh |
| `osinfo` | — | affiche `Systèmes d'Exploitation -- UIR/ESIN` |
| `export VAR=val` | `export` | sans argument : affiche l'environnement |

### Alias (traduits, puis `fork` + `execvp`)

| ocsh | commande | ocsh | commande |
|------|----------|------|----------|
| `list` | `ls` | `del` | `rm` |
| `show` | `cat` | `newdir` | `mkdir` |
| `copy` | `cp` | `newfile` | `touch` |
| `move` | `mv` | | |

Les arguments sont transmis tels quels : `list -l` exécute `ls -l`.

### Redirections

| syntaxe | effet |
|---------|-------|
| `cmd > f` | stdout vers `f` (fichier créé ou vidé) |
| `cmd >> f` | stdout ajouté à la fin de `f` (créé si absent) |
| `cmd < f` | stdin lu depuis `f` |

Les espaces sont facultatifs (`say hi>f`). Les redirections marchent aussi
pour les commandes internes (`say hello > f.txt`).

### Pipes

L'opérateur de pipe est `->` (et non `|`). Il relie la sortie d'une commande
à l'entrée de la suivante, avec ou sans espaces :

```
ocsh> show f.txt -> wc -l
ocsh> say abc->tr a-z A-Z->rev
ocsh> show f.txt -> wc -l > out.txt
```

- Le code de retour d'une pipeline est celui de sa **dernière** commande.
- Une redirection de fichier est prioritaire sur le tube : dans
  `say hi > f -> wc -c`, `hi` va dans `f` et `wc` lit un tube vide
  (il affiche 0), comme dans bash.
- Un builtin dans un pipe (`say a -> wc`) tourne dans un processus fils :
  `go / -> cat` ne change donc pas le dossier du shell (comme bash).

### Arrière-plan et signaux

- `cmd &` lance la commande sans l'attendre et affiche son PID (`[1234]`,
  sur stderr). `&` doit être le dernier élément de la ligne.
- Les tâches terminées sont récupérées par le handler de `SIGCHLD`
  (`waitpid(-1, …, WNOHANG)` en boucle) : aucun zombie.
- Ctrl-C tue la commande au premier plan (code 130) mais pas le shell.
  Au prompt, il réaffiche simplement le prompt. Les tâches en `&` ignorent
  Ctrl-C. Ctrl-\ (SIGQUIT) est ignoré par le shell.

### Variables

| syntaxe | valeur |
|---------|--------|
| `NOM=valeur` | affectation (seule sur la ligne) |
| `export NOM=valeur` | idem ; `export` seul affiche l'environnement |
| `$NOM`, `${NOM}` | valeur de la variable (`${X}texte` pour coller du texte) |
| `$?` | code de retour de la dernière commande |
| `$!` | PID de la dernière commande lancée avec `&` |
| `$$` | PID du shell |

- Toutes les variables sont des variables d'environnement : elles sont
  transmises aux commandes lancées.
- Une variable non définie vaut la chaîne vide.
- Un `$` qui n'est suivi ni d'un nom, ni de `{`, `?`, `!`, `$` reste un `$`.

### Guillemets et antislash

| syntaxe | effet |
|---------|-------|
| `'texte'` | tout est littéral : `'$X -> y'` reste `$X -> y` |
| `"texte"` | `$` est remplacé ; espaces et opérateurs restent du texte |
| `\x` | hors guillemets : `x` littéral (`a\ b`, `\$X`, `\>`) |

Dans `"..."`, l'antislash ne protège que `$`, `"`, `\` et `` ` ``.
Sans guillemets, la valeur d'une variable est redécoupée sur les blancs
(comme bash) : avec `L="a  b"`, `$L` donne deux arguments et `"$L"` un seul.
`""` et `''` donnent un argument vide.

## Codes de retour

| Code | Signification |
|------|---------------|
| 0–255 | code passé à `exit()` par la commande |
| 1 | échec d'une redirection (fichier absent, protégé...) |
| 2 | erreur de syntaxe (ex. `say >`) ou commande vide (`> f`) |
| 126 | commande trouvée mais non exécutable |
| 127 | commande introuvable |
| 128+N | commande tuée par le signal N |

## Limites connues

- Si la même redirection apparaît deux fois (`say x > a > b`), seule la
  dernière compte : `a` n'est pas créé (bash, lui, crée `a` vide).
- Une redirection sans commande (`> f`) est refusée (code 2) ; bash, lui,
  crée ou vide le fichier.
- Pas de variables locales au shell : `X=1` modifie l'environnement
  (donc aussi celui des commandes lancées ensuite).
- `NOM=valeur commande` (variable pour une seule commande) n'est pas géré.
- Pas de `~`, ni de jokers (`*`, `?`), ni de `$1`... (paramètres de script).
- Pas encore de message quand une tâche en `&` se termine (prévu avec
  `jobs`).
- Les messages d'erreur du système (`strerror`) sont en anglais.
