#!/bin/bash
# Tests du Jalon 6 (1/2) : mode script, « ; », « & » séparateur,
# if/then/else/fi, while/do/done, for/in/do/done.
# Usage : bash tests/m6.sh [chemin/vers/ocsh]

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

# check <description> <entrée> <stdout attendu> <code attendu>  (par stdin)
check() {
    local out code
    out="$(cd "$TMP/w" && printf '%s\n' "$2" | HOME="$TMP/home" timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then ok "$1"
    else ko "$1" "attendu : [$3] code $4" "obtenu  : [$out] code $code" \
            "stderr  : [$(cat "$TMP/err")]"; fi
}

# check_script <description> <contenu du fichier> <stdout attendu> <code>
# Lance « ocsh fichier » (mode script).
check_script() {
    local out code
    printf '%s\n' "$2" > "$TMP/s.ocsh"
    out="$(cd "$TMP/w" && HOME="$TMP/home" timeout 10 "$OCSH" "$TMP/s.ocsh" 2>"$TMP/err" < /dev/null)"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then ok "$1"
    else ko "$1" "attendu : [$3] code $4" "obtenu  : [$out] code $code" \
            "stderr  : [$(cat "$TMP/err")]"; fi
}

echo "=== Jalon 6 (script) : $OCSH ==="

# ---------- ; et & comme séparateurs ----------
check '; sépare deux commandes'         'say a; say b'                   "a${NL}b" 0
check ';; et ; final ignorés'           'say a;; say b;'                 "a${NL}b" 0
check 'expansion au bon moment'         'X=1; say $X; X=2; say $X'       "1${NL}2" 0
check '$? entre deux ;'                 'false; say $?'                  "1" 0
check '; entre guillemets : du texte'   'say "a;b" '"'c;d'"' e\;f'       "a;b c;d e;f" 0
check '; dans $(...)'                   'say $(say a; say b)'            "a b" 0
check '; dans un commentaire'           'say a # ; say b'                "a" 0
check '& séparateur : rend la main'     'sleep 0.3 > /dev/null & say tout_de_suite' "tout_de_suite" 0
check '-> et ; ensemble'                'say abc -> tr a-z A-Z; say fin' "ABC${NL}fin" 0

# ---------- if ----------
check 'if vrai'                         'if true; then say oui; fi'      "oui" 0
check 'if faux : rien, $? = 0'          'if false; then say oui; fi'     "" 0
check 'if / else'                       'if false; then say oui; else say non; fi' "non" 0
check 'condition = code de retour'      'if test -d /; then say dossier; fi' "dossier" 0
check 'condition avec un pipe'          'if say abc -> grep -q b; then say trouvé; fi' "trouvé" 0
check 'condition : commande inconnue'   'if inconnu; then say oui; else say non; fi' "non" 0
check 'if sur plusieurs lignes'         "if true${NL}then${NL}  say a${NL}  say b${NL}else${NL}  say c${NL}fi" "a${NL}b" 0
check 'then sur la ligne du if'         "if true; then${NL}say x${NL}fi"  "x" 0
check 'if imbriqués'                    'if true; then if false; then say 1; else say 2; fi; fi' "2" 0
check '$? = celui de la branche'        'if true; then false; fi; say $?' "1" 0

# ---------- while ----------
check 'while avec compteur'             'N=0; while test $N -lt 3; do say $N; N=$(expr $N + 1); done' "0${NL}1${NL}2" 0
check 'while faux dès le début'         'while false; do say jamais; done; say $?' "0" 0
check 'while sur plusieurs lignes'      "N=0${NL}while test \$N -lt 2${NL}do${NL}say n\$N${NL}N=\$(expr \$N + 1)${NL}done" "n0${NL}n1" 0
check 'quit arrête une boucle infinie'  'while true; do say x; quit 4; done' "x" 4

