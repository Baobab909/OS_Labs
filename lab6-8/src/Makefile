CC = gcc
CFLAGS = -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -O2
LDLIBS = -lzmq

.PHONY: all clean

all: controller worker

controller: main.o tree.o messages.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

worker: worker.o timer.o messages.o
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

main.o: main.c tree.h messages.h
tree.o: tree.c tree.h messages.h
messages.o: messages.c messages.h
worker.o: worker.c messages.h timer.h	§e
timer.o: timer.c timer.h

clean:
	rm -f *.o controller worker