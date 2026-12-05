# Makefile de ocsh
#
#   make         compile le shell (cible all)
#   make run     compile puis lance le shell interactif
#   make test    compile puis lance tous les scripts tests/mN.sh
#   make debug   recompile avec AddressSanitizer + UndefinedBehaviorSanitizer
#                (ensuite, « make clean && make » pour revenir à la version
#                normale : make ne voit pas que les .o ont été compilés
#                avec d'autres options)
#   make clean   supprime les fichiers produits

CC      = cc
# -D_POSIX_C_SOURCE=200809L : en mode -std=c99 strict, les fonctions POSIX
# récentes (getline, strdup...) sont cachées ; cette macro les rend visibles.
CFLAGS  = -Wall -Wextra -std=c99 -g -D_POSIX_C_SOURCE=200809L
LDFLAGS =
LDLIBS  =

# --- readline (optionnelle) -------------------------------------------
# Si la bibliothèque GNU readline est installée, on l'utilise : flèches,
# historique, complétion avec Tab. Sinon ocsh utilise getline().
#   Linux : sudo apt install libreadline-dev     macOS : brew install readline
# « make READLINE=0 » force la version sans readline.
# Le test : compiler un mini-programme qui utilise readline ; s'il compile,
# la bibliothèque est là.
READLINE ?= 1
RL_PREFIX := $(firstword $(wildcard /opt/homebrew/opt/readline /usr/local/opt/readline))
ifneq ($(RL_PREFIX),)
RL_CFLAGS = -I$(RL_PREFIX)/include
RL_LIBS   = -L$(RL_PREFIX)/lib
endif
ifeq ($(READLINE),1)
HAVE_READLINE := $(shell printf '\043include <stdio.h>\n\043include <readline/readline.h>\nint main(void){rl_signal_event_hook=0;return 0;}\n' | $(CC) $(RL_CFLAGS) -x c - $(RL_LIBS) -lreadline -o /dev/null 2>/dev/null && echo 1)
endif
ifeq ($(HAVE_READLINE),1)
CFLAGS += -DUSE_READLINE $(RL_CFLAGS)
LDLIBS += $(RL_LIBS) -lreadline
endif

SRCS = main.c parser.c exec.c builtins.c signals.c expand.c history.c \
       input.c script.c control.c jobs.c
OBJS = $(SRCS:.c=.o)
BIN  = ocsh

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS) $(LDLIBS)

# Dépendances vers les en-têtes : si un .h change, on recompile.
HDR_SHELL = shell.h history.h jobs.h
main.o:     main.c input.h script.h signals.h $(HDR_SHELL)
parser.o:   parser.c parser.h expand.h $(HDR_SHELL)
exec.o:     exec.c exec.h parser.h builtins.h script.h signals.h $(HDR_SHELL)
builtins.o: builtins.c builtins.h parser.h expand.h $(HDR_SHELL)
signals.o:  signals.c signals.h
expand.o:   expand.c expand.h exec.h parser.h $(HDR_SHELL)
history.o:  history.c history.h
input.o:    input.c input.h signals.h builtins.h parser.h $(HDR_SHELL)
script.o:   script.c script.h control.h expand.h signals.h $(HDR_SHELL)
jobs.o:     jobs.c parser.h signals.h $(HDR_SHELL)
control.o:  control.c control.h exec.h expand.h parser.h signals.h $(HDR_SHELL)

debug: CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
debug: LDFLAGS += -fsanitize=address,undefined
debug: clean $(BIN)

run: $(BIN)
	./$(BIN)

test: $(BIN)
	@for t in ../tests/m*.sh; do bash "$$t" ./$(BIN) || exit 1; done
	@python3 ../tests/tty_test.py ./$(BIN) $(HAVE_READLINE)

clean:
	rm -f $(OBJS) $(BIN)
	rm -rf $(BIN).dSYM

.PHONY: all clean test debug run
