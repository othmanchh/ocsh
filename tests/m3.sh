#!/bin/bash
# Tests du Jalon 3 : pipes « -> », arrière-plan « & », SIGINT, SIGCHLD.
# Usage : bash tests/m3.sh [chemin/vers/ocsh]

DIR="$(cd "$(dirname "$0")" && pwd)"
OCSH="${1:-$DIR/../code/ocsh}"
OCSH="$(cd "$(dirname "$OCSH")" && pwd)/$(basename "$OCSH")"
TMP="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/w"
pass=0
fail=0

ok()  { echo "OK   $1"; pass=$((pass + 1)); }
ko()  { echo "FAIL $1"; shift; for l in "$@"; do echo "     $l"; done; fail=$((fail + 1)); }

# check <description> <entrée> <stdout attendu> <code attendu>
# « timeout 10 » : si un tube est mal fermé, wc/cat bloquent pour toujours ;
# le test échoue alors (code 124) au lieu de bloquer la suite.
check() {
    local out code
    out="$(cd "$TMP/w" && printf '%s' "$2" | timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then ok "$1"
    else ko "$1" "attendu : [$3] code $4" "obtenu  : [$out] code $code" \
            "stderr  : [$(cat "$TMP/err")]"; fi
}
check_err() {
    if grep -q -- "$2" "$TMP/err"; then ok "$1"
    else ko "$1" "stderr = [$(cat "$TMP/err")]"; fi
}

echo "=== Jalon 3 : $OCSH ==="

# ---------- pipes ----------
printf 'un\ndeux\ntrois\n' > "$TMP/w/f.txt"
WC3="$(printf 'un\ndeux\ntrois\n' | wc -l)"   # format de wc selon le système
WC0="$(printf '' | wc -c)"

check "show f.txt -> wc -l (démo)"    $'show f.txt -> wc -l\n'      "$WC3" 0
check "a->b sans espaces"             $'show f.txt->wc -l\n'        "$WC3" 0
check "a ->b et a-> b"                $'say x ->cat\nsay y-> cat\n' $'x\ny' 0
check "3 commandes"                   $'say abc -> tr a-z A-Z -> rev\n' "CBA" 0
check "a -> b -> c -> d"              $'show f.txt -> sort -> head -2 -> tr a-z A-Z\n' $'DEUX\nTROIS' 0
check "10 commandes"  $'say z -> cat -> cat -> cat -> cat -> cat -> cat -> cat -> cat -> cat\n' "z" 0
check "builtin dans un pipe (say)"    $'say hello -> tr a-z A-Z\n'  "HELLO" 0
check "builtin dans un pipe (path)"   $'path -> cat\n'              "$TMP/w" 0
check "go dans un pipe : sans effet"  $'go / -> cat\npath\n'        "$TMP/w" 0
check "alias dans un pipe"            $'list -> grep f\n'           "f.txt" 0
check "yes -> head : se termine (SIGPIPE)" $'yes -> head -3\n'      $'y\ny\ny' 0
check "gros volume dans le tube"      $'seq 1 200000 -> tail -1\n'  "200000" 0

# ---------- pipes + redirections ----------
check "show f.txt -> wc -l > out.txt" $'show f.txt -> wc -l > out.txt\nshow out.txt\n' "$WC3" 0
check "< au début, > à la fin"        $'tr a-z A-Z < f.txt -> head -1 > o2\nshow o2\n' "UN" 0
check ">> à la fin d'un pipe"         $'say a -> cat > o3\nsay b -> cat >> o3\nshow o3\n' $'a\nb' 0
check "say hi > f -> wc -c : f gagne, wc lit 0 octet" $'say hi > f -> wc -c\nshow f\n' "$WC0"$'\nhi' 0
check "> vs -> vs >> sans espaces"    $'say a>g\nsay b>>g\nshow g->cat\n' $'a\nb' 0

# ---------- codes de retour d'une pipeline ----------
check "code = celui du dernier (0)"   $'false -> true\n'            "" 0
check "code = celui du dernier (1)"   $'true -> false\n'            "" 1
check "inconnu au début -> code du dernier" $'inconnu -> cat\n'     "" 0
check_err "message pour la commande inconnue" "inconnu: commande introuvable"
check "inconnu à la fin -> 127"       $'say a -> inconnu\n'         "" 127
check "redirection ratée dans un pipe" $'show absent -> cat\nsay suite\n' "suite" 0

# ---------- erreurs de syntaxe ----------
check "-> en tête -> 2"               $'-> cat\n'                   "" 2
check "-> en fin -> 2"                $'say a ->\n'                 "" 2
check "-> -> -> 2"                    $'say a -> -> cat\n'          "" 2
check "& seul -> 2"                   $'&\n'                        "" 2
check "& & -> 2"                      $'sleep 0 & &\n'              "" 2
check "le shell continue après erreur" $'-> x\nsay ok\n'            "ok" 0

# ---------- arrière-plan ----------
# « > /dev/null » : sinon sleep hériterait du stdout de ocsh (le tube de
# $(...) de check) et bash attendrait sa fin pour lire EOF (bash fait pareil).
start=$(date +%s)
check "& rend la main tout de suite"  $'sleep 3 > /dev/null &\nsay rendu\n' "rendu" 0
[ $(( $(date +%s) - start )) -lt 2 ] && ok "durée < 2 s (pas d'attente)" \
                                     || ko "le shell a attendu sleep 3"
