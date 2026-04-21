CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -std=c99 -D_POSIX_C_SOURCE=200809L

all: ols_dump

ols_dump: ols_dump.o ols.o
	$(CC) $(CFLAGS) -o $@ $^

ols.o:      ols.c ols.h
ols_dump.o: ols_dump.c ols.h

clean:
	rm -f *.o ols_dump

.PHONY: all clean
