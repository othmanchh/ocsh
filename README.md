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
| 3 | Pipes `->`, arrière-plan `&`, SIGINT/SIGCHLD | à faire |
| 4 | Variables et expansion | à faire |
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
- Les messages d'erreur du système (`strerror`) sont en anglais.
