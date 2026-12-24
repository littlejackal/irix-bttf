/* SPDX-License-Identifier: GPL-2.0-or-later
   Copyright (C) 2026 littlejackal */
/* pcpu PID...: CPU seconds used so far by each process, from /proc */
#include <stdio.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/procfs.h>
int main(int c,char**v){int i;for(i=1;i<c;i++){char f[64];int d;prpsinfo_t p;sprintf(f,"/proc/pinfo/%05d",atoi(v[i]));d=open(f,O_RDONLY);
 if(d<0||ioctl(d,PIOCPSINFO,&p)<0){printf("- ");continue;}printf("%.3f ",p.pr_time.tv_sec+p.pr_time.tv_nsec/1e9);close(d);}printf("\n");return 0;}
