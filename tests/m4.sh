#!/bin/bash
# Tests du Jalon 4 : variables, $?, $!, $$, guillemets, antislash.
# Usage : bash tests/m4.sh [chemin/vers/ocsh]
#
# Les entrées sont écrites entre '...' côté bash : ainsi bash ne remplace
# PAS les $, c'est bien ocsh qui fait l'expansion.

DIR="$(cd "$(dirname "$0")" && pwd)"
OCSH="${1:-$DIR/../code/ocsh}"
OCSH="$(cd "$(dirname "$OCSH")" && pwd)/$(basename "$OCSH")"
TMP="$(cd "$(mktemp -d)" && pwd -P)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/w" "$TMP/home"
pass=0
fail=0
NL=$'\n'

ok() { echo "OK   $1"; pass=$((pass + 1)); }
ko() { echo "FAIL $1"; shift; for l in "$@"; do echo "     $l"; done; fail=$((fail + 1)); }

# check <description> <entrée (sans le \n final)> <stdout attendu> <code attendu>
check() {
    local out code
    out="$(cd "$TMP/w" && printf '%s\n' "$2" | HOME="$TMP/home" timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then ok "$1"
    else ko "$1" "attendu : [$3] code $4" "obtenu  : [$out] code $code" \
            "stderr  : [$(cat "$TMP/err")]"; fi
}

echo "=== Jalon 4 : $OCSH ==="

# ---------- $VAR, ${VAR}, export ----------
check 'variable d environnement $HOME'  'say $HOME'                      "$TMP/home" 0
check 'export puis $X'                  'export X=bonjour'"$NL"'say $X'  "bonjour" 0
check '${X}text'                        'export X=bon'"$NL"'say ${X}jour' "bonjour" 0
check '$Xtext = variable Xtext (vide)'  'export X=bon'"$NL"'say [$Xtext]' "[]" 0
check '$X.txt (le . arrête le nom)'     'export X=f'"$NL"'say $X.txt'    "f.txt" 0
check 'variable non définie -> vide'    'say [$NEXISTEPAS]'              "[]" 0
check 'non définie : pas d argument'    'printf [%s] a $NEXISTEPAS b'    "[a][b]" 0
check '${NEXISTEPAS} -> vide'           'say [${NEXISTEPAS}]'            "[]" 0
check 'affectation NOM=valeur'          'Y=val'"$NL"'say $Y'             "val" 0
check 'affectation visible des fils'    'Z=3'"$NL"'printenv Z'           "3" 0
check 'export visible des fils'         'export W=4'"$NL"'printenv W'    "4" 0
check 'affectation avec guillemets'     'V="a  b"'"$NL"'say "$V"'        "a  b" 0
check 'affectation : valeur non découpée' 'L="a  b"'"$NL"'V=$L'"$NL"'say "$V"' "a  b" 0
check 'affectation $(...) avec espaces' 'V=$(printf "  x  y")'"$NL"'say "[$V]"' "[  x  y]" 0
check 'variable dans une redirection'   'F=out.txt'"$NL"'say hi > $F'"$NL"'show out.txt' "hi" 0
check 'variable dans un pipe'           'X=abc'"$NL"'say $X -> tr a-z A-Z' "ABC" 0
check 'valeur "->" : pas un pipe'       'P="->"'"$NL"'say a $P b'        "a -> b" 0
check '$PWD mis à jour par go'          'go /'"$NL"'say $PWD'            "/" 0
check '$ seul reste $'                  'say $ a$ "$"'                   "\$ a\$ \$" 0

