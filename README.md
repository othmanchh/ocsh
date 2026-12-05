# ocsh — un mini-shell en C

Projet 3 du cours Systèmes d'Exploitation (UIR/ESIN) — Pr. Ilias Tougui.

**Auteurs :** Othman Chham, Hicham El Omari et Rayan El Achejai.

**Livrables :** le code (`code/`), le rapport (`rapport.pdf`), ce README et la
vidéo de démonstration (`demo.mp4`).

`ocsh` est un petit shell écrit en C99/POSIX. Il appelle directement les
appels système du noyau : `fork`, `execvp`, `waitpid`, `pipe`, `dup2`,
`open`, `close`, `chdir`, `kill`, `sigaction`, `setpgid`, `tcsetpgrp`.
Aucune fonction comme `system()` ou `popen()` n'est utilisée.

Ses commandes ont des noms propres (`go` pour `cd`, `say` pour `echo`,
`->` pour le pipe...), et il sait exécuter des scripts avec `if`, `for`
et `while`.

## État d'avancement

| Jalon | Contenu | État |
|-------|---------|------|
| 1 | REPL : lecture → découpage → fork → execvp → wait | fait |
| 2 | Builtins, alias, redirections `>` `>>` `<` | fait |
| 3 | Pipes `->`, arrière-plan `&`, SIGINT/SIGCHLD | fait |
| 4 | Variables et expansion | fait |
| 5 | `$(...)`, `.ocshrc`, historique, complétion | fait |
| 6 | Mode script (if/for/while), jobs/fg/bg | fait |

## Prérequis

- Un système POSIX : Linux ou macOS
- `cc` (gcc ou clang) et `make`
- Optionnel : GNU readline, pour l'édition de ligne, les flèches et la
  complétion avec Tab (`sudo apt install libreadline-dev` sous Linux,
  `brew install readline` sous macOS). Le `Makefile` la détecte tout seul ;
  sans elle, ocsh fonctionne quand même (sans Tab ni flèches).
- Pour `make test` : `bash` et `python3` (tests en pseudo-terminal).

## Compilation et exécution

```sh
git clone https://github.com/othmanchh/ocsh.git
cd ocsh/code
make          # produit ./ocsh
make run      # compile si besoin puis lance le shell
./ocsh        # lance le shell interactif (Ctrl-D ou quit pour quitter)
./ocsh ../examples/demo.ocsh   # exécute un script
make test     # lance les tests de tests/
make debug    # version avec AddressSanitizer / UBSan
              # (puis « make clean && make » pour revenir à la version normale)
make READLINE=0   # forcer la version sans readline
make clean
```

## Organisation

```
code/      sources C + Makefile
tests/     m1.sh ... m6.sh (un par jalon), tty_test.py (touches clavier
           dans un vrai terminal), valgrind.sh (mémoire, Linux)
examples/  exemple de script (demo.ocsh)
docs/      source du rapport (rapport.html)
rapport.pdf  rapport du projet
demo.mp4     vidéo de démonstration
```

### Les modules (`code/`)

| fichier | rôle | appels système principaux |
|---------|------|---------------------------|
| `main.c` | point d'entrée, boucle REPL, mode script | `isatty` |
| `input.c` | lecture d'une ligne (readline ou `getline`), complétion | `read` |
| `script.c` | découpage sur `;` et `&`, blocs, fichiers, `.ocshrc` | `open` (`O_CLOEXEC`), `stat` |
| `control.c` | `if` / `while` / `for` : arbre puis exécution | — |
| `parser.c` | découpage en mots et opérateurs, guillemets | — |
| `expand.c` | `$VAR`, `${VAR}`, `$?`, `$!`, `$$`, `$(...)` | `getpid` |
| `exec.c` | redirections, pipes, `fork`/`exec`, substitution | `fork`, `execvp`, `pipe`, `dup2`, `open`, `close`, `waitpid`, `read` |
| `jobs.c` | tâches, `jobs`/`fg`/`bg`, premier plan | `setpgid`, `tcsetpgrp`, `kill`, `waitpid` |
| `signals.c` | handlers SIGINT et SIGCHLD | `sigaction`, `sigprocmask`, `waitpid` |
| `builtins.c` | commandes internes et alias | `chdir`, `getcwd` |
| `history.c` | historique, `!!`, `!n` | — |

Chemin d'une ligne : `input_read` → `script_feed` (découpe, blocs) →
`control_run` → `run_line` → `parse_line` (+ `expand_dollar`) →
`run_pipeline` → builtin dans le shell, ou `fork` + `execvp` puis
`job_wait_fg` (`waitpid`).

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
| `past [n]` | `history` | historique numéroté |
| `jobs` | `jobs` | liste les tâches (en cours, stoppées) |
| `fg [n]` | `fg` | met la tâche `n` (ou `%n`) au premier plan |
| `bg [n]` | `bg` | relance en arrière-plan une tâche stoppée |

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

