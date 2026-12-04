#!/bin/bash
# Tests du Jalon 5 : $(...), `...`, .ocshrc, historique (past, !!, !n),
# commentaires. (Tab, flèches et Ctrl-C au clavier : tests/tty_test.py)
# Usage : bash tests/m5.sh [chemin/vers/ocsh]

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

# check <description> <entrée (sans \n final)> <stdout attendu> <code attendu>
check() {
    local out code
    out="$(cd "$TMP/w" && printf '%s\n' "$2" | HOME="$TMP/home" timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then ok "$1"
    else ko "$1" "attendu : [$3] code $4" "obtenu  : [$out] code $code" \
            "stderr  : [$(cat "$TMP/err")]"; fi
}

echo "=== Jalon 5 : $OCSH ==="

# ---------- substitution de commande ----------
check '$(say a)'                        'say [$(say a)]'                 "[a]" 0
check 'backquotes `say a`'              'say [`say a`]'                  "[a]" 0
check '$(...) vide'                     'say [$()]'                      "[]" 0
check '$( ) avec des espaces'           'say [$(  )]'                    "[]" 0
check 'sortie vide (true)'              'say [$(true)]'                  "[]" 0
check 'plusieurs lignes : découpées'    'printf [%s] $(printf "a\nb\nc")' "[a][b][c]" 0
check 'plusieurs lignes entre "..."'    'say "$(printf "a\nb")"'         "a${NL}b" 0
check '\n finaux retirés'               'say "[$(printf "x\n\n\n")]"'    "[x]" 0
check 'imbriquée $(say $(say x))'       'say $(say $(say x))'            "x" 0
check 'avec un pipe dedans'             'say $(say abc -> tr a-z A-Z)'   "ABC" 0
check 'avec un alias dedans'            'newfile f1'"$NL"'say $(list)'   "f1" 0
check 'dans une affectation'            'X=$(say val)'"$NL"'say $X'      "val" 0
check 'collée à du texte'               'say pre$(say mid)post'          "premidpost" 0
check 'en simples : littéral'           "say '\$(say x)'"                "\$(say x)" 0
check 'parenthèses entre guillemets'    'say $(say ")")'                 ")" 0
check 'commande externe'                'say $(echo externe)'            "externe" 0
check '$(path) = path'                  'go /'"$NL"'say $(path)'         "/" 0
check 'gros volume (pas d interblocage)' 'say $(seq 1 50000) -> wc -w -> tr -d " "' "50000" 0
check 'commande inconnue : vide'        'say [$(inconnu)]'               "[]" 0
check 'go dans $(...) : sans effet'     'say $(go /)'"$NL"'path'         "${NL}$TMP/w" 0
check '$( non fermé -> 2'               'say $(say a'                    "" 2
check '` non fermé -> 2'                'say `say a'                     "" 2
check 'quit dans $(...) : shell vivant' 'say [$(quit 3)]'"$NL"'say vivant' "[]${NL}vivant" 0

# ---------- commentaires ----------
check 'ligne de commentaire'            '# rien'"$NL"'say ok'            "ok" 0
check 'commentaire en fin de ligne'     'say a # b c'                    "a" 0
check '# dans un mot : pas un commentaire' 'say a#b'                     "a#b" 0
check '# entre guillemets'              'say "#pas" '"'#non'"            "#pas #non" 0

# ---------- historique ----------
check 'past numéroté'                   'say a'"$NL"'say b'"$NL"'past' \
      "a${NL}b${NL}    1  say a${NL}    2  say b${NL}    3  past" 0
check 'past n : les n dernières'        'say a'"$NL"'say b'"$NL"'past 2' \
      "a${NL}b${NL}    2  say b${NL}    3  past 2" 0
check 'lignes vides non mémorisées'     $'say a\n\n   \npast' \
      "a${NL}    1  say a${NL}    2  past" 0
check '!! rappelle et affiche'          'say a'"$NL"'!!'                 "a${NL}say a${NL}a" 0
check '!! avec suite : !! -> tr'        'say abc'"$NL"'!! -> tr a-z A-Z' "abc${NL}say abc -> tr a-z A-Z${NL}ABC" 0
check '!n'                              'say un'"$NL"'say deux'"$NL"'!1' "un${NL}deux${NL}say un${NL}un" 0
check '!! est mémorisé en clair'        'say a'"$NL"'!!'"$NL"'past'      "a${NL}say a${NL}a${NL}    1  say a${NL}    2  say a${NL}    3  past" 0
check '!99 inexistant -> 1'             'say a'"$NL"'!99'                "a" 1
check '!! sans historique -> 1'         '!!'                             "" 1
check '! seul ou !x : inchangé'         'say a!b'                        "a!b" 0
check 'past abc -> 1'                   'past abc'                       "" 1

# ---------- .ocshrc ----------
printf 'export DEPUIS_RC=oui\n# commentaire\nsay rc_home\n' > "$TMP/home/.ocshrc"
check '~/.ocshrc exécuté au démarrage'  'say $DEPUIS_RC'                 "rc_home${NL}oui" 0
printf 'say rc_local\nLOCAL=1\n' > "$TMP/w/.ocshrc"
check '~/.ocshrc puis ./.ocshrc'        'say $LOCAL'                     "rc_home${NL}rc_local${NL}1" 0
check '.ocshrc pas dans l historique'   'past'                           "rc_home${NL}rc_local${NL}    1  past" 0
out="$(cd "$TMP/home" && printf 'say fin\n' | HOME="$TMP/home" "$OCSH")"
[ "$out" = "rc_home${NL}fin" ] && ok 'dans $HOME : .ocshrc exécuté une seule fois' \
                               || ko 'rc en double' "[$out]"
rm "$TMP/w/.ocshrc"
printf 'say avant\nquit 7\nsay jamais\n' > "$TMP/home/.ocshrc"
check 'quit dans .ocshrc arrête tout'   'say jamais2'                    "avant" 7
# O_CLOEXEC : une commande lancée depuis .ocshrc ne doit pas hériter du
# descripteur ouvert sur ce fichier. ocsh est lancé avec « 3<&- » (fd 3
# libre) : open() lui donne donc le numéro 3. Dans le fils, « <&3 » ne
# réussit que si le descripteur 3 existe encore (hérité).
printf "sh -c 'true <&3 2>/dev/null && echo herite || echo ferme'\n" > "$TMP/home/.ocshrc"
out="$(cd "$TMP/w" && printf '' | HOME="$TMP/home" "$OCSH" 3<&- 2>/dev/null)"
[ "$out" = "ferme" ] && ok '.ocshrc ouvert avec O_CLOEXEC (non hérité par les fils)' \
                     || ko 'descripteur de .ocshrc hérité (O_CLOEXEC manquant)' "[$out]"
printf 'say "non fermé\nsay suite\n' > "$TMP/home/.ocshrc"
check 'erreur dans .ocshrc : on continue' 'say ok'                       "suite${NL}ok" 0

echo "--- Jalon 5 : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
