#!/usr/bin/env python3
"""
Tests interactifs de ocsh dans un vrai pseudo-terminal (pty).

Les touches (Tab, Ctrl-C, Ctrl-D, flèche haut) n'ont de sens que dans un
terminal : ce script lance ocsh dans un pty, « tape » des touches, et
vérifie ce qui s'affiche.
Usage : python3 tests/tty_test.py chemin/ocsh [1 si compilé avec readline]
Sans readline, les tests de Tab et des flèches sont sautés.
"""
import os
import pty
import re
import select
import sys
import time

OCSH = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "code/ocsh")
READLINE = len(sys.argv) > 2 and sys.argv[2] == "1"
passed = failed = 0


received = ""  # sortie du terminal lue mais pas encore examinée


def pump(fd, seconds):
    """Lit la sortie du terminal pendant `seconds`, comme le ferait un vrai
    terminal (qui affiche en continu) : la sortie ne s'accumule jamais."""
    global received
    end = time.time() + seconds
    while time.time() < end:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if ready:
            try:
                received += os.read(fd, 4096).decode(errors="replace")
            except OSError:
                break


def read_until(fd, pattern, timeout=3.0):
    """Attend que `pattern` apparaisse ; renvoie tout ce qui a été reçu
    jusque-là (et l'oublie pour la suite)."""
    global received
    end = time.time() + timeout
    while time.time() < end and pattern not in received:
        pump(fd, 0.05)
    out, received = received, ""
    return out


def type_keys(fd, keys):
    """Tape des touches puis laisse 0,3 s au shell pour réagir, comme un
    humain, en continuant à lire la sortie."""
    os.write(fd, keys)
    pump(fd, 0.3)


def start():
    """Lance ocsh dans un pty ; renvoie (pid, fd du terminal maître)."""
    pid, fd = pty.fork()
    if pid == 0:
        os.environ["HOME"] = "/nonexistent"  # pas de .ocshrc
        os.execv(OCSH, [OCSH])
    read_until(fd, "ocsh> ")
    return pid, fd


def printed(word, out):
    """Vrai si `word` apparaît comme LIGNE DE SORTIE (et non dans l'écho de
    la frappe) : précédé d'un retour à la ligne (\\n, ou \\r avec readline)."""
    return re.search(r"[\r\n]" + re.escape(word) + r"\r\n", out) is not None


def check(name, ok, out=""):
    global passed, failed
    print(("OK   " if ok else "FAIL ") + name)
    if not ok and out:
        print("     reçu :", repr(out[-200:]))
    if ok:
        passed += 1
    else:
        failed += 1


def finish(pid, fd):
    """Envoie Ctrl-D et renvoie le code de sortie de ocsh. On continue à
    lire le terminal en attendant : un processus qui ferme un terminal
    attend que sa sortie ait été lue."""
    os.write(fd, b"\x04")
    end = time.time() + 5
    while time.time() < end:
        done, status = os.waitpid(pid, os.WNOHANG)
        if done:
            os.close(fd)
            return os.waitstatus_to_exitcode(status)
        pump(fd, 0.1)
    return -1  # ocsh n'a pas quitté


print("=== Tests interactifs (pty) :", OCSH)

pid, fd = start()
if READLINE:
    type_keys(fd, b"osi\t\n")         # Tab complète « osi » -> osinfo
    out = read_until(fd, "UIR/ESIN")
    check("Tab complète osi -> osinfo",
          "Systèmes d'Exploitation -- UIR/ESIN" in out)

    read_until(fd, "ocsh> ", 0.5)
    type_keys(fd, b"say \x1b[A\n")     # flèche haut : rappel de la commande
    type_keys(fd, b"\x15say rappel\n") # (Ctrl-U efface la ligne)
    type_keys(fd, b"\x1b[A\n")         # flèche haut puis Entrée
    out = read_until(fd, "rappel\r\nocsh> rappel", 2) + read_until(fd, "zzz", 0.5)
    check("flèche haut rappelle la commande précédente",
          out.count("rappel") >= 3)
else:
    print("SKIP Tab et flèches (ocsh compilé sans readline)")

