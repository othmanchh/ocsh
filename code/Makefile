# Makefile de ocsh
#
#   make         compile le shell (cible all)
#   make test    compile puis lance tous les scripts tests/mN.sh
#   make debug   recompile avec AddressSanitizer + UndefinedBehaviorSanitizer
#   make clean   supprime les fichiers produits

CC      = cc
# -D_POSIX_C_SOURCE=200809L : en mode -std=c99 strict, les fonctions POSIX
# récentes (getline, strdup...) sont cachées ; cette macro les rend visibles.
CFLAGS  = -Wall -Wextra -std=c99 -g -D_POSIX_C_SOURCE=200809L
LDFLAGS =

SRCS = main.c parser.c exec.c builtins.c signals.c expand.c
OBJS = $(SRCS:.c=.o)
BIN  = ocsh

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

# Dépendances vers les en-têtes : si un .h change, on recompile.
main.o:     main.c parser.h exec.h shell.h signals.h
parser.o:   parser.c parser.h shell.h expand.h
exec.o:     exec.c exec.h parser.h shell.h builtins.h signals.h
builtins.o: builtins.c builtins.h parser.h shell.h expand.h
signals.o:  signals.c signals.h
expand.o:   expand.c expand.h shell.h

debug: CFLAGS  += -fsanitize=address,undefined -fno-omit-frame-pointer
debug: LDFLAGS += -fsanitize=address,undefined
debug: clean $(BIN)

test: $(BIN)
	@for t in ../tests/m*.sh; do bash "$$t" ./$(BIN) || exit 1; done

clean:
	rm -f $(OBJS) $(BIN)
	rm -rf $(BIN).dSYM

.PHONY: all clean test debug