check_err "affiche [n° de tâche] PID"  "^\[1\] [0-9][0-9]*$"
check "& avec redirection"            $'say fond > bg.txt &\nsleep 0.3\nshow bg.txt\n' "fond" 0
check "pipeline en arrière-plan"      $'say p -> tr p P > bg2 &\nsleep 0.3\nshow bg2\n' "P" 0
check "builtin en & ne change rien"   $'go / &\nsleep 0.2\npath\n' "$TMP/w" 0
check "code après & = 0"              $'false &\n'                  "" 0

# ---------- signaux : tests avec un vrai processus ocsh ----------
# set -m : ocsh est lancé dans son propre groupe de processus. « kill -INT
# -- -PGID » envoie alors SIGINT à tout le groupe (ocsh + ses fils au
# premier plan), exactement comme Ctrl-C dans un terminal.
set -m
start_ocsh() {
    rm -f "$TMP/fifo"; mkfifo "$TMP/fifo"
    (cd "$TMP/w" && exec "$OCSH" < "$TMP/fifo" > "$TMP/out" 2> "$TMP/err") &
    PID=$!
    exec 3> "$TMP/fifo"
}
send() { printf '%s\n' "$1" >&3; }
stop_ocsh() { exec 3>&-; wait "$PID"; CODE=$?; }
zombies() { ps -A -o stat=,ppid= | awk -v p="$PID" '$2 == p && $1 ~ /^Z/' | wc -l | tr -d ' '; }
children() { ps -A -o ppid= | awk -v p="$PID" '$1 == p' | wc -l | tr -d ' '; }

# Ctrl-C pendant sleep 100 : sleep meurt, le shell survit.
start_ocsh
send "sleep 100"; sleep 0.5
kill -INT -- "-$PID"; sleep 0.3
kill -0 "$PID" 2>/dev/null && ok "Ctrl-C pendant sleep 100 : le shell survit" \
                           || ko "le shell est mort après Ctrl-C"
[ "$(children)" = "0" ] && ok "Ctrl-C : sleep a été tué" || ko "sleep toujours vivant"
send "say survivant"
send "sleep 100"; sleep 0.5
kill -INT -- "-$PID"; sleep 0.3
stop_ocsh
grep -q survivant "$TMP/out" && ok "commande suivante exécutée" || ko "pas de sortie après Ctrl-C"
[ "$CODE" -eq 130 ] && ok "code après Ctrl-C = 130 (128 + SIGINT)" || ko "code = $CODE"

# Ctrl-C au prompt (le shell attend dans read) : il survit.
start_ocsh
sleep 0.3; kill -INT -- "-$PID"; sleep 0.3
send "say apres"
stop_ocsh
grep -q apres "$TMP/out" && [ "$CODE" -eq 0 ] && ok "Ctrl-C au prompt : le shell survit" \
                                              || ko "Ctrl-C au prompt (code $CODE)"

# Une tâche en & n'est PAS tuée par Ctrl-C.
start_ocsh
send "sleep 3 &"; sleep 0.3
BGPID="$(awk '{print $2}' "$TMP/err")"   # « [1] 1234 » -> 1234
kill -INT -- "-$PID"; sleep 0.3
kill -0 "$BGPID" 2>/dev/null && ok "Ctrl-C ne tue pas la tâche en &" \
                             || ko "la tâche en & a été tuée"
kill "$BGPID" 2>/dev/null; stop_ocsh

# Plusieurs tâches en & qui finissent en même temps : aucun zombie,
# et le shell (bloqué dans read) n'est pas perturbé par SIGCHLD.
start_ocsh
for i in 1 2 3 4 5 6 7 8; do send "sleep 0.3 &"; done
sleep 0.2
[ "$(children)" = "8" ] && ok "8 tâches en & lancées" || ko "enfants = $(children)"
sleep 1
[ "$(zombies)" = "0" ] && [ "$(children)" = "0" ] \
    && ok "8 tâches finies ensemble : aucun zombie" || ko "zombies = $(zombies)"
send "say vivant"
send "sleep 0.2 &"; send "sleep 0.6"      # une tâche & finit PENDANT un sleep au 1er plan
send "true"
sleep 1.2
[ "$(zombies)" = "0" ] && ok "& pendant un 1er plan : aucun zombie" || ko "zombies = $(zombies)"
# Descripteurs : après plusieurs pipes, le shell n'a que 0, 1, 2 d'ouverts.
send "say a -> cat -> cat > /dev/null"; send "show $TMP/w/f.txt -> wc -l > /dev/null"
sleep 0.5
if command -v lsof > /dev/null; then
    FDS="$(lsof -p "$PID" -a -d 0-50 2>/dev/null | awk 'NR > 1 {print $4}' | tr -d 'rwu' | tr '\n' ' ')"
    [ "$FDS" = "0 1 2 " ] && ok "aucun descripteur de tube oublié (fds : $FDS)" \
                          || ko "descripteurs ouverts : [$FDS]"
elif [ -d "/proc/$PID/fd" ]; then          # Linux sans lsof : /proc
    FDS="$(ls "/proc/$PID/fd" | sort -n | tr '\n' ' ')"
    [ "$FDS" = "0 1 2 " ] && ok "aucun descripteur de tube oublié (fds : $FDS)" \
                          || ko "descripteurs ouverts : [$FDS]"
else
    echo "SKIP descripteurs (ni lsof ni /proc)"
fi
stop_ocsh
grep -q vivant "$TMP/out" && [ "$CODE" -eq 0 ] && ok "SIGCHLD n'interrompt pas la lecture" \
                                               || ko "shell perturbé (code $CODE)"
set +m

echo "--- Jalon 3 : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