type_keys(fd, b"say abc\x03")          # Ctrl-C au prompt : ligne abandonnée
type_keys(fd, b"say vivant\n")
out = read_until(fd, "vivant\r\n\x1b", 2) + read_until(fd, "ocsh> ", 1)
check("Ctrl-C au prompt : ligne abandonnée, le shell survit",
      printed("vivant", out) and not printed("abc", out))

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"sleep 100\n")          # Ctrl-C pendant une commande
pump(fd, 0.5)
start_t = time.time()
type_keys(fd, b"\x03")
read_until(fd, "ocsh> ", 3)
type_keys(fd, b"say $?\n")
out = read_until(fd, "130\r\n", 2)
check("Ctrl-C pendant sleep 100 : sleep tué, $? = 130",
      printed("130", out) and time.time() - start_t < 3, out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"for x in a b\n")       # bloc sur plusieurs lignes : « > »
out = read_until(fd, "> ", 2)
type_keys(fd, b"do say [$x]\n")
type_keys(fd, b"done\n")
out += read_until(fd, "[b]\r\n", 2)
check("bloc sur plusieurs lignes : prompt « > » puis exécution",
      re.search(r"(\n|\x1b\[\?2004h)> do", out) is not None
      and printed("[a]", out)
      and printed("[b]", out), out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"while true; do sleep 1; done\n")   # Ctrl-C arrête la boucle
pump(fd, 0.5)
start_t = time.time()
type_keys(fd, b"\x03")
out = read_until(fd, "ocsh> ", 3)
check("Ctrl-C arrête une boucle while infinie",
      "ocsh> " in out and time.time() - start_t < 3, out)
type_keys(fd, b"say fin\n")
read_until(fd, "fin\r\n", 2)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"sleep 100\n")          # Ctrl-Z : stoppe la commande
pump(fd, 0.3)
type_keys(fd, b"\x1a")
out = read_until(fd, "ocsh> ", 3)
check("Ctrl-Z stoppe sleep 100 et rend le prompt",
      "Stoppé" in out and "sleep 100" in out, out)

type_keys(fd, b"jobs\n")
out = read_until(fd, "ocsh> ", 2)
check("jobs : [1] Stoppé", "[1]  Stoppé    sleep 100" in out, out)

type_keys(fd, b"bg\n")
out = read_until(fd, "ocsh> ", 2)
type_keys(fd, b"jobs\n")
out += read_until(fd, "ocsh> ", 2)
check("bg : la tâche repart en arrière-plan",
      "[1]  sleep 100 &" in out and "[1]  En cours  sleep 100" in out, out)

type_keys(fd, b"fg\n")                 # fg puis Ctrl-C : la tâche meurt
pump(fd, 0.3)
type_keys(fd, b"\x03")
read_until(fd, "ocsh> ", 3)
type_keys(fd, b"say $?\n")
out = read_until(fd, "130\r\n", 2)
check("fg au premier plan, puis Ctrl-C : $? = 130", printed("130", out), out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"sleep 60 &\n")         # tâche lancée avec &, puis fg :
type_keys(fd, b"fg\n")                 # Ctrl-C doit la tuer (SIGINT ne doit
pump(fd, 0.3)                          # pas rester ignoré)
type_keys(fd, b"\x03")
read_until(fd, "ocsh> ", 3)
type_keys(fd, b"say $?\n")
out = read_until(fd, "130\r\n", 2)
check("sleep 60 & puis fg puis Ctrl-C : $? = 130", printed("130", out), out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"sleep 1 &\n")          # tâche finie AVANT le fg :
pump(fd, 1.5)                          # fg doit d'abord dire « Terminé »
type_keys(fd, b"fg\n")
out = read_until(fd, "aucune", 2) + read_until(fd, "ocsh> ", 1)
check("fg sur une tâche déjà finie : « Terminé » puis « aucune tâche »",
      "Terminé   sleep 1" in out and "aucune tâche" in out, out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"sleep 0.2 &\n")        # fin d'une tâche signalée au prompt
pump(fd, 0.6)
type_keys(fd, b"\n")
out = read_until(fd, "Terminé", 2) + read_until(fd, "ocsh> ", 1)
check("fin d'une tâche & signalée : [1] Terminé",
      "[1]  Terminé   sleep 0.2" in out, out)

read_until(fd, "ocsh> ", 1)
type_keys(fd, b"\x1a")                 # Ctrl-Z au prompt : le shell continue
type_keys(fd, b"say toujours\n")
out = read_until(fd, "toujours\r\n\x1b", 2) + read_until(fd, "ocsh> ", 1)
check("Ctrl-Z au prompt n'arrête pas le shell", printed("toujours", out), out)

read_until(fd, "ocsh> ", 1)
code = finish(pid, fd)
check("Ctrl-D quitte (code de la dernière commande : 0)", code == 0)

print(f"--- Tests interactifs : {passed} réussi(s), {failed} échec(s)")
sys.exit(0 if failed == 0 else 1)
