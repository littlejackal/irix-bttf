# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
# Run "make" here on the SGI. -mips3 runs on every machine from the R4000 up,
# and an O2 or Octane too. With gcc: make CC=gcc CFLAGS="-O1 -mabi=n32 -mips3"
# Keep -O1: at -O2, MIPSpro 7.4.4m gets the signing code wrong.
CC = cc
CFLAGS = -n32 -mips3 -O1

all: chromium chromium-settings

chromium: chromium.c
	$(CC) $(CFLAGS) -o chromium chromium.c -lX11

# The settings window needs Motif, which comes with IRIX's development libraries.
chromium-settings: chromium-settings.c
	$(CC) $(CFLAGS) -o chromium-settings chromium-settings.c -lXm -lXt -lX11

clean:
	rm -f chromium chromium.o chromium-settings chromium-settings.o
