/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/* fps SECS display:x,y,w,h ... : counts content changes of a root-window strip on each display */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#ifndef CLOCK_MONOTONIC /* IRIX */
#define CLOCK_MONOTONIC CLOCK_REALTIME
#endif
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
int main(int c,char**v){double secs=atof(v[1]);
 for(int i=2;i<c;i++) if(!fork()){
  char d[100];int x,y,w,h;char*p=strrchr(v[i],'@');*p=0;strcpy(d,v[i]);sscanf(p+1,"%d,%d,%d,%d",&x,&y,&w,&h);
  Display*D=XOpenDisplay(d);if(!D){printf("%s: no display\n",d);return 1;}
  unsigned long last=0;int n=0,polls=0;double t0=now(),prev=t0,maxgap=0;
  while(now()-t0<secs){XImage*m=XGetImage(D,DefaultRootWindow(D),x,y,w,h,AllPlanes,ZPixmap);
   unsigned long H=5381;for(int k=0;k<m->bytes_per_line*m->height;k++)H=H*33+(unsigned char)m->data[k];XDestroyImage(m);
   if(polls++&&H!=last){double t=now();n++;if(t-prev>maxgap)maxgap=t-prev;prev=t;}last=H;usleep(3000);}
  double T=now()-t0;printf("%-16s %5.1f changes/s  longest gap %.0f ms  (%.0f polls/s)\n",d,n/T,maxgap*1000,polls/T);return 0;}
 while(wait(0)>0);return 0;}