# ---------- $? ----------
check '$? après succès'                 'true'"$NL"'say $?'              "0" 0
check '$? après échec'                  'false'"$NL"'say $?'             "1" 0
check '$? après commande inconnue'      'inconnu'"$NL"'say $?'           "127" 0
check '$? après exit 42'                'sh -c "exit 42"'"$NL"'say $?'   "42" 0
check '$? après erreur de syntaxe'      'say >'"$NL"'say $?'             "2" 0
check '$? après go raté'                'go /nope'"$NL"'say $?'          "1" 0
check '$? après pipeline (dernier)'     'true -> false'"$NL"'say $?'     "1" 0
check '$? après redirection ratée'      'show < absent'"$NL"'say $?'     "1" 0
check '$? après sans droit -> 126'      'touch nx'"$NL"'./nx'"$NL"'say $?' "126" 0
check '$? lu deux fois'                 'false'"$NL"'say $?'"$NL"'say $?' "1${NL}0" 0
check '$? dans des guillemets'          'false'"$NL"'say "code=$?"'      "code=1" 0
check '$? en simples : littéral'        "false${NL}say '\$?'"            "\$?" 0

# ---------- $! et $$ ----------
check '$! avant tout & -> vide'         'say [$!]'                       "[]" 0
out="$(cd "$TMP/w" && printf 'sleep 0.1 > /dev/null &\nsay $!\n' | "$OCSH" 2>"$TMP/err")"
[ "[1] $out" = "$(cat "$TMP/err")" ] && ok '$! = PID affiché par &' \
                                   || ko '$!' "sortie [$out] stderr [$(cat "$TMP/err")]"
out="$(printf 'say $$\nsh -c '"'"'echo $PPID'"'"'\n' | "$OCSH")"
l1="${out%%$NL*}"; l2="${out##*$NL}"
[ -n "$l1" ] && [ "$l1" = "$l2" ] && ok '$$ = PID du shell (= PPID de ses fils)' \
                                  || ko '$$' "[$out]"

# ---------- guillemets ----------
check 'simples : $X littéral'           'X=v'"$NL""say '\$X'"            "\$X" 0
check 'simples : espaces gardés'        "say 'a   b'"                    "a   b" 0
check 'simples : opérateurs littéraux'  "say 'a -> b > c & d'"           "a -> b > c & d" 0
check 'doubles : expansion'             'X=bonjour'"$NL"'say "$X le monde"' "bonjour le monde" 0
check 'doubles : espaces gardés'        'say "a   b"'                    "a   b" 0
check 'doubles : opérateurs littéraux'  'say "x -> y >> z"'              "x -> y >> z" 0
check 'doubles : pas de découpage'      'L="a   b"'"$NL"'printf [%s] "$L"' "[a   b]" 0
check 'sans guillemets : découpage'     'L="a   b"'"$NL"'printf [%s] $L' "[a][b]" 0
check 'doubles : \$ \" \\'              'say "\$X \"q\" \\"'             "\$X \"q\" \\" 0
check "doubles : ' dedans"              "say \"it's\""                   "it's" 0
check 'simples : " dedans'              "say 'say \"hi\"'"               "say \"hi\"" 0
check 'mélange "$X"'"'"'$X'"'"'$X'      'X=a'"$NL"'say "$X"'"'\$X'"'$X'  "a\$Xa" 0
check 'mot vide "" est un argument'     'printf [%s] "" x'"''"           "[][x]" 0
check "'' seul est un argument"         "printf [%s] ''"                 "[]" 0
check 'guillemets collés : un seul mot' 'printf [%s] a"b c"d'            "[ab cd]" 0
check 'nom de commande entre guillemets' '"say" ok'                     "ok" 0
check 'fichier avec espace'             'say x > "mon fichier"'"$NL""show 'mon fichier'" "x" 0

# ---------- antislash ----------
check '\ espace : un seul argument'     'printf [%s] a\ b'               "[a b]" 0
check '\$X littéral'                    'X=v'"$NL"'say \$X'              "\$X" 0
check '\> n est pas une redirection'    'say a \> b'                     "a > b" 0

# ---------- erreurs ----------
check 'guillemet double non fermé -> 2' 'say "abc'                       "" 2
check 'guillemet simple non fermé -> 2' "say 'abc"                       "" 2
check '${X sans } -> 2'                 'say ${X'                        "" 2
check '${1X} nom invalide -> 2'         'say ${1X}'                      "" 2
check 'le shell continue après erreur'  'say "abc'"$NL"'say ok'          "ok" 0
check 'NOM=val invalide (1X=a) : commande' '1X=a'                        "" 127

echo "--- Jalon 4 : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
