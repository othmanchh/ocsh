#!/bin/bash
# Vérification mémoire de ocsh avec valgrind (Linux).
# Usage : bash tests/valgrind.sh [chemin/vers/ocsh]
#   (sudo apt install valgrind ; compiler avec « make », pas « make debug »)
#
# ocsh exécute une série de commandes qui utilisent toutes les fonctions
# du shell, puis valgrind vérifie qu'aucun bloc mémoire n'est perdu
# (« definitely lost » / « indirectly lost »). La mémoire « still
# reachable » de readline n'est pas une fuite (elle reste accessible).

DIR="$(cd "$(dirname "$0")" && pwd)"
OCSH="${1:-$DIR/../code/ocsh}"
command -v valgrind > /dev/null || { echo "valgrind absent : sudo apt install valgrind"; exit 1; }
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

cat > "$TMP/commandes.txt" <<'IN'
say hello > f.txt
show f.txt -> wc -l
say a >> f.txt; show < f.txt -> tr a-z A-Z
list -> sort -> head -3
export X=bonjour; say $X ${X}t "$X  w" '$X' [$NEXISTEPAS]
L="a  b"; printf [%s] $L "$L"; say
say $(say sous-shell) `path`
X=$(show f.txt -> wc -l)
for i in 1 2 3; do if test $i = 2; then say deux; else say $i; fi; done
N=0; while test $N -lt 3; do N=$(expr $N + 1); done; say $N
sleep 0.2 > /dev/null &
sleep 5 > /dev/null &
kill -STOP $!
jobs
bg
kill $!
go /; go -; path
inconnu; say $?
say "non fermé
fi
past 3
!!
info > /dev/null
quit 0
IN

run_vg() {   # run_vg <nom> <commande ocsh...>
    valgrind --leak-check=full --show-leak-kinds=definite,indirect \
             --errors-for-leak-kinds=definite,indirect --error-exitcode=99 \
             --child-silent-after-fork=yes --log-file="$TMP/$1.log" "${@:2}" \
             > /dev/null 2>&1
    local code=$?
    echo "== $1 : code de sortie $code"
    grep -E "definitely lost|indirectly lost|ERROR SUMMARY" "$TMP/$1.log"
    [ "$code" -ne 99 ]
}

cd "$TMP" || exit 1
ok=0
run_vg interactif "$OCSH" < "$TMP/commandes.txt" || ok=1
run_vg script "$OCSH" "$DIR/../examples/demo.ocsh" < /dev/null || ok=1
[ $ok -eq 0 ] && echo "--- valgrind : aucune fuite, aucune erreur" \
              || echo "--- valgrind : PROBLÈME (voir les lignes ci-dessus)"
exit $ok
