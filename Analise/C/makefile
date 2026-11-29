CC = clang
CFLAGS = -std=c17 -Wall -Wextra -pedantic -O2
LDLIBS = -lm

NOME = analisador
FONTE = $(NOME).c
OBJETO = $(NOME).o
ASSEMBLY = $(NOME).s

ifeq ($(OS),Windows_NT)
	BINARIO = $(NOME).exe
else
	BINARIO = $(NOME)
endif

.PHONY: all bin obj asm run clean

all: bin

bin: $(BINARIO)

obj: $(OBJETO)

asm: $(ASSEMBLY)

$(BINARIO): $(OBJETO)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

$(OBJETO): $(FONTE)
	$(CC) $(CFLAGS) -c $< -o $@

$(ASSEMBLY): $(FONTE)
	$(CC) $(CFLAGS) -S $< -o $@

run: $(BINARIO)
	./$(BINARIO)

clean:
	$(RM) $(OBJETO) $(ASSEMBLY) $(BINARIO)
