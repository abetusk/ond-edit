# SPDX-License-Identifier: CC0-1.0
#
# To the extent possible under law, the authors have waived all copyright
# and related or neighboring rights to this file (CC0 1.0 Universal, see
# LICENSE).
#

CC     ?= cc
AR     ?= ar
CFLAGS ?= -O2 -Wall -Wextra -std=c99 -pedantic

all: ondedit libondedit.a

ondedit: main.c ondedit.c ondedit.h
	$(CC) $(CFLAGS) -o $@ main.c ondedit.c

ondedit.o: ondedit.c ondedit.h
	$(CC) $(CFLAGS) -c -o $@ ondedit.c

libondedit.a: ondedit.o
	$(AR) rcs $@ ondedit.o

clean:
	rm -f ondedit ondedit.o libondedit.a

.PHONY: all clean
