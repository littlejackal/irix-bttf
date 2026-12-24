# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
# Build the viewer first, then run "make VIEWER=its-build-folder" here on the SGI.
# -mips3 runs on every machine from the R4000 up, and an O2 or Octane too.
# Keep -O1: at -O2, MIPSpro 7.4.4m gets the signing code wrong.
CC = cc
CFLAGS = -n32 -mips3 -O1
VIEWER = ../viewer
LIBS = $(VIEWER)/lib/libviewer.a $(VIEWER)/lib/libjpeg4.a $(VIEWER)/lib/libz.a
OBJECTS = bttf-client.o window.o settings.o

bttf-client: $(OBJECTS) $(LIBS)
	$(CC) $(CFLAGS) -o bttf-client $(OBJECTS) $(LIBS) -lXm -lXmu -lXt -lXext -lX11 -lm

clean:
	rm -f bttf-client $(OBJECTS)
