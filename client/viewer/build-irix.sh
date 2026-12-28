#!/bin/sh
# Builds the viewer on IRIX with MIPSpro. Everything stays in this folder.
# TOOLS=1 builds the measuring tools too.
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 littlejackal
set -e
# ABI="-n32 -mips3" is for an R4000, R4400, R4600 or R5000 with IRIX 6.5, ABI="-32 -mips2" is what IRIX 5.3 would need.
# Start from a clean folder to change it.
ABI=${ABI:-"-n32 -mips4"}; OPT=${OPT:-"-OPT:Olimit=0:alias=any:wrap_around_unsafe=off"}; W="-woff all"
case "$ABI" in -32*) OPT="-Olimit 5000"; W=-w;; esac
T=`pwd`; F="$ABI -O3 $OPT $W"
case "$ABI" in -32*) F="$ABI -O2 $OPT $W";; esac
# Without wrap_around_unsafe=off, MIPSpro 7.4.4m at -O3 miscompiles zlib 1.2.13: some data inflates wrong, without an error.
F2="$ABI -O2 $OPT $W"
if test ! -f lib/libz.a; then mkdir -p lib inc
 (cd dep/jpeg-6b; cp jconfig.cfg /dev/null; cat > jconfig.h <<X
#define HAVE_PROTOTYPES
#define HAVE_UNSIGNED_CHAR
#define HAVE_UNSIGNED_SHORT
#define HAVE_STDDEF_H
#define HAVE_STDLIB_H
X
 cp jconfig.h jmorecfg.h jpeglib.h jerror.h $T/inc)
 (cd dep/zlib-1.2.13; for f in adler32 crc32 inflate inffast inftrees zutil; do cc $F2 -DHAVE_UNISTD_H -c $f.c; done; ar rc $T/lib/libz.a *.o; cp zlib.h zconf.h $T/inc)
fi
if test ! -f lib/libjpeg4.a; then
 cp -r dep/jpeg-6b dep/jpeg4
 (cd dep/jpeg4; rm -f *.o; sed -e 's/^#define RGB_RED.*/#define RGB_RED 3/' -e 's/^#define RGB_GREEN.*/#define RGB_GREEN 2/' -e 's/^#define RGB_BLUE.*/#define RGB_BLUE 1/' -e '/^#define QUANT_2PASS_SUPPORTED/d' -e 's/^#define RGB_PIXELSIZE.*/#define RGB_PIXELSIZE 4/' jmorecfg.h > m && mv m jmorecfg.h; grep '^#define RGB_' jmorecfg.h
 for f in jcomapi jutils jerror jmemmgr jmemnobs jdapimin jdapistd jdtrans jdatasrc jdmaster jdinput jdmarker jdhuff jdphuff jdmainct jdcoefct jdpostct jddctmgr jidctfst jidctflt jidctint jidctred jdsample jdcolor jquant1 jdmerge; do cc $F -c $f.c; done
 # jdswar.c takes its operations from pseudo_simd.h. MIPSpro leaves some of them as calls unless it is told, and then
 # video decodes five times slower. In a -32 build the file does nothing.
 case "$ABI" in -32*) cc $F -c jdswar.c;;
  *) cc $F -INLINE:must=psimd_times,psimd_fraction_down,psimd_fraction_up,psimd_full8,psimd_load_first_up -c jdswar.c
     if nm -B jdswar.o | grep ' t psimd_' > /dev/null; then echo "jdswar.c: functions of pseudo_simd.h were left as calls"; exit 1; fi;;
 esac
 ar rc $T/lib/libjpeg4.a *.o)
fi
(cd tuned/libvncauth; cc $F2 -I. -I../include -c vncauth.c d3des.c
  cd ../vncviewer; for f in argsresources caps colour cursor desktop dialogs fullscreen listen misc popup rfbproto selection shm sockets tunnel vncviewer; do cc $F2 -DMITSHM -DFAST_JPEG -I$T/inc -I../include -I. -I../libvncauth -c $f.c; done
  cc $ABI -o $T/bttf-viewer *.o ../libvncauth/*.o $T/lib/libjpeg4.a $T/lib/libz.a ${XAW:--lXaw} -lXmu -lXt -lXext -lX11 -lm)
# The same viewer as a part of bttf, without the Athena widgets that Motif can't share a program with.
rm -rf part; cp -r tuned/vncviewer part
(cd part; rm -f *.o
  for f in argsresources caps colour cursor desktop embedded listen misc rfbproto selection shm sockets tunnel vncviewer; do cc $F2 -DMITSHM -DFAST_JPEG -DBTTF_CLIENT -Dmain=viewer_main -I$T/inc -I$T/tuned/include -I. -I$T/tuned/libvncauth -c $f.c; done
  rm -f $T/lib/libviewer.a; ar rc $T/lib/libviewer.a *.o ../tuned/libvncauth/*.o)
if test -d selftest-data; then # the compiled code against known answers
 cc $ABI -O0 $W -Iinc -Ituned/libvncauth -Ituned/include -o selftest selftest.c lib/libjpeg4.a lib/libz.a tuned/libvncauth/*.o
 ./selftest selftest-data
fi
test -n "$TOOLS" || exit 0
case "$ABI" in -32*) exit 0;; esac # the measuring tools need -n32
c99 $ABI -O2 -o fps fps.c -lX11
cc $ABI -o pcpu pcpu.c
ls -l bttf-viewer fps pcpu
