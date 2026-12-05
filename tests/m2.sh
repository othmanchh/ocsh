#!/bin/bash
# Tests du Jalon 2 : builtins, alias, redirections > >> <.
# Usage : bash tests/m2.sh [chemin/vers/ocsh]
#
# Rappel : le code de sortie de ocsh = code de la dernière commande.
# C'est ce qui permet de tester $? avant que $? existe (Jalon 4).

DIR="$(cd "$(dirname "$0")" && pwd)"
OCSH="${1:-$DIR/../code/ocsh}"
OCSH="$(cd "$(dirname "$OCSH")" && pwd)/$(basename "$OCSH")"
TMP="$(cd "$(mktemp -d)" && pwd -P)"   # chemin réel (macOS : /private/var/...)
trap 'chmod -R u+w "$TMP"; rm -rf "$TMP"' EXIT
pass=0
fail=0

# check <description> <entrée> <stdout attendu> <code attendu>
# ocsh est lancé dans un dossier de travail vide : $TMP/w
check() {
    local out code
    out="$(cd "$TMP/w" && printf '%s' "$2" | timeout 10 "$OCSH" 2>"$TMP/err")"
    code=$?
    if [ "$out" = "$3" ] && [ "$code" -eq "$4" ]; then
        echo "OK   $1"
        pass=$((pass + 1))
    else
        echo "FAIL $1"
        echo "     attendu : [$3] code $4"
        echo "     obtenu  : [$out] code $code"
        echo "     stderr  : [$(cat "$TMP/err")]"
        fail=$((fail + 1))
    fi
}

check_err() {
    if grep -q -- "$2" "$TMP/err"; then
        echo "OK   $1"; pass=$((pass + 1))
    else
        echo "FAIL $1 (stderr = [$(cat "$TMP/err")])"; fail=$((fail + 1))
    fi
}

# Remet à zéro le dossier de travail avant un groupe de tests.
reset_dir() { chmod -R u+w "$TMP/w" 2>/dev/null; rm -rf "$TMP/w"; mkdir -p "$TMP/w"; }

echo "=== Jalon 2 : $OCSH ==="
reset_dir

# ---------- say / osinfo / info ----------
check "say"                     $'say hello\n'            "hello" 0
check "say plusieurs mots"      $'say a   b\tc\n'         "a b c" 0
check "say sans argument"       $'say\n'                  "" 0
check "osinfo (texte exact)"    $'osinfo\n'  "Systèmes d'Exploitation -- UIR/ESIN" 0
out="$(printf 'info\n' | "$OCSH")"
if echo "$out" | grep -q "^  go " && echo "$out" | grep -q "list *-> ls"; then
    echo "OK   info liste builtins et alias"; pass=$((pass + 1))
else
    echo "FAIL info"; fail=$((fail + 1))
fi
check "ordre say/externe (fflush avant fork)" $'say a\necho b\nsay c\n' $'a\nb\nc' 0

# ---------- path / go ----------
mkdir -p "$TMP/w/sub/deep" "$TMP/home"
check "path"                    $'path\n'                 "$TMP/w" 0
check "go dossier puis path"    $'go sub\npath\n'         "$TMP/w/sub" 0
check "go .. puis path"         $'go sub/deep\ngo ..\npath\n' "$TMP/w/sub" 0
check "go : le fils hérite du dossier (pwd externe)" $'go sub\npwd\n' "$TMP/w/sub" 0
out="$(cd "$TMP/w" && printf 'go\npath\n' | HOME="$TMP/home" "$OCSH")"
[ "$out" = "$TMP/home" ] && { echo "OK   go sans argument -> HOME"; pass=$((pass+1)); } \
                          || { echo "FAIL go sans argument : [$out]"; fail=$((fail+1)); }