- `cmd &` lance la commande sans l'attendre et affiche son numéro de
  tâche et son PID (`[1] 1234`, sur stderr). `&` sépare aussi deux
  commandes : `sleep 5 & say tout de suite`.
- Les tâches terminées sont récupérées par le handler de `SIGCHLD`
  (`waitpid(-1, …, WNOHANG)` en boucle) : aucun zombie.
- Ctrl-C tue la commande au premier plan (code 130) mais pas le shell.
  Au prompt, il réaffiche simplement le prompt. Ctrl-C n'atteint pas les
  tâches en `&` ; une tâche remise au premier plan avec `fg` peut, elle,
  être tuée par Ctrl-C. Ctrl-\ (SIGQUIT) est ignoré par le shell.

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
- Dans une affectation, la valeur n'est pas découpée :
  `X=$(show f -> wc -l)` garde la sortie entière.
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

### Substitution de commande

`$(commande)` ou `` `commande` `` est remplacé par ce que la commande écrit
sur sa sortie standard (sans les retours à la ligne finaux) :

```
ocsh> say "Nous sommes dans $(path)"
ocsh> X=$(show f.txt -> wc -l)
ocsh> say $(say $(say imbriqué))
```

La commande est exécutée dans un **sous-shell** (un fils de ocsh) : `go`,
`export` ou `quit` à l'intérieur n'ont pas d'effet sur le shell. Comme pour
les variables, la sortie est découpée en mots sauf entre `"..."`.

### Historique

| commande | effet |
|----------|-------|
| `past` | affiche l'historique numéroté |
| `past n` | les `n` dernières commandes |
| `!!` | réexécute la commande précédente (`!! -> wc` : avec une suite) |
| `!n` | réexécute la commande numéro `n` |
| flèches ↑ ↓ | parcourir l'historique (avec readline) |

