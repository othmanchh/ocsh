#!/bin/bash
# Tests du Jalon 1 : boucle REPL, découpage, fork/execvp/waitpid, codes 126/127.
# Usage : bash tests/m1.sh [chemin/vers/ocsh]

DIR="$(cd "$(dirname "$0")" && pwd)"
OCSH="${1:-$DIR/../code/ocsh}"
OCSH="$(cd "$(dirname "$OCSH")" && pwd)/$(basename "$OCSH")"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
pass=0
fail=0

# check <description> <entrée envoyée à ocsh> <stdout attendu> <code attendu>
check() {
    local out code
    out="$(printf '%s' "$2" | timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then
        echo "OK   $1"
        pass=$((pass + 1))
    else
        echo "FAIL $1"
        echo "     attendu : [$(printf '%s' "$3" | head -c 80)] code $4"
        echo "     obtenu  : [$(printf '%s' "$out" | head -c 80)] code $code"
        fail=$((fail + 1))
    fi
}

# check_err <description> <motif attendu dans stderr>  (après un check)
check_err() {
    if grep -q "$2" "$TMP/err"; then
        echo "OK   $1"; pass=$((pass + 1))
    else
        echo "FAIL $1 (stderr = [$(cat "$TMP/err")])"; fail=$((fail + 1))
    fi
}

echo "=== Jalon 1 : $OCSH ==="

check "commande simple"            $'echo hello\n'          "hello" 0
check "plusieurs arguments"        $'echo a b c\n'          "a b c" 0
check "plusieurs commandes"        $'echo un\necho deux\n'  $'un\ndeux' 0
check "ligne vide ignorée"         $'\n\n\n'                "" 0
check "lignes de blancs ignorées"  $'   \n\t\t\n'           "" 0
check "espaces multiples + tabs"   $'   echo \t  a \t\t b   \n' "a b" 0
check "dernière ligne sans \\n"    'echo fin'               "fin" 0
check "entrée vide (EOF direct)"   ''                       "" 0

# Ligne de 10 000 caractères exactement : "echo " + 9995 'A'
A9995="$(printf '%*s' 9995 '' | tr ' ' A)"
check "ligne de 10 000 caractères" "echo $A9995"$'\n'      "$A9995" 0

# 2000 mots : force plusieurs realloc du tableau argv
WORDS="$(yes x | head -2000 | tr '\n' ' ')"
check "2000 arguments"             "echo $WORDS"$'\n'       "$(echo $WORDS)" 0

# Codes de retour
check "code de retour 0 (true)"    $'true\n'                "" 0
check "code de retour 1 (false)"   $'false\n'               "" 1
check "commande inconnue -> 127"   $'cmd_qui_nexiste_pas\n' "" 127
check_err "message d'erreur sur stderr" "commande introuvable"

printf 'echo secret\n' > "$TMP/noexec"
chmod 644 "$TMP/noexec"
check "fichier sans droit x -> 126" "$TMP/noexec"$'\n'      "" 126
check_err "message d'erreur 126"    "ermission"
check "dossier -> 126"              "$TMP"$'\n'             "" 126
check "chemin inexistant -> 127"    "$TMP/absent"$'\n'      "" 127

printf 'kill -TERM $$\n' > "$TMP/suicide.sh"
check "fils tué par SIGTERM -> 143" "sh $TMP/suicide.sh"$'\n' "" 143

check "le shell continue après une erreur" $'inconnu\necho apres\n' "apres" 0

# Le père attend bien la fin du fils avant de lire la ligne suivante
printf 'sleep 0.3\necho A\n' > "$TMP/slow.sh"
check "waitpid : ordre respecté"   "sh $TMP/slow.sh"$'\necho B\n' $'A\nB' 0

# Zombies : après 5 commandes, aucun fils de ocsh ne doit être en état Z.
# Le script est lancé par ocsh, donc $PPID dans le script = PID de ocsh.
cat > "$TMP/zombies.sh" <<'EOF'
ps -A -o stat=,ppid= | awk -v p="$PPID" '$2 == p && $1 ~ /^Z/ {n++} END {print n+0}'
EOF
check "aucun zombie après 5 commandes" \
      $'true\nfalse\ninconnu\ntrue\ntrue\n'"sh $TMP/zombies.sh"$'\n' "0" 0

echo "--- Jalon 1 : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
