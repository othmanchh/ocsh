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
| 2 | Builtins, alias, redirections `>` `>>` `<` | à faire |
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

## Codes de retour

| Code | Signification |
|------|---------------|
| 0–255 | code passé à `exit()` par la commande |
| 126 | commande trouvée mais non exécutable |
| 127 | commande introuvable |
| 128+N | commande tuée par le signal N |
