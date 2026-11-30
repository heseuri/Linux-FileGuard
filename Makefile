CC = gcc
CPPFLAGS += -D_GNU_SOURCE
CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS += -lcrypto -lsqlite3

objects = main.o monitor.o hash.o database.o

.PHONY: all test clean
all: fileguard

fileguard: $(objects)
	$(CC) $(LDFLAGS) -o $@ $(objects) $(LDLIBS)

main.o: database.h monitor.h hash.h
monitor.o: monitor.h database.h hash.h
hash.o: hash.h
database.o: database.h hash.h

test: fileguard
	sh tests/scenario.sh

clean:
	$(RM) fileguard $(objects)