La commande rappelée est affichée avant d'être exécutée. Les 1000 dernières
commandes sont gardées en mémoire (pas de fichier d'historique).

### Complétion (Tab)

Avec readline : Tab complète le **nom de commande** (en début de ligne ou
après `->`) parmi les commandes internes et les alias de ocsh, puis les
**noms de fichiers** pour les autres mots.
Sans readline (version minimale) : pas de complétion ni de flèches ; on
utilise `past`, `!!` et `!n` pour rappeler une commande.

### Fichier `.ocshrc` et commentaires

Au démarrage, ocsh exécute `~/.ocshrc` puis `./.ocshrc` (une seule fois si
c'est le même fichier), ligne par ligne. Exemple :

```
# ~/.ocshrc
export EDITOR=nano
say Bienvenue dans ocsh
```

Un `#` en début de mot commence un commentaire jusqu'à la fin de la ligne
(`say a # b` affiche `a` ; `say a#b` affiche `a#b`).

## Mode script

```
./ocsh fichier.ocsh
```

exécute le fichier ligne par ligne, sans prompt ni historique, puis quitte
avec le code de la dernière commande (ou celui de `quit`). `~/.ocshrc` n'est
pas lu en mode script. Un script peut commencer par `#!/chemin/vers/ocsh`
et être rendu exécutable (`chmod +x`). La même syntaxe marche aussi au
clavier : tant qu'un bloc n'est pas fermé, ocsh affiche le prompt `> `.

### Syntaxe

| syntaxe | effet |
|---------|-------|
| `cmd1 ; cmd2` | exécute `cmd1` puis `cmd2` |
| `cmd1 & cmd2` | lance `cmd1` en arrière-plan puis exécute `cmd2` |
| `if COND; then LISTE; fi` | exécute LISTE si COND réussit (code 0) |
| `if COND; then L1; else L2; fi` | L1 si COND réussit, sinon L2 |
| `while COND; do LISTE; done` | répète LISTE tant que COND réussit |
| `for VAR in MOTS...; do LISTE; done` | exécute LISTE pour chaque mot |

- `COND` est une **commande** (ou une pipeline) : elle est vraie si son
  code de retour vaut 0. On utilise en général `test` :
  `test $N -lt 3`, `test -f fichier`, `test "$X" = oui`.
- Les mots-clés (`then`, `do`, `else`, `fi`, `done`) sont reconnus en
  début de ligne ou après un `;`. Les blocs peuvent s'écrire sur une
  ligne ou sur plusieurs, et s'imbriquer.
- Les `MOTS` du `for` sont développés comme des arguments : `$VAR`,
  `$(cmd)` et guillemets sont acceptés.
- Ctrl-C ou `quit` arrêtent une boucle.

Exemple (`examples/demo.ocsh`) :

```
for fruit in pomme poire "fruit de la passion"; do
    say "- $fruit"
done

N=1
while test $N -le 3
do
    say "tour numéro $N"
    N=$(expr $N + 1)
done

if show /etc/hosts -> grep -q localhost; then
    say "localhost est dans /etc/hosts"
else
    say "localhost absent"
fi
```

## Démonstration

Vidéo de démonstration : `demo.mp4`. Pour refaire la démonstration :
`cd code && make run`, puis taper :

```
ocsh> list
notes.txt  rapport.pdf
ocsh> go ..
ocsh> path
/home/etudiant
ocsh> say hello > f.txt
ocsh> show f.txt
hello
ocsh> show f.txt -> wc -l
1
ocsh> sleep 10 &
[1] 4242
ocsh> ps
  PID TTY          TIME CMD
 4200 pts/0    00:00:00 ocsh
 4242 pts/0    00:00:00 sleep
 4250 pts/0    00:00:00 ps
ocsh> osinfo
Systèmes d'Exploitation -- UIR/ESIN
```

## Tests et vérifications

```sh
cd code
make test                    # tous les tests (329), avec ou sans readline
make debug && make test      # mêmes tests sous AddressSanitizer / UBSan
bash ../tests/valgrind.sh    # Linux : fuites mémoire avec valgrind
```

- `tests/mN.sh` envoient des commandes à ocsh et comparent la sortie et
  le code de retour attendus (cas limites inclus : ligne de 10 000
  caractères, codes 126/127, `a->b`, fichiers protégés, guillemets...).
- `tests/tty_test.py` lance ocsh dans un **pseudo-terminal** et « tape »
  Tab, les flèches, Ctrl-C, Ctrl-Z et Ctrl-D.
- Zombies : plusieurs tests vérifient avec `ps` qu'aucun fils de ocsh
  n'est en état `Z`, y compris quand plusieurs tâches `&` se terminent en
  même temps.
- Descripteurs : un test vérifie (avec `lsof` ou `/proc`) qu'après des
  pipes ocsh n'a plus que les descripteurs 0, 1 et 2 ouverts.

## Codes de retour

| Code | Signification |
|------|---------------|
| 0–255 | code passé à `exit()` par la commande |
| 1 | échec d'une redirection (fichier absent, protégé...) |
| 2 | erreur de syntaxe (ex. `say >`, `fi` sans `if`) ou commande vide (`> f`) |
| 126 | commande trouvée mais non exécutable |
| 127 | commande introuvable |
| 128+N | commande tuée (ou stoppée) par le signal N : 130 = Ctrl-C, 148 = Ctrl-Z |

## Limites connues

- Si la même redirection apparaît deux fois (`say x > a > b`), seule la
  dernière compte : `a` n'est pas créé (bash, lui, crée `a` vide).
- Une redirection sans commande (`> f`) est refusée (code 2) ; bash, lui,
  crée ou vide le fichier.
- Pas de `elif`, `break`, `continue`, `case`, ni de fonctions.
- `&&`, `||` et le pipe `|` de bash ne sont pas gérés : ocsh les refuse
  avec une erreur de syntaxe (code 2). Le pipe d'ocsh s'écrit `->` ; à la
  place de `a && b`, écrire `if a; then b; fi`.
- Seules les redirections de l'entrée et de la sortie standard sont gérées
  (`<`, `>`, `>>`). `2>` (sortie d'erreur) n'est pas géré : dans
  `ls x 2> f`, `2` est un argument de `ls`.
- Pas de calcul arithmétique `$((...))` : utiliser `expr`
  (`N=$(expr $N + 1)`).
- Pas de paramètres de script (`$1`, `$#`) : passer les valeurs par
  l'environnement, par exemple depuis bash : `N=3 ./ocsh script.ocsh`,
  puis `$N` dans le script.
- Les mots-clés doivent être des mots entiers en début d'instruction
  (`fi` ou `done` seuls) : `done > f` n'est pas géré.
- Pas de variables locales au shell : `X=1` modifie l'environnement
  (donc aussi celui des commandes lancées ensuite).
- `NOM=valeur commande` (variable pour une seule commande) n'est pas géré.
- Pas de `~`, ni de jokers (`*`, `?`).
- Le code de retour d'une substitution `$(...)` n'est pas reporté dans `$?`.
- Pas de complétion des commandes du `PATH` (seulement celles de ocsh).
- Une tâche est stoppée ou relancée en entier ; `fg`/`bg` n'acceptent
  qu'un numéro (`n` ou `%n`), pas `%+` ni `%cmd`.
- En quittant, les tâches encore en cours ne sont pas arrêtées ; les
  tâches stoppées reçoivent SIGHUP puis SIGCONT du noyau (groupe orphelin).
- Les messages d'erreur du système (`strerror`) sont en anglais.
