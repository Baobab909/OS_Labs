CC = gcc
CFLAGS = -Wall -Wextra

all: libimpl1.so libimpl2.so program1 program2

libimpl1.so: impl1.c contracts.h
	$(CC) $(CFLAGS) -fPIC -shared impl1.c -o libimpl1.so

libimpl2.so: impl2.c contracts.h
	$(CC) $(CFLAGS) -fPIC -shared impl2.c -o libimpl2.so

program1: main1.c contracts.h libimpl1.so
	$(CC) $(CFLAGS) main1.c -L. -limpl1 -Wl,-rpath,'$$ORIGIN' -o program1

program2: main2.c
	$(CC) $(CFLAGS) main2.c -o program2 -ldl

clean:
	rm -f libimpl1.so libimpl2.so program1 program2

.PHONY: all clean