# ---------- for ----------
check 'for simple'                      'for x in a b c; do say $x; done' "a${NL}b${NL}c" 0
check 'for avec guillemets'             'for x in "a b" c; do say [$x]; done' "[a b]${NL}[c]" 0
check 'for avec $(...)'                 'for x in $(say 1 2); do say n$x; done' "n1${NL}n2" 0
check 'for avec une variable'           'L="p q"; for x in $L; do say $x; done' "p${NL}q" 0
check 'for avec liste vide'             'for x in $VIDE; do say jamais; done; say fin' "fin" 0
check 'for sur plusieurs lignes'        "for f in 1 2${NL}do${NL}  say f\$f${NL}done" "f1${NL}f2" 0
check 'for avec un fichier'             'newfile a.txt b.txt; for f in $(list); do say fichier $f; done' "fichier a.txt${NL}fichier b.txt" 0
check 'for imbriqués'                   'for a in 1 2; do for b in x y; do say $a$b; done; done' "1x${NL}1y${NL}2x${NL}2y" 0
check 'if dans un for'                  'for i in 1 2 3; do if test $i = 2; then say deux; fi; done' "deux" 0
check 'variable visible après le for'   'for x in a b; do true; done; say $x' "b" 0

# ---------- erreurs de syntaxe ----------
check 'fi sans if -> 2'                 'fi'                             "" 2
check 'done sans boucle -> 2'           'done; say jamais'               "" 2
check 'then sans if -> 2'               'then say x'                     "" 2
check 'if sans then -> 2'               'if true; say x; fi'             "" 2
check 'for sans in -> 2'                'for x a b; do say $x; done'     "" 2
check 'for nom invalide -> 2'           'for 1x in a; do say a; done'    "" 2
check 'bloc pas fermé à la fin -> 2'    'if true; then say x'            "" 2
check 'le shell continue après erreur'  'fi'"$NL"'say ok'                "ok" 0

# ---------- mode script : ./ocsh fichier ----------
check_script 'ocsh fichier : exécute et quitte' "say un${NL}say deux" "un${NL}deux" 0
check_script 'code de sortie = dernière commande' "say a${NL}false" "a" 1
check_script 'quit 5 dans le script'    "say a${NL}quit 5${NL}say jamais" "a" 5
check_script 'pas de prompt, pas de .ocshrc' "say seul" "seul" 0
check_script 'commentaires et lignes vides' "# titre${NL}${NL}say x # fin${NL}   ${NL}say y" "x${NL}y" 0
check_script 'bloc sur plusieurs lignes' "for i in 1 2 3${NL}do${NL}  if test \$i != 2${NL}  then${NL}    say \$i${NL}  fi${NL}done" "1${NL}3" 0
check_script 'variables entre lignes'   "X=bonjour${NL}say \$X" "bonjour" 0
check_script 'erreur puis suite'        "say \"non fermé${NL}say suite" "suite" 0
check_script 'bloc non fermé -> 2'      "while true${NL}do${NL}say x" "" 2

printf 'say depuis_rc\n' > "$TMP/home/.ocshrc"
check_script '.ocshrc ignoré en mode script' "say s" "s" 0
rm "$TMP/home/.ocshrc"

out="$(cd "$TMP/w" && "$OCSH" "$TMP/absent.ocsh" 2>&1)"; code=$?
[ $code -eq 127 ] && echo "$out" | grep -q absent \
    && ok 'script introuvable -> 127 + message' || ko 'script absent' "[$out] $code"

# Shebang : un script exécutable lancé directement.
printf '#!%s\nsay "shebang ok"\n' "$OCSH" > "$TMP/exe.ocsh"
chmod +x "$TMP/exe.ocsh"
out="$("$TMP/exe.ocsh")"
[ "$out" = "shebang ok" ] && ok 'script avec #! exécutable directement' || ko 'shebang' "[$out]"

# Exemple livré avec le projet
if [ -f "$DIR/../examples/demo.ocsh" ]; then
    out="$(cd "$TMP/w" && HOME="$TMP/home" "$OCSH" "$DIR/../examples/demo.ocsh" 2>&1)"; code=$?
    [ $code -eq 0 ] && ok "examples/demo.ocsh s'exécute sans erreur" || ko 'demo.ocsh' "$out"
fi

echo "--- Jalon 6 (script) : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