check "go - (affiche et revient)" $'go sub\ngo -\npath\n' "$TMP/w"$'\n'"$TMP/w" 0
check "go dossier inexistant -> 1" $'go nexistepas\n'     "" 1
check_err "message d'erreur go"    "go: nexistepas"
check "go trop d'arguments -> 1"   $'go a b\n'            "" 1
out="$(cd "$TMP/w" && printf 'go -\n' | env -u OLDPWD "$OCSH" 2>&1)"; code=$?
[ $code -eq 1 ] && echo "$out" | grep -q OLDPWD \
    && { echo "OK   go - sans OLDPWD -> 1"; pass=$((pass+1)); } \
    || { echo "FAIL go - sans OLDPWD [$out] $code"; fail=$((fail+1)); }
check "le shell survit à un go raté" $'go nope\nsay ok\n' "ok" 0

# ---------- quit ----------
check "quit -> 0"               $'quit\nsay jamais\n'     "" 0
check "quit 42"                 $'quit 42\n'              "" 42
check "quit après false -> 1"   $'false\nquit\n'          "" 1
check "quit 256 -> 0 (modulo 256)" $'quit 256\n'          "" 0
check "quit abc -> 2"           $'quit abc\n'             "" 2

# ---------- export ----------
check "export puis printenv"    $'export FOO=bar\nprintenv FOO\n' "bar" 0
check "export valeur vide"      $'export V=\nprintenv V\n' "" 0
check "export sans = -> 1"      $'export FOO\n'           "" 1
check "export nom invalide -> 1" $'export 1X=a\n'         "" 1

# ---------- alias ----------
reset_dir
check "newfile + list"          $'newfile b\nnewfile a\nlist\n'  $'a\nb' 0
check "newdir + list"           $'newdir d\nlist\n'       $'a\nb\nd' 0
check "list avec arguments"     $'list -d d\n'            "d" 0
check "copy + show"             $'say contenu > a\ncopy a c\nshow c\n' "contenu" 0
check "move"                    $'move c e\nlist\n'       $'a\nb\nd\ne' 0
check "del"                     $'del a b e\nlist\n'      "d" 0
check "show fichier absent -> 1" $'show absent\n'         "" 1
check_err "erreur affichée par cat (argv[0] remplacé)" "cat"

# ---------- redirections ----------
reset_dir
check "say > f puis show f (démo)" $'say hello > f.txt\nshow f.txt\n' "hello" 0
check "> écrase"                $'say a > f\nsay b > f\nshow f\n'     "b" 0
check ">> ajoute"               $'say a > f\nsay b >> f\nshow f\n'    $'a\nb' 0
check ">> crée le fichier"      $'say x >> neuf\nshow neuf\n'          "x" 0
check "< entrée"                $'say abc > f\ntr a-z A-Z < f\n'      "ABC" 0
check "sans espaces : > >> <"   $'say a>f\nsay b>>f\nshow<f\n'        $'a\nb' 0
check "< et > combinés"         $'say abc > f\ntr a-z A-Z < f > g\nshow g\n' "ABC" 0
check "externe > f"             $'echo ext > f\nshow f\n'             "ext" 0
check "stdout restauré après builtin >" $'say cache > f\nsay visible\n' "visible" 0
check "plusieurs > : le dernier gagne, f1 jamais créé" \
      $'say x > f1 > f2\nshow f2\nshow f1\n' "x" 1

printf 'protege\n' > "$TMP/w/ro"; chmod 444 "$TMP/w/ro"
check "> fichier protégé (builtin) -> 1" $'say x > ro\n'    "" 1
check_err "message d'erreur open"         "ro: Permission denied"
check "> fichier protégé (externe) -> 1" $'echo x > ro\n'   "" 1
check "fichier protégé inchangé"         $'show ro\n'       "protege" 0
check "> dans dossier inexistant -> 1"   $'say x > nope/f\n' "" 1
check "< fichier absent -> 1"            $'show < absent\n'  "" 1
check "< absent : commande non lancée"   $'say x < absent\nsay apres\n' "apres" 0

check "> sans fichier -> 2"     $'say >\n'                "" 2
check_err "message de syntaxe"  "erreur de syntaxe"
check "> > f -> 2"              $'say > > f\n'            "" 2
check "< sans fichier -> 2"     $'show <\n'               "" 2
check "> f seul -> 2"           $'> f\n'                  "" 2

echo "--- Jalon 2 : $pass réussi(s), $fail échec(s)"
[ "$fail" -eq 0 ]
