/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  This module contains code for drawing plots of several quantities
 *  like impedance, SWR and gain as a function of frequency.
 *  
 */

#include <stdio.h>
#include <math.h>
#include <float.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <unistd.h>
#include <dirent.h>
#include <gdk/gdk.h>

#include "gefans.h"

/* Sim Results text is scaled by the X2_DrawString* functions.
   Keep the plot geometry/margins tied to the original base fontheight so
   changing the Sim Results font size does not resize the plotting areas. */

int win2sizex,win2sizey;                 /* size of window in pixels */

int plot2_swr=1;     /* show the SWR graph? */
int plot2_maxgain=1;  /* show the maxgain graph? */
int plot2_realgain=0; /* show estimated realized max gain including mismatch loss? */
int plot2_fb=0;       /* show front/back ratio graph? */
int plot2_vgain=0;    /* show the vgain graph? */
int plot2_z=0;       /* show the impedance graph? */
int plot2_z2=0;      /* show the phi(z)/abs(z) graph? */
int plot2_dir=0;     /* show the direction-of-maximum-gain graph? */
int plot2_smith=0;   /* show the Smith chart of impedance? */
int plot2_sparam=0;  /* legacy compatibility flag; tab selection is authoritative */
int plot2_nf1d=0;
int nf1d_field_mode=0;
int nf1d_log_scale=0;

static int nf1d_marker_active=0;
static int nf1d_marker_rp_index=-1;
static int nf1d_marker_field_mode=-1;
static int nf1d_marker_index=-1;
int sim_results_tab=0; /* 0: NEC .out tab, 1: S-parameter tab */

int sparam_loaded=0, sparam_nports=0;
int sparam_use_inter=0;  /* 0: normal Touchstone, 1: interpolated Touchstone */
int sparam_trace_enabled[16][16];

#define SPARAM_MARKER_READOUT_MAX 64

static int sparam_dirty=1;
static int sparam_nfreq=0;
static int sparam_nsweeps=0;
static double *sparam_freq=NULL;
static double *sparam_re=NULL;
static double *sparam_im=NULL;
static double *sparam_sweep_value=NULL;
static char (*sparam_sweep_label)[128]=NULL;
static int sparam_inter_nfreq=0;
static int sparam_inter_nsweeps=0;
static double *sparam_inter_freq=NULL;
static double *sparam_inter_re=NULL;
static double *sparam_inter_im=NULL;
static double *sparam_inter_sweep_value=NULL;
static char (*sparam_inter_sweep_label)[128]=NULL;
static char sparam_sweep_var[64];
static char sparam_path[1024];
static int sparam_marker_rec=0, sparam_marker_sw=0;
static double sparam_file_z0=50.0;
static double sparam_inter_file_z0=50.0;

static int freqplot_xleft=0, freqplot_xright=1;

static int
freqplot_geom_fontheight(void)
{
#ifdef _WIN32
   /* Native GTK2/Win32 renders Sim Results text via Pango.  The normal
      global fontheight is larger than the old X11 fixed-font metric and,
      if used for plot geometry, makes the plots too narrow and too sparse.
      Keep the plot geometry tied to the original v1.22 fixed-font scale;
      the actual text size is still controlled by File->Settings. */
   int h = fontheight;
   if (h < 8) h = 8;
   if (h > 10) h = 10;
   return h;
#else
   return fontheight;
#endif
}

static double freqplot_minx=0.0, freqplot_maxx=1.0;

extern void getcolor(char *name,GdkColor *xc);

static GdkColor c_plot_text_black;
static GdkColor c_plot_text_white;
static int c_plot_text_init=0;

static GdkColor *plot_text_color(void)
{
   if (!c_plot_text_init) {
      getcolor((char*)"black", &c_plot_text_black);
      getcolor((char*)"white", &c_plot_text_white);
      c_plot_text_init=1;
   }
   return darkbg ? &c_plot_text_white : &c_plot_text_black;
}

static void set_plot_text_color(void)
{
   SetForeground(plot_text_color());
}

static void set_xy_axis_color(void)
{
   /* X-Y plot axes/tick labels should be high-contrast.  Keep the grid grey,
      but draw axes/borders/title text with the normal plot text colour. */
   SetForeground(plot_text_color());
}

double r0=R0;        /* reference impedance for SWR calculation */

void sparam_mark_dirty(void)
{
   sparam_dirty=1;
}

static void sparam_free(void)
{
   if (sparam_freq) free(sparam_freq);
   if (sparam_re) free(sparam_re);
   if (sparam_im) free(sparam_im);
   if (sparam_sweep_value) free(sparam_sweep_value);
   if (sparam_sweep_label) free(sparam_sweep_label);
   if (sparam_inter_freq) free(sparam_inter_freq);
   if (sparam_inter_re) free(sparam_inter_re);
   if (sparam_inter_im) free(sparam_inter_im);
   if (sparam_inter_sweep_value) free(sparam_inter_sweep_value);
   if (sparam_inter_sweep_label) free(sparam_inter_sweep_label);
   sparam_freq=NULL; sparam_re=NULL; sparam_im=NULL;
   sparam_sweep_value=NULL; sparam_sweep_label=NULL;
   sparam_inter_freq=NULL; sparam_inter_re=NULL; sparam_inter_im=NULL;
   sparam_inter_sweep_value=NULL; sparam_inter_sweep_label=NULL;
   sparam_sweep_var[0]=0;
   sparam_loaded=0; sparam_nports=0; sparam_nfreq=0; sparam_nsweeps=0;
   sparam_inter_nfreq=0; sparam_inter_nsweeps=0;
   sparam_path[0]=0;
   sparam_file_z0=50.0; sparam_inter_file_z0=50.0;
}

static int str_ieq(const char *a,const char *b)
{
   while (*a && *b) {
      if (tolower((unsigned char)*a)!=tolower((unsigned char)*b)) return 0;
      a++; b++;
   }
   return *a==0 && *b==0;
}

static char *design_stem_dup(void)
{
   char *r,*dot;
   const char *src=inputfilename;
   size_t n;
   if (!src || !*src) return NULL;
   n=strlen(src);
   r=(char*)malloc(n+1);
   if (!r) return NULL;
   strcpy(r,src);
   dot=strrchr(r,'.');
   if (dot) *dot=0;
   return r;
}

typedef struct SParamFileRec {
   char path[1024];
   char label[128];
   char var[64];
   double value;
   int has_sweep;
   int ports;
} SParamFileRec;

static int touchstone_ports_from_name(const char *name)
{
   const char *ext=strrchr(name,'.');
   char *end;
   long p;
   if (!ext) return 0;
   if (tolower((unsigned char)ext[1])!='s') return 0;
   if (!isdigit((unsigned char)ext[2])) return 0;
   p=strtol(ext+2,&end,10);
   if (p<=0 || p>16) return 0;
   if (tolower((unsigned char)*end)!='p' || end[1]!=0) return 0;
   return (int)p;
}

static int nec_excitation_port_count(void)
{
   FILE *f;
   char line[1024];
   int n=0;
   if (!inputfilename || !*inputfilename) return 0;
   f=fopen(inputfilename,"r");
   if (!f) return 0;
   while (fgets(line,sizeof(line),f)) {
      char *p=line;
      while (isspace((unsigned char)*p)) p++;
      if (toupper((unsigned char)p[0])=='E' && toupper((unsigned char)p[1])=='X' &&
          (p[2]==0 || isspace((unsigned char)p[2]))) n++;
   }
   fclose(f);
   return (n>0 && n<=16) ? n : 0;
}

static int sparam_file_is_inter_rec(const SParamFileRec *fr)
{
   return strstr(fr->label," inter")!=NULL;
}

static int choose_sparam_ports_from_files(SParamFileRec *files,int n,int target_ports)
{
   int i,best=0;
   if (target_ports>0) {
      for (i=0;i<n;i++) if (!sparam_file_is_inter_rec(files+i) && files[i].ports==target_ports) return target_ports;
   }
   for (i=0;i<n;i++) if (!sparam_file_is_inter_rec(files+i) && files[i].ports>best) best=files[i].ports;
   return best;
}

static void filter_sparam_files_by_ports(SParamFileRec *files,int *pn,int ports)
{
   int i,w=0;
   if (ports<=0) return;
   for (i=0;i<*pn;i++) {
      if (files[i].ports!=ports) continue;
      if (w!=i) files[w]=files[i];
      w++;
   }
   *pn=w;
}

static int make_sparam_path_for_ports(const char *stem,int ports,int inter,int upper,char *path,size_t cap)
{
   if (ports<=0 || ports>16) return 0;
   if (inter) snprintf(path,cap, upper ? "%s_inter.S%dP" : "%s_inter.s%dp",stem,ports);
   else       snprintf(path,cap, upper ? "%s.S%dP"       : "%s.s%dp",stem,ports);
   return access(path,R_OK)==0;
}

static int add_sparam_single_file(SParamFileRec *files,int *pn,int maxfiles,const char *stem,int ports,int inter)
{
   char path[1024];
   if (*pn>=maxfiles) return 0;
   if (!make_sparam_path_for_ports(stem,ports,inter,0,path,sizeof(path)) &&
       !make_sparam_path_for_ports(stem,ports,inter,1,path,sizeof(path))) return 0;
   snprintf(files[*pn].path,sizeof(files[*pn].path),"%s",path);
   snprintf(files[*pn].label,sizeof(files[*pn].label),"%s", inter ? "S-param inter" : "S-param");
   files[*pn].var[0]=0;
   files[*pn].value=inter?1.0:0.0;
   files[*pn].has_sweep=0;
   files[*pn].ports=ports;
   (*pn)++;
   return 1;
}

static void split_stem_dir_base(const char *stem,char *dir,size_t dcap,char *base,size_t bcap)
{
   const char *slash=strrchr(stem,'/');
   if (!slash) slash=strrchr(stem,'\\');
   if (slash) {
      size_t n=(size_t)(slash-stem);
      if (n>=dcap) n=dcap-1;
      memcpy(dir,stem,n); dir[n]=0;
      snprintf(base,bcap,"%s",slash+1);
   } else {
      snprintf(dir,dcap,".");
      snprintf(base,bcap,"%s",stem);
   }
}

static int is_inter_sparam_name(const char *name,const char *ext)
{
   size_t n=(size_t)(ext-name);
   return (n>=6 && !strncasecmp(ext-6,"_inter",6));
}

static void parse_sparam_sweep_label(const char *name,size_t blen,char *label,size_t lcap,char *var,size_t vcap,double *value)
{
   const char *p=name+blen+1;
   const char *ext=strrchr(name,'.');
   const char *end=ext ? ext : name+strlen(name);
   const char *eq;
   size_t n;
   if (end-p>=6 && !strncasecmp(end-6,"_inter",6)) end-=6;
   n=(size_t)(end-p); if (n>=lcap) n=lcap-1;
   memcpy(label,p,n); label[n]=0;
   eq=memchr(label,'=',strlen(label));
   if (eq) {
      size_t vn=(size_t)(eq-label);
      if (vn>=vcap) vn=vcap-1;
      memcpy(var,label,vn); var[vn]=0;
      *value=atof(eq+1);
   } else {
      snprintf(var,vcap,"var");
      *value=0.0;
   }
}

static void sort_sparam_files(SParamFileRec *files,int n)
{
   int i,j;
   for (i=0;i<n;i++) for (j=i+1;j<n;j++) {
      if (files[j].value < files[i].value) {
         SParamFileRec t=files[i]; files[i]=files[j]; files[j]=t;
      }
   }
}

static void sparam_append_inter_label(SParamFileRec *fr)
{
   size_t n=strlen(fr->label);
   if (n+6 < sizeof(fr->label)) strcat(fr->label," inter");
}

static int make_inter_sparam_path(const char *src,char *dst,size_t cap)
{
   const char *dot=strrchr(src,'.');
   size_t n;
   if (!dot) return 0;
   if (is_inter_sparam_name(src,dot)) return 0;
   n=(size_t)(dot-src);
   if (n+7+strlen(dot)>=cap) return 0;
   memcpy(dst,src,n);
   dst[n]=0;
   strcat(dst,"_inter");
   strcat(dst,dot);
   return 1;
}

static int sparam_file_already_listed(SParamFileRec *files,int n,const char *path)
{
   int i;
   for (i=0;i<n;i++) if (!strcmp(files[i].path,path)) return 1;
   return 0;
}

static int try_add_inter_candidate(SParamFileRec *files,int *pn,int maxfiles,const SParamFileRec *src,const char *ipath)
{
   if (*pn>=maxfiles) return 0;
   if (!ipath || !ipath[0]) return 0;
   if (access(ipath,R_OK)!=0) return 0;
   if (sparam_file_already_listed(files,*pn,ipath)) return 0;
   files[*pn]=*src;
   snprintf(files[*pn].path,sizeof(files[*pn].path),"%s",ipath);
   sparam_append_inter_label(files+*pn);
   (*pn)++;
   return 1;
}

static void append_inter_sparam_overlays(SParamFileRec *files,int *pn,int maxfiles)
{
   int orig=*pn;
   int i;
   for (i=0;i<orig && *pn<maxfiles;i++) {
      char ipath[1024];
      char alt[1024];
      const char *dot;
      if (strstr(files[i].label," inter")) continue;

      /* Normal case: same name with _inter inserted before .sNp. */
      if (make_inter_sparam_path(files[i].path,ipath,sizeof(ipath)) &&
          try_add_inter_candidate(files,pn,maxfiles,files+i,ipath)) continue;

      /* Be forgiving about extension case.  Some pipelines produce .S1P
         while the normal file was .s1p, or vice versa. */
      dot=strrchr(files[i].path,'.');
      if (dot && make_inter_sparam_path(files[i].path,ipath,sizeof(ipath))) {
         char *adot=strrchr(ipath,'.');
         if (adot) {
            size_t head=(size_t)(adot-ipath);
            snprintf(alt,sizeof(alt),"%.*s.%c%dp",(int)head,ipath,'s',files[i].ports);
            if (try_add_inter_candidate(files,pn,maxfiles,files+i,alt)) continue;
            snprintf(alt,sizeof(alt),"%.*s.%c%dP",(int)head,ipath,'S',files[i].ports);
            if (try_add_inter_candidate(files,pn,maxfiles,files+i,alt)) continue;
         }
      }
   }
}

static int discover_sparam_files(SParamFileRec *files,int maxfiles)
{
   char *stem=design_stem_dup();
   char dir[1024],base[512],path[1024];
   int n=0,ports,pass,target_ports;
   DIR *d;
   struct dirent *de;
   size_t blen;
   if (!stem) return 0;
   split_stem_dir_base(stem,dir,sizeof(dir),base,sizeof(base));
   blen=strlen(base);
   target_ports=nec_excitation_port_count();

   /* Parametric S-parameter results.  Normal files are always loaded first.
      When S Inter is active, _inter files are loaded in addition to the
      normal curves so the interpolation can be checked visually. */
   for (pass=0; pass<=(sparam_use_inter?1:0); pass++) {
      d=opendir(dir);
      if (!d) continue;
      while ((de=readdir(d))!=NULL && n<maxfiles) {
         const char *name=de->d_name;
         const char *ext;
         size_t nlen=strlen(name);
         if (nlen<=blen+4 || strncmp(name,base,blen)!=0) continue;
         if (name[blen]!='$' && name[blen]!='&') continue;
         ext=strrchr(name,'.');
         if (!ext) continue;
         ports=touchstone_ports_from_name(name);
         if (ports<=0) continue;
         if (is_inter_sparam_name(name,ext)!=pass) continue;
         if (snprintf(files[n].path,sizeof(files[n].path),"%s/%s",dir,name) >= (int)sizeof(files[n].path)) continue;
         files[n].ports=ports;
         files[n].has_sweep=1;
         parse_sparam_sweep_label(name,blen,files[n].label,sizeof(files[n].label),files[n].var,sizeof(files[n].var),&files[n].value);
         if (pass) sparam_append_inter_label(files+n);
         n++;
      }
      closedir(d);
   }
   if (n>0) {
      int chosen_ports;
      if (sparam_use_inter) append_inter_sparam_overlays(files,&n,maxfiles);
      chosen_ports=choose_sparam_ports_from_files(files,n,target_ports);
      filter_sparam_files_by_ports(files,&n,chosen_ports);
      sort_sparam_files(files,n);
      free(stem);
      return n;
   }

   /* Non-parametric result.  Prefer the number of EX cards in the .nec file;
      if that file is not present, fall back to the highest available .sNp.
      This avoids loading an old .s1p next to a valid .s5p for multi-port
      designs, which made Sij Sel show only S11. */
   ports=0;
   if (target_ports>0 && (make_sparam_path_for_ports(stem,target_ports,0,0,path,sizeof(path)) ||
                          make_sparam_path_for_ports(stem,target_ports,0,1,path,sizeof(path)))) {
      ports=target_ports;
   } else {
      int pn;
      for (pn=16; pn>=1; pn--) {
         if (make_sparam_path_for_ports(stem,pn,0,0,path,sizeof(path)) ||
             make_sparam_path_for_ports(stem,pn,0,1,path,sizeof(path))) { ports=pn; break; }
      }
   }
   if (ports>0) {
      add_sparam_single_file(files,&n,maxfiles,stem,ports,0);
      if (sparam_use_inter) add_sparam_single_file(files,&n,maxfiles,stem,ports,1);
   }
   if (sparam_use_inter && n>0) append_inter_sparam_overlays(files,&n,maxfiles);
   filter_sparam_files_by_ports(files,&n,ports);
   free(stem);
   return n;
}

int sparam_load_for_current_design(void);
static int nearest_sparam_index(double f);

int sparam_have_sweep_outputs(void)
{
   return sparam_loaded && sparam_nsweeps>1;
}

int sparam_get_unique_freqs(double *buf,int maxn)
{
   int i,n=0;
   if (!sparam_load_for_current_design()) return 0;
   for (i=0;i<sparam_nfreq;i++) {
      if (n<maxn) buf[n]=sparam_freq[i];
      n++;
   }
   return n;
}

static int sparam_nearest_sweep_index(double v)
{
   int i,ib=0;
   double db=DBL_MAX;
   if (!sparam_loaded || sparam_nsweeps<=0) return 0;
   for (i=0;i<sparam_nsweeps;i++) {
      double d=fabs(sparam_sweep_value[i]-v);
      if (d<db) { db=d; ib=i; }
   }
   return ib;
}

int sparam_select_marker_from_x(double xval)
{
   if (!sparam_load_for_current_design()) return 0;
   if (freqplot_swap_var && sparam_nsweeps>1) sparam_marker_sw=sparam_nearest_sweep_index(xval);
   else sparam_marker_rec=nearest_sparam_index(xval);
   if (sparam_marker_rec<0) sparam_marker_rec=0;
   if (sparam_marker_rec>=sparam_nfreq) sparam_marker_rec=sparam_nfreq-1;
   if (sparam_marker_sw<0) sparam_marker_sw=0;
   if (sparam_marker_sw>=sparam_nsweeps) sparam_marker_sw=sparam_nsweeps-1;
   if (sparam_nfreq>0) freqplot_swap_freq=sparam_freq[sparam_marker_rec];
   return 1;
}

static int append_num(double **arr,int *n,int *cap,double v)
{
   double *p;
   if (*n>=*cap) {
      int nc=(*cap>0)?(*cap*2):4096;
      p=(double*)realloc(*arr,nc*sizeof(double));
      if (!p) return 0;
      *arr=p; *cap=nc;
   }
   (*arr)[(*n)++]=v;
   return 1;
}

static int read_touchstone_numbers(const char *path,double **nums,int *nnums,char *fmt,double *freqscale,double *zref)
{
   FILE *f;
   char line[4096], *p, *end;
   int cap=0;
   *nums=NULL; *nnums=0; *fmt='M'; *freqscale=1.0; *zref=50.0;
   f=fopen(path,"r");
   if (!f) return 0;
   while (fgets(line,sizeof(line),f)) {
      char *bang=strchr(line,'!');
      if (bang) *bang=0;
      p=line;
      while (isspace((unsigned char)*p)) p++;
      if (*p=='#') {
         char tok[64];
         int expect_r_value=0;
         p++;
         while (sscanf(p,"%63s",tok)==1) {
            int l=strlen(tok);
            char *q=strstr(p,tok);
            if (!q) break;
            p=q+l;
            if (expect_r_value) {
               char *e=NULL;
               double z=strtod(tok,&e);
               if (e && e!=tok && z>0.0) *zref=z;
               expect_r_value=0;
               continue;
            }
            if (str_ieq(tok,"HZ")) *freqscale=1e-6;
            else if (str_ieq(tok,"KHZ")) *freqscale=1e-3;
            else if (str_ieq(tok,"MHZ")) *freqscale=1.0;
            else if (str_ieq(tok,"GHZ")) *freqscale=1000.0;
            else if (str_ieq(tok,"RI")) *fmt='R';
            else if (str_ieq(tok,"MA")) *fmt='M';
            else if (str_ieq(tok,"DB")) *fmt='D';
            else if (str_ieq(tok,"R")) expect_r_value=1;
         }
         continue;
      }
      while (*p) {
         double v;
         while (isspace((unsigned char)*p)) p++;
         if (!*p) break;
         v=strtod(p,&end);
         if (end==p) break;
         if (!append_num(nums,nnums,&cap,v)) { fclose(f); return 0; }
         p=end;
      }
   }
   fclose(f);
   return *nnums>0;
}

int sparam_load_for_current_design(void)
{
   SParamFileRec files[256];
   int nfiles, f, ports=0, records=0, used=0, i,j,k,nnums=0;
   char fmt;
   double *nums=NULL, freqscale=1.0, file_z0=50.0;
   if (!sparam_dirty && sparam_loaded) return 1;
   sparam_free();
   sparam_dirty=0;
   nfiles=discover_sparam_files(files,256);
   if (nfiles<=0) return 0;

   for (f=0; f<nfiles; f++) {
      int need, rec, recs, is_inter;
      nums=NULL; nnums=0; fmt='M'; freqscale=1.0; file_z0=50.0;
      if (!read_touchstone_numbers(files[f].path,&nums,&nnums,&fmt,&freqscale,&file_z0)) continue;
      need=1+2*files[f].ports*files[f].ports;
      recs=nnums/need;
      if (recs<=0) { free(nums); continue; }
      is_inter = (strstr(files[f].label," inter")!=NULL);

      if (!is_inter) {
         if (used==0) {
            ports=files[f].ports;
            records=recs;
            sparam_file_z0=file_z0;
            sparam_freq=(double*)malloc(records*sizeof(double));
            sparam_re=(double*)malloc(nfiles*records*ports*ports*sizeof(double));
            sparam_im=(double*)malloc(nfiles*records*ports*ports*sizeof(double));
            sparam_sweep_value=(double*)malloc(nfiles*sizeof(double));
            sparam_sweep_label=(char (*)[128])malloc(nfiles*sizeof(*sparam_sweep_label));
            if (!sparam_freq || !sparam_re || !sparam_im || !sparam_sweep_value || !sparam_sweep_label) { free(nums); sparam_free(); return 0; }
            for (rec=0; rec<records; rec++) sparam_freq[rec]=nums[rec*need]*freqscale;
            if (files[f].has_sweep) snprintf(sparam_sweep_var,sizeof(sparam_sweep_var),"%s",files[f].var);
         } else {
            if (files[f].ports!=ports || recs!=records) { free(nums); continue; }
         }
         sparam_sweep_value[used]=files[f].has_sweep ? files[f].value : 0.0;
         snprintf(sparam_sweep_label[used],128,"%s",files[f].has_sweep ? files[f].label : "S-param");
         for (rec=0; rec<records; rec++) {
            int base=rec*need;
            k=0;
            for (i=0;i<ports;i++) for (j=0;j<ports;j++) {
               double a=nums[base+1+2*k], b=nums[base+1+2*k+1], mag, ph;
               int dst=((used*records+rec)*ports*ports)+k;
               if (fmt=='R') { sparam_re[dst]=a; sparam_im[dst]=b; }
               else {
                  if (fmt=='D') mag=pow(10.0,a/20.0); else mag=a;
                  ph=b*M_PI/180.0;
                  sparam_re[dst]=mag*cos(ph);
                  sparam_im[dst]=mag*sin(ph);
               }
               k++;
            }
         }
         if (used==0) { strncpy(sparam_path,files[f].path,sizeof(sparam_path)-1); sparam_path[sizeof(sparam_path)-1]=0; }
         used++;
      } else if (sparam_use_inter && used>0 && files[f].ports==ports) {
         int sw=sparam_inter_nsweeps;
         if (sparam_inter_nsweeps==0) {
            sparam_inter_file_z0=file_z0;
            sparam_inter_nfreq=recs;
            sparam_inter_freq=(double*)malloc(sparam_inter_nfreq*sizeof(double));
            sparam_inter_re=(double*)malloc(nfiles*sparam_inter_nfreq*ports*ports*sizeof(double));
            sparam_inter_im=(double*)malloc(nfiles*sparam_inter_nfreq*ports*ports*sizeof(double));
            sparam_inter_sweep_value=(double*)malloc(nfiles*sizeof(double));
            sparam_inter_sweep_label=(char (*)[128])malloc(nfiles*sizeof(*sparam_inter_sweep_label));
            if (!sparam_inter_freq || !sparam_inter_re || !sparam_inter_im || !sparam_inter_sweep_value || !sparam_inter_sweep_label) { free(nums); sparam_free(); return 0; }
            for (rec=0; rec<sparam_inter_nfreq; rec++) sparam_inter_freq[rec]=nums[rec*need]*freqscale;
         } else {
            if (recs!=sparam_inter_nfreq) { free(nums); continue; }
         }
         sparam_inter_sweep_value[sw]=files[f].has_sweep ? files[f].value : 0.0;
         snprintf(sparam_inter_sweep_label[sw],128,"%s",files[f].has_sweep ? files[f].label : "S-param inter");
         for (rec=0; rec<sparam_inter_nfreq; rec++) {
            int base=rec*need;
            k=0;
            for (i=0;i<ports;i++) for (j=0;j<ports;j++) {
               double a=nums[base+1+2*k], b=nums[base+1+2*k+1], mag, ph;
               int dst=((sw*sparam_inter_nfreq+rec)*ports*ports)+k;
               if (fmt=='R') { sparam_inter_re[dst]=a; sparam_inter_im[dst]=b; }
               else {
                  if (fmt=='D') mag=pow(10.0,a/20.0); else mag=a;
                  ph=b*M_PI/180.0;
                  sparam_inter_re[dst]=mag*cos(ph);
                  sparam_inter_im[dst]=mag*sin(ph);
               }
               k++;
            }
         }
         sparam_inter_nsweeps++;
      }
      free(nums);
   }
   if (used<=0) { sparam_free(); return 0; }
   sparam_loaded=1; sparam_nports=ports; sparam_nfreq=records; sparam_nsweeps=used;
   {
      int any=0;
      for (i=0;i<16;i++) for (j=0;j<16;j++) {
         if (i>=sparam_nports || j>=sparam_nports) sparam_trace_enabled[i][j]=0;
         if (sparam_trace_enabled[i][j]) any=1;
      }
      if (!any) sparam_trace_enabled[0][0]=1;
   }
   return 1;
}


static int sidxs(int sw,int rec,int i,int j)
{
   return (sw*sparam_nfreq + rec)*sparam_nports*sparam_nports + i*sparam_nports + j;
}

static int sidxsi(int sw,int rec,int i,int j)
{
   return (sw*sparam_inter_nfreq + rec)*sparam_nports*sparam_nports + i*sparam_nports + j;
}


static void cmul2(double ar,double ai,double br,double bi,double *cr,double *ci)
{
   *cr=ar*br-ai*bi;
   *ci=ar*bi+ai*br;
}

static int cdiv2(double ar,double ai,double br,double bi,double *cr,double *ci)
{
   double d=br*br+bi*bi;
   if (d<1e-30) return 0;
   *cr=(ar*br+ai*bi)/d;
   *ci=(ai*br-ar*bi)/d;
   return 1;
}

static int cinv_matrix(int n,double *ar,double *ai,double *ir,double *ii)
{
   double rr[16][32], ii2[16][32];
   int i,j,k,piv;
   if (n<1 || n>16) return 0;
   for (i=0;i<n;i++) for (j=0;j<2*n;j++) {
      if (j<n) { rr[i][j]=ar[i*n+j]; ii2[i][j]=ai[i*n+j]; }
      else { rr[i][j]=(j-n)==i ? 1.0 : 0.0; ii2[i][j]=0.0; }
   }
   for (k=0;k<n;k++) {
      double best=0.0;
      piv=k;
      for (i=k;i<n;i++) {
         double v=rr[i][k]*rr[i][k]+ii2[i][k]*ii2[i][k];
         if (v>best) { best=v; piv=i; }
      }
      if (best<1e-28) return 0;
      if (piv!=k) for (j=0;j<2*n;j++) {
         double tr=rr[k][j], ti=ii2[k][j];
         rr[k][j]=rr[piv][j]; ii2[k][j]=ii2[piv][j];
         rr[piv][j]=tr; ii2[piv][j]=ti;
      }
      {
         double pr=rr[k][k], pi=ii2[k][k];
         for (j=0;j<2*n;j++) {
            double nr,ni;
            if (!cdiv2(rr[k][j],ii2[k][j],pr,pi,&nr,&ni)) return 0;
            rr[k][j]=nr; ii2[k][j]=ni;
         }
      }
      for (i=0;i<n;i++) if (i!=k) {
         double fr=rr[i][k], fi=ii2[i][k];
         if (fr==0.0 && fi==0.0) continue;
         for (j=0;j<2*n;j++) {
            double mr,mi;
            cmul2(fr,fi,rr[k][j],ii2[k][j],&mr,&mi);
            rr[i][j]-=mr; ii2[i][j]-=mi;
         }
      }
   }
   for (i=0;i<n;i++) for (j=0;j<n;j++) {
      ir[i*n+j]=rr[i][j+n];
      ii[i*n+j]=ii2[i][j+n];
   }
   return 1;
}

static void sparam_raw_gamma_to_zref(double gr,double gi,double zref,double *zr,double *zi)
{
   double nr=1.0+gr, ni=gi;
   double dr=1.0-gr, di=-gi;
   if (!cdiv2(nr,ni,dr,di,zr,zi)) { *zr=1e30; *zi=0.0; return; }
   *zr*=zref;
   *zi*=zref;
}

static int sparam_display_values(int inter,int sw,int rec,int i,int j,double *sr,double *si,double *zr,double *zi)
{
   int n=sparam_nports, a,b,c;
   double Sre[256],Sim[256],Are[256],Aim[256],Bre[256],Bim[256];
   double IA_re[256],IA_im[256],Zre[256],Zim[256];
   double Dre[256],Dim[256],ID_re[256],ID_im[256],Cre[256],Cim[256];
   double zref=inter ? sparam_inter_file_z0 : sparam_file_z0;
   if (n<1 || n>16) return 0;
   if (!inter) {
      if (sw<0 || sw>=sparam_nsweeps || rec<0 || rec>=sparam_nfreq) return 0;
      for (a=0;a<n*n;a++) { Sre[a]=sparam_re[(sw*sparam_nfreq+rec)*n*n+a]; Sim[a]=sparam_im[(sw*sparam_nfreq+rec)*n*n+a]; }
   } else {
      if (sw<0 || sw>=sparam_inter_nsweeps || rec<0 || rec>=sparam_inter_nfreq) return 0;
      for (a=0;a<n*n;a++) { Sre[a]=sparam_inter_re[(sw*sparam_inter_nfreq+rec)*n*n+a]; Sim[a]=sparam_inter_im[(sw*sparam_inter_nfreq+rec)*n*n+a]; }
   }
   for (a=0;a<n;a++) for (b=0;b<n;b++) {
      int idx=a*n+b;
      double ident=(a==b)?1.0:0.0;
      Are[idx]=ident-Sre[idx]; Aim[idx]=-Sim[idx];
      Bre[idx]=ident+Sre[idx]; Bim[idx]=Sim[idx];
   }
   if (!cinv_matrix(n,Are,Aim,IA_re,IA_im)) {
      if (i==j) sparam_raw_gamma_to_zref(Sre[i*n+j],Sim[i*n+j],zref,zr,zi);
      else { *zr=0.0; *zi=0.0; }
      if (!cdiv2((*zr-r0),*zi,(*zr+r0),*zi,sr,si)) { *sr=Sre[i*n+j]; *si=Sim[i*n+j]; }
      return 0;
   }
   for (a=0;a<n;a++) for (b=0;b<n;b++) {
      double rr=0.0,ri=0.0;
      for (c=0;c<n;c++) {
         double mr,mi;
         cmul2(Bre[a*n+c],Bim[a*n+c],IA_re[c*n+b],IA_im[c*n+b],&mr,&mi);
         rr+=mr; ri+=mi;
      }
      Zre[a*n+b]=zref*rr; Zim[a*n+b]=zref*ri;
   }
   for (a=0;a<n;a++) for (b=0;b<n;b++) {
      int idx=a*n+b;
      double ident=(a==b)?1.0:0.0;
      Cre[idx]=Zre[idx]-r0*ident; Cim[idx]=Zim[idx];
      Dre[idx]=Zre[idx]+r0*ident; Dim[idx]=Zim[idx];
   }
   if (!cinv_matrix(n,Dre,Dim,ID_re,ID_im)) {
      *sr=Sre[i*n+j]; *si=Sim[i*n+j];
      *zr=Zre[i*n+j]; *zi=Zim[i*n+j];
      return 0;
   }
   *sr=0.0; *si=0.0;
   for (c=0;c<n;c++) {
      double mr,mi;
      cmul2(Cre[i*n+c],Cim[i*n+c],ID_re[c*n+j],ID_im[c*n+j],&mr,&mi);
      *sr+=mr; *si+=mi;
   }
   *zr=Zre[i*n+j]; *zi=Zim[i*n+j];
   return 1;
}

static void sparam_display_s(int inter,int sw,int rec,int i,int j,double *sr,double *si)
{
   double zr,zi;
   if (!sparam_display_values(inter,sw,rec,i,j,sr,si,&zr,&zi)) {
      int k= inter ? sidxsi(sw,rec,i,j) : sidxs(sw,rec,i,j);
      *sr= inter ? sparam_inter_re[k] : sparam_re[k];
      *si= inter ? sparam_inter_im[k] : sparam_im[k];
   }
}

static void sparam_s_to_display_z(double sr,double si,double *zr,double *zi)
{
   /* For the Smith marker/readout we want the input impedance represented by
      the displayed/renormalized Sii value.  This keeps the readout consistent
      with the dB/Smith marker and avoids showing a Z-matrix element that does
      not correspond to the plotted reflection coefficient. */
   sparam_raw_gamma_to_zref(sr,si,r0,zr,zi);
}

static void sparam_display_z(int inter,int sw,int rec,int i,int j,double *zr,double *zi)
{
   double sr,si;
   sparam_display_s(inter,sw,rec,i,j,&sr,&si);
   if (i==j) {
      sparam_s_to_display_z(sr,si,zr,zi);
   } else {
      *zr=0.0;
      *zi=0.0;
   }
}

static double smag(int rec,int i,int j)
{
   double sr,si;
   sparam_display_s(0,0,rec,i,j,&sr,&si);
   return hypot(sr,si);
}

static double sphase(int rec,int i,int j)
{
   double sr,si;
   sparam_display_s(0,0,rec,i,j,&sr,&si);
   return atan2(si,sr)*180.0/M_PI;
}


static int nearest_sparam_index(double f)
{
   int i,ib=0;
   double db=DBL_MAX;
   for (i=0;i<sparam_nfreq;i++) {
      double d=fabs(sparam_freq[i]-f);
      if (d<db) { db=d; ib=i; }
   }
   return ib;
}

void fixrange1(double *mi, double *ma, int *np)
/* mi and ma point to minimum and maximum value of a range of values to
   be plotted, and np to the maximum acceptable number of subdivision.
   This function tries to modify the minimum and maximum and the number
   of subdivision such that the resulting grid lines are at "round" numbers.
*/
{
   double d,e;
   double a;
   double newmin,newmax;
   int i;
   int n=*np;
/*
   static double acceptable[]={10, 5.0, 2.5, 2.0, 1.0, -1};
*/
   static double acceptable[]={10, 5.0, 2.0, 1.0, -1};

   if (*ma==*mi) {
      if (*mi>0) {*mi=0; *ma=2* *ma;}
      else if (*mi<0) {*mi=2* *mi; *ma=0;}
      else {*mi=-10; *ma=10;}
   }
   d=(*ma-*mi)/n;
   e=1.0;
   while (e<d) e*=10;
   while (e>d) e/=10;
   a=d/e;
   i=0;
   while (acceptable[i]>a) i++;
   if (acceptable[i]==-1) i--;
   i++;
   do {
      i--;
      if (i<0) {
         e*=10;
         i=0;
         while (acceptable[i+1]>0) i++;
      }
      a=acceptable[i];
      d=a*e;
      newmin = d*floor(*mi/d);
      newmax = d*ceil(*ma/d);
      n = (int)((newmax-newmin)/d+0.5);
   } while (n>*np);
   *np=n;
   *mi=newmin;
   *ma=newmax;
}


void fixrange2(double *mi1, double *ma1, double *mi2, double *ma2, int *np)
/* like fixrange2(), but for two (vertical) axes simultaneously */
{
   static double acceptable[]={100.0, 50.0, 25.0, 20.0, 10.0, 5.0, 2.5, 2.0, 1.0, 0.5, 0.25, 0.2, 0.1, 0.05, 0.025, 0.02, 0.01, -1};
   double a,d,e1,e2,s;
   int n=*np;
   int i1,i2;
   int i,j;
   int ibest,jbest;
   int n1[5],n2[5];
   double x1[4],x2[4];
   double best;

   if (*ma1==*mi1) {
      if (*mi1>0) {*mi1=0; *ma1=2* *ma1;}
      else if (*mi1<0) {*mi1=2* *mi1; *ma1=0;}
      else {*mi1=-10; *ma1=10;}
   }
   d=(*ma1-*mi1)/n;                  /* d is the ideal, but usually not acceptable, stepsize, for axis 1 */
   *ma1-=0.00001*d;   /* prevent rounding errors from causing a boundary of say 1000 to be seen as slightly larger than say 10 steps of 100 each */
   *mi1+=0.00001*d;   /* idem */
   d-=0.00001*d;
   e1=1.0;
   while (e1<d) e1*=10;
   while (e1>d) e1/=10;              /* e1 is the appropriate power of 10 to scale the steps, for axis 1 */
   a=d/e1;
   i1=0;
   while (acceptable[i1+1]>=a) i1++;   /* i1 is the index in the acceptable[] array of the highest acceptable stepsize, for axis 1 */
   for (i=0;i<4;i++) {                /* consider this and the next 3 lower stepsizes: */
      s = e1*acceptable[i1-i];
      n1[i] = ceil(*ma1/s) - floor(*mi1/s) ;   /* minimum number of acceptable steps */
      x1[i] = (*ma1-*mi1) / s;                 /* "usage factor": how many of these steps does the data cover? */
   }

   /* same calculations for axis 2 */
   if (*ma2==*mi2) {
      if (*mi2>0) {*mi2=0; *ma2=2* *ma2;}
      else if (*mi2<0) {*mi2=2* *mi2; *ma2=0;}
      else {*mi2=-10; *ma2=10;}
   }
   d=(*ma2-*mi2)/n;
   *ma2-=0.00001*d;
   *mi2+=0.00001*d;
   d-=0.00001*d;
   e2=1.0;
   while (e2<d) e2*=10;
   while (e2>d) e2/=10;
   a=d/e2;
   i2=0;
   while (acceptable[i2+1]>=a) i2++;
   for (i=0;i<4;i++) {
      s = e2*acceptable[i2-i];
      n2[i] = ceil(*ma2/s) - floor(*mi2/s) ;
      x2[i] = (*ma2-*mi2) / s;
   }

   /* search for best combination: the combination for which the data covers as large a fraction of both axes as possible */
   best=0;
   ibest=jbest=0;
   for (i=0;i<4;i++) 
      for (j=0;j<4;j++) {
         double x;
         int n;
         n = n1[i];
         if (n2[j]>n) n=n2[j];
         x = (x1[i]/n) * (x2[j]/n);
         if (x>best*1.1 || (x>best && n>=*np)) { best=x; ibest=i; jbest=j; *np=n; }
      }
   
   n = *np;
   i1-=ibest;
   i2-=jbest;
   s = e1*acceptable[i1];
   *mi1 = s*floor(*mi1/s);
   *ma1 = *mi1+n*s;
   s = e2*acceptable[i2];
   *mi2 = s*floor(*mi2/s);
   *ma2 = *mi2+n*s;
}


static int samefreq(double a,double b)
{
   double sc=fabs(a)+fabs(b)+1.0;
   return fabs(a-b) < 1e-6*sc;
}

static GdkColor *curve_color_by_slot(int slot)
{
   /* Dedicated bright plotting palette.  Do not reuse geometry/axis colours here:
      multi-curve Sim Results and S-parameter plots should not repeat colours until
      a reasonably large number of curves has been drawn.  Keep c_gain as the
      single-curve colour via curve_color_for_outindex()/sparam_* wrappers. */
   static const char *palette_names[] = {
      "#d7191c", "#2c7bb6", "#1a9641", "#e66101",
      "#762a83", "#00a6d6", "#4daf4a", "#e7298a",
      "#a6761d", "#1b9e77", "#7570b3", "#d95f02",
      "#66a61e", "#e6ab02", "#a6cee3", "#fb9a99",
      "#cab2d6", "#b15928", "#00bfc4", "#f564e3",
      "#7cae00", "#619cff", "#ff61cc", "#00ba38"
   };
   static GdkColor palette[sizeof(palette_names)/sizeof(palette_names[0])];
   static int init=0;
   int n = sizeof(palette_names)/sizeof(palette_names[0]);
   int i;

   if (!init) {
      for (i=0;i<n;i++) getcolor((char*)palette_names[i], &palette[i]);
      init=1;
   }
   if (slot<0) slot=0;
   return &palette[slot % n];
}

static int curve_slot_for_outindex(int out_index)
{
   int i, n=0, seen[256];
   memset(seen,0,sizeof(seen));
   for (i=0;i<numneco;i++) {
      int oi=neco[i].out_index;
      if (oi<0 || oi>=256 || seen[oi]) continue;
      if (oi==out_index) return n;
      seen[oi]=1;
      n++;
   }
   return 0;
}

static int nec_output_curve_count(void)
{
   int i, n=0, seen[256];
   memset(seen,0,sizeof(seen));
   for (i=0;i<numneco;i++) {
      int oi=neco[i].out_index;
      if (oi<0 || oi>=256) oi=0;
      if (!seen[oi]) { seen[oi]=1; n++; }
   }
   return n;
}

static GdkColor *curve_color_for_outindex(int out_index)
{
   if (nec_output_curve_count() <= 1) return &c_gain;
   return curve_color_by_slot(curve_slot_for_outindex(out_index));
}

int have_sweep_outputs(void)
{
   int i, n=0, seen[256];
   memset(seen,0,sizeof(seen));
   for (i=0;i<numneco;i++)
      if (neco[i].has_sweep_value && neco[i].out_index>=0 && neco[i].out_index<256 && !seen[neco[i].out_index]) {
         seen[neco[i].out_index]=1; n++;
      }
   return n>1;
}

int get_unique_freqs(double *buf,int maxn)
{
   int i,n=0;
   for (i=0;i<numneco;i++) {
      if (n==0 || !samefreq(buf[n-1],neco[i].f)) {
         if (n<maxn) buf[n]=neco[i].f;
         n++;
      }
   }
   return n;
}

int freq_nearest_index(double f)
{
   double d,dbest=DBL_MAX;
   int i,ibest=-1;
   for (i=0;i<numneco;i++) {
      d=fabs(f-neco[i].f);
      if (d<dbest) { dbest=d; ibest=i; }
   }
   return ibest;
}

static int freqplot_entry_visible(NECoutput *ne)
{
   if (!freqplot_swap_var || !have_sweep_outputs()) return 1;
   if (!ne->has_sweep_value) return 0;
   if (freqplot_swap_freq<0 && numneco>0) freqplot_swap_freq=neco[0].f;
   return samefreq(ne->f,freqplot_swap_freq);
}

static double fxval(NECoutput *ne);
static const char *xlabel_unit(void);

#define idxOK(idx,ne) ((idx)>=0 && ( !ONLY_IF_RP(idx) || (ne)->rp ) && (ne)->d[(idx)]>-DBL_MAX)

static int label_contains_ci(const char *s,const char *needle)
{
   size_t nl;
   if (!s || !needle) return 0;
   nl=strlen(needle);
   if (nl==0) return 1;
   for (; *s; s++) {
      size_t i;
      for (i=0; i<nl; i++) {
         unsigned char a=(unsigned char)s[i];
         unsigned char b=(unsigned char)needle[i];
         if (!a) return 0;
         if (tolower(a)!=tolower(b)) break;
      }
      if (i==nl) return 1;
   }
   return 0;
}

static const char *marker_short_label(const char *s)
{
   if (!s) return "Y";
   if (label_contains_ci(s,"SWR")) return "SWR";
   if (label_contains_ci(s,"max F/B")) return "max F/B";
   if (label_contains_ci(s,"F/B")) return "F/B";
   if (label_contains_ci(s,"gain")) return "gain";
   if (label_contains_ci(s,"real")) return "R";
   if (label_contains_ci(s,"imag")) return "X";
   if (label_contains_ci(s,"|Z|")) return "|Z|";
   if (label_contains_ci(s,"phi")) return "phi";
   if (label_contains_ci(s,"theta")) return "theta";
   return s;
}

static void draw_nec_marker_readout(int xtext,int ytop,double f,
   const char *label1,const char *value1,GdkColor *color1,
   const char *label2,const char *value2,GdkColor *color2)
{
   char buf[256];
   int shown=0;
   int fh = freqplot_geom_fontheight();

   set_plot_text_color();
   snprintf(buf,sizeof(buf),"f %.6g MHz",f);
   X2_DrawStringSmall(xtext,ytop+1.2*fontheight,buf,0,0.0);

   if (label1 && value1 && value1[0]) {
      int yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
      if (color1) {
         SetForeground(color1);
         DrawLine(xtext,yline,xtext+2*fh,yline);
      }
      set_plot_text_color();
      snprintf(buf,sizeof(buf),"%s=%s",marker_short_label(label1),value1);
      X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
      shown++;
   }

   if (label2 && value2 && value2[0]) {
      int yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
      if (color2) {
         SetForeground(color2);
         DrawLine(xtext,yline,xtext+2*fh,yline);
      }
      set_plot_text_color();
      snprintf(buf,sizeof(buf),"%s=%s",marker_short_label(label2),value2);
      X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
   }
}

static int marker_value_string(NECoutput *mn,int idx,int idxa,char *buf,size_t cap)
{
   if (idxOK(idx,mn)) {
      snprintf(buf,cap,"%.6g",mn->d[idx]);
      return 1;
   }
   if (idxOK(idxa,mn)) {
      snprintf(buf,cap,"%.6g",mn->d[idxa]);
      return 1;
   }
   if (cap) buf[0]=0;
   return 0;
}

int freqindex_visible(double xval)
{
   int i,ibest=-1;
   double dbest=DBL_MAX;

   /* In Swap Var mode the x-axis is the swept variable.  Each visible point is
      usually a different output/sweep file, so preferring the previous
      out_index makes the marker stick to the first/previous point.  Search all
      visible entries instead. */
   if (freqplot_swap_var && have_sweep_outputs()) {
      for (i=0;i<numneco;i++) {
         double d;
         if (!freqplot_entry_visible(neco+i)) continue;
         d=fabs(fxval(neco+i)-xval);
         if (d<dbest) { ibest=i; dbest=d; }
      }
      return ibest;
   }

   {
      int pass;
      int preferred_out_index = (rp_index>=0 && rp_index<numneco) ? neco[rp_index].out_index : rp_out_index_pref;
      for (pass=0; pass<2; pass++) {
         ibest=-1;
         dbest=DBL_MAX;
         for (i=0;i<numneco;i++) {
            double d;
            if (!freqplot_entry_visible(neco+i)) continue;
            if (pass==0 && preferred_out_index>=0 && neco[i].out_index!=preferred_out_index) continue;
            d=fabs(fxval(neco+i)-xval);
            if (d<dbest) { ibest=i; dbest=d; }
         }
         if (ibest>=0) return ibest;
         if (preferred_out_index<0) break;
      }
   }
   return -1;
}

static int find_visible_entry_for_out_and_x(int out_index,double xval)
{
   int i,ibest=-1;
   double dbest=DBL_MAX;
   for (i=0;i<numneco;i++) {
      double d;
      if (out_index>=0 && neco[i].out_index!=out_index) continue;
      if (!freqplot_entry_visible(neco+i)) continue;
      d=fabs(fxval(neco+i)-xval);
      if (d<dbest) { ibest=i; dbest=d; }
   }
   return ibest;
}

static void draw_nec_sweep_marker_readout(int xtext,int ytop,double xval,
   int idx1,int idx2,int idx1a,int idx2a,
   const char *title1,const char *title2,GdkColor *color1,GdkColor *color2)
{
   char buf[320], v1[64], v2[64];
   int shown=0;
   int fh = freqplot_geom_fontheight();

   set_plot_text_color();
   if (freqplot_swap_var)
      snprintf(buf,sizeof(buf),"%s %.6g",xlabel_unit(),xval);
   else
      snprintf(buf,sizeof(buf),"f %.6g MHz",xval);
   X2_DrawStringSmall(xtext,ytop+1.2*fontheight,buf,0,0.0);

   if (freqplot_swap_var) {
      int mi=freqindex_visible(xval);
      if (mi<0) return;
      if (marker_value_string(neco+mi,idx1,idx1a,v1,sizeof(v1))) {
         int yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
         if (color1) { SetForeground(color1); DrawLine(xtext,yline,xtext+2*fh,yline); }
         set_plot_text_color();
         snprintf(buf,sizeof(buf),"%s=%s",marker_short_label(title1?title1:"Y1"),v1);
         X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
         shown++;
      }
      if (marker_value_string(neco+mi,idx2,idx2a,v2,sizeof(v2))) {
         int yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
         if (color2) { SetForeground(color2); DrawLine(xtext,yline,xtext+2*fh,yline); }
         set_plot_text_color();
         snprintf(buf,sizeof(buf),"%s=%s",marker_short_label(title2?title2:"Y2"),v2);
         X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
      }
      return;
   }

   {
      int li, seen[256];
      memset(seen,0,sizeof(seen));
      for (li=0; li<numneco && shown<8; li++) {
         int oi=neco[li].out_index;
         int mi, yline;
         GdkColor *cc;
         const char *olab;
         if (oi<0 || oi>=256 || seen[oi]) continue;
         mi=find_visible_entry_for_out_and_x(oi,xval);
         if (mi<0) continue;
         seen[oi]=1;
         cc=curve_color_for_outindex(oi);
         olab=neco[mi].sweep_label[0] ? neco[mi].sweep_label : "output";
         marker_value_string(neco+mi,idx1,idx1a,v1,sizeof(v1));
         marker_value_string(neco+mi,idx2,idx2a,v2,sizeof(v2));
         if (v1[0] && v2[0]) snprintf(buf,sizeof(buf),"%s %s=%s %s=%s",olab,marker_short_label(title1?title1:"Y1"),v1,marker_short_label(title2?title2:"Y2"),v2);
         else if (v1[0]) snprintf(buf,sizeof(buf),"%s %s=%s",olab,marker_short_label(title1?title1:"Y1"),v1);
         else if (v2[0]) snprintf(buf,sizeof(buf),"%s %s=%s",olab,marker_short_label(title2?title2:"Y2"),v2);
         else continue;
         yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
         SetForeground(cc);
         DrawLine(xtext,yline,xtext+2*fh,yline);
         set_plot_text_color();
         X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
         shown++;
      }
   }
}

static void draw_highlight_box_marker(int x,int y,GdkColor *color)
{
   if (color) SetForeground(color);
   DrawLine(x-4,y-4,x+4,y-4); DrawLine(x-4,y+4,x+4,y+4);
   DrawLine(x-4,y-4,x-4,y+4); DrawLine(x+4,y-4,x+4,y+4);
   SetForeground(&c_axis);
   DrawLine(x-6,y,x+6,y); DrawLine(x,y-6,x,y+6);
}

static void draw_highlight_cross_marker(int x,int y,GdkColor *color)
{
   if (color) SetForeground(color);
   DrawLine(x-5,y,x,y-5); DrawLine(x-5,y,x,y+5);
   DrawLine(x+5,y,x,y-5); DrawLine(x+5,y,x,y+5);
   SetForeground(&c_axis);
   DrawLine(x-6,y,x+6,y); DrawLine(x,y-6,x,y+6);
}

static int unique_visible_out_indices(int *out_idx,int maxn)
{
   int i,n=0,seen[256];
   memset(seen,0,sizeof(seen));
   for (i=0;i<numneco;i++) {
      int oi=neco[i].out_index;
      if (oi<0 || oi>=256 || seen[oi]) continue;
      if (!freqplot_entry_visible(neco+i)) continue;
      if (n<maxn) out_idx[n]=oi;
      seen[oi]=1;
      n++;
   }
   return n;
}

static int nec_smith_readout_reserve(int fh);
static int sparam_xy_readout_reserve(int fh);

static void draw_nec_smith_marker_readout(double cx,double rad,double ytop)
{
   int reserve = nec_smith_readout_reserve(fontheight);
   int xtext=(int)(cx + rad + 2*fontheight);
   int shown=0;
   char buf[256];
   if (xtext < 2*fontheight) xtext = 2*fontheight;
   if (xtext > win2sizex - reserve + fontheight) xtext = win2sizex - reserve + fontheight;
   set_plot_text_color();
   if (rp_index<0 || rp_index>=numneco) return;
   if (freqplot_swap_var && have_sweep_outputs())
      snprintf(buf,sizeof(buf),"%s %.6g",xlabel_unit(),fxval(neco+rp_index));
   else
      snprintf(buf,sizeof(buf),"f %.6g MHz",fxval(neco+rp_index));
   X2_DrawStringSmall(xtext,ytop+1.2*fontheight,buf,0,0.0);

   if (have_sweep_outputs()) {
      int outs[256], nout, k;
      nout=unique_visible_out_indices(outs,256);
      for (k=0;k<nout && shown<8;k++) {
         int mi=find_visible_entry_for_out_and_x(outs[k],fxval(neco+rp_index));
         char line[256];
         double zr,zi;
         int yline;
         GdkColor *cc;
         const char *olab;
         if (mi<0 || !(idxOK(neco_zr,neco+mi) && idxOK(neco_zi,neco+mi))) continue;
         zr=neco[mi].d[neco_zr]; zi=neco[mi].d[neco_zi];
         cc=curve_color_for_outindex(outs[k]);
         olab=neco[mi].sweep_label[0] ? neco[mi].sweep_label : "output";
         snprintf(line,sizeof(line),"%s  R=%.6g  X=%.6g",olab,zr,zi);
         yline=(int)(ytop+(2.85+shown*1.15)*fontheight);
         SetForeground(cc);
         DrawLine(xtext,yline,xtext+2*fontheight,yline);
         set_plot_text_color();
         X2_DrawStringSmall(xtext+2.6*fontheight,yline,line,0,0.5);
         shown++;
      }
   } else if (idxOK(neco_zr,neco+rp_index) && idxOK(neco_zi,neco+rp_index)) {
      int yline=(int)(ytop+2.85*fontheight);
      snprintf(buf,sizeof(buf),"R=%.6g  X=%.6g",neco[rp_index].d[neco_zr],neco[rp_index].d[neco_zi]);
      SetForeground(&c_gain);
      DrawLine(xtext,yline,xtext+2*fontheight,yline);
      set_plot_text_color();
      X2_DrawStringSmall(xtext+2.6*fontheight,yline,buf,0,0.5);
   }
}

static double fxval(NECoutput *ne)
{
   return (freqplot_swap_var && have_sweep_outputs()) ? ne->sweep_value : ne->f;
}

static const char *xlabel_unit(void)
{
   int i;
   if (!(freqplot_swap_var && have_sweep_outputs())) return "MHz";
   for (i=0;i<numneco;i++) if (neco[i].has_sweep_value && neco[i].sweep_var[0]) return neco[i].sweep_var;
   return "var";
}
double minf,maxf;
int xleft, xright;

static int nec_smith_readout_reserve(int fh)
{
#ifdef _WIN32
   return 21*fh;
#else
   return 19*fh;
#endif
}

static int sparam_xy_readout_reserve(int fh)
{
   /* v2.22: use the same protected right-side readout strip as the NEC .out
      X-Y plots.  This keeps S-parameter phase/magnitude plots aligned with
      the .out 3-panel layout and prevents marker values from drifting into
      a different column. */
#ifdef _WIN32
   return 24*fh;
#else
   return 22*fh;
#endif
}

/* Shared 3-panel Sim Results layout.  Both NEC .out and S-parameter tabs
   use these fractions when they display: Smith chart + two X-Y plots.  This
   keeps the two tabs visually aligned across Linux and Windows. */
/* v2.24: match the preferred .out GAIN+SWR 3-panel layout:
   compact Smith chart at the top, with larger X-Y plots below. */
#define SIM3_SMITH_TOP   0.020
#define SIM3_SMITH_BOT   0.430
#define SIM3_XY1_TOP     0.455
#define SIM3_XY1_BOT     0.700
#define SIM3_XY2_TOP     0.745
#define SIM3_XY2_BOT     0.985

/* Shared 2-panel Sim Results layout used when no Smith chart is shown.
   Keep NEC .out and S-parameter tabs aligned while preserving the approved
   3-panel Smith + 2 X-Y layout above. */
#define SIM2_XY1_TOP     0.045
#define SIM2_XY1_BOT     0.485
#define SIM2_XY2_TOP     0.545
#define SIM2_XY2_BOT     0.985

static int sim_xy_xleft(int fh)
{
   return 6*fh;
}

static int sim_xy_xright(int fh)
{
   /* Reserve a real right-hand marker strip.  Increasing the window alone is
      not enough because the plot expands with it; the readout strip must be
      protected explicitly, especially on GTK2/Win32/Pango. */
#ifdef _WIN32
   int reserve = 24*fh;
#else
   int reserve = 22*fh;
#endif
   int xr = win2sizex - reserve;
   if (xr < sim_xy_xleft(fh) + 12*fh) xr = win2sizex - 8*fh;
   return xr;
}

static int sim_xy_yticks(int ybot,int ytop,int fh)
{
   int n = (ybot-ytop)/(2*fh);
   if (n < 2) n = 2;
   return n;
}


void freqplot(
   int idx1,                        /* index in neco[].d[] of quantity for left axis */
   int idx2,                        /* index in neco[].d[] of quantity for right axis */
   int idx1a,                       /* index in neco[].d[] of second quantity for left axis (dotted line) */
   int idx2a,                       /* index in neco[].d[] of second quantity for right axis (dotted line) */
   char *title1, char *title2,      /* titles for left and right */
   char *title,                     /* center title */
   GdkColor *color1, GdkColor *color2,  /* colours for both curves */
   double ybotf, double ytopf       /* vertical position; 0...1 = top...bottom of window */
)
{
   int ybot, ytop;
   int i;
   double min1,max1, min2, max2;
   NECoutput *ne;
   int ntx,nty;
   int fh = freqplot_geom_fontheight();

   /* choose the corner points of the graph area */
   ybot = ybotf*win2sizey - 2*fh;
   ytop = ytopf*win2sizey + fh;
   xleft = sim_xy_xleft(fh);
   xright = sim_xy_xright(fh);
   if (win2sizex < 80 || win2sizey < 80) return;
   if (xright <= xleft + 4 || ybot <= ytop + 4) return;

   /* find the ranges */
   minf=DBL_MAX; maxf=-DBL_MAX;
   min1=min2=DBL_MAX;
   max1=max2=-DBL_MAX;
   for (i=0, ne=neco; i<numneco; i++, ne++) {
      if (!freqplot_entry_visible(ne)) continue;
      { double xv=fxval(ne); if (xv < minf) minf=xv; if (xv > maxf) maxf=xv; }
      if (idxOK(idx1,ne)) {
         if (ne->d[idx1] < min1) min1=ne->d[idx1];
         if (ne->d[idx1] > max1) max1=ne->d[idx1];
      }
      if (idxOK(idx1a,ne)) {
         if (ne->d[idx1a] < min1) min1=ne->d[idx1a];
         if (ne->d[idx1a] > max1) max1=ne->d[idx1a];
      }
      if (idxOK(idx2,ne)) {
         if (ne->d[idx2] < min2) min2=ne->d[idx2];
         if (ne->d[idx2] > max2) max2=ne->d[idx2];
      }
      if (idxOK(idx2a,ne)) {
         if (ne->d[idx2a] < min2) min2=ne->d[idx2a];
         if (ne->d[idx2a] > max2) max2=ne->d[idx2a];
      }
   }
   if (minf>maxf) return;
   if (min1>max1) { idx1=-1; idx1a=-1; }
   if (min2>max2) { idx2=-1; idx2a=-1; }

   /* extend the ranges to have 'round' numbers at each division */
   ntx=(xright-xleft)/fh/3;
   fixrange1(&minf,&maxf,&ntx);
   nty = sim_xy_yticks(ybot,ytop,fh);
   if (idx1>=0) {
      if (idx1==neco_zr) {
         if (max1 > 20*r0) max1 = 20*r0;
      }
   }
   if (idx2>=0) {
      if (idx2==neco_zi || idx2==neco_zabs) {
         if (max2 > 20*r0   &&  min2 < 20*r0)   max2 = 20*r0;
         if (min2 < -20*r0  &&  max2 > -20*r0)  min2 = -20*r0;
      }
   }
   if (idx1==neco_swr) { min1=0; if (max1>10) max1=9; else max1-=1; }
   if (idx2==neco_swr) { min2=0; if (max2>10) max2=9; else max2-=1; }
   if (idx1<0 && idx1a<0) {
      if (idx2<0 && idx2a<0) return;
      fixrange1(&min2,&max2,&nty);
   } else {
      if (idx2<0 && idx2a<0) fixrange1(&min1,&max1,&nty);
      else fixrange2(&min1,&max1,&min2,&max2,&nty);
   }
   if (idx1==neco_swr) { min1+=1; max1+=1; }
   if (idx2==neco_swr) { min2+=1; max2+=1; }



   /* macros for converting from "real" values to screen coordinates */
#define sx(f) (((f)-minf)/(maxf-minf)*(xright-xleft)+xleft)
#define sy1(f) (((f)-min1)/(max1-min1)*(ytop-ybot)+ybot)
#define sy2(f) (((f)-min2)/(max2-min2)*(ytop-ybot)+ybot)

   freqplot_xleft=xleft; freqplot_xright=xright; freqplot_minx=minf; freqplot_maxx=maxf;

   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   /* vertical grid lines and associated labels */
   for (i=0; i<=ntx; i++) {
      double f;
      int x;
      char s[20];
      f=minf+(maxf-minf)*((double)i)/ntx;
      x=sx(f);
      if (i>0 && i<ntx) {
         SetForeground(&c_scale);
         DrawLine(x,ybot,x,ytop);
      }
      set_xy_axis_color();
      sprintf(s,"%g",f);
      X2_DrawString(x,ybot+1,s,0.5,1);
      if (i==ntx) {
         /* Put the X-axis unit / swept-variable name to the right of the
            last tick label.  Drawing it at the same X coordinate made it
            overlap the rightmost number (especially in Swap Var mode). */
         DrawString(xright+3*fh,ybot+1,(char *)xlabel_unit(),0,1);
      }
   }
   if (idx1<0) { min1=1; max1=2; }
   /* horizontal grid lines and associated labels */
   for (i=0; i<=nty; i++) {
      double f;
      int y;
      char s[20];
      f=min1+(max1-min1)*((double)i)/nty;
      if (fabs(f/(max1-min1))<0.1/nty) f=0;
      y=sy1(f);
      if (i>0 && i<nty) {
         SetForeground(&c_scale);
         DrawLine(xleft,y,xright,y);
      }
      if (idx1>=0) {
         sprintf(s,"%g  ",f);
         set_xy_axis_color();
         X2_DrawString(xleft,y,s,1,0.5);
      }
      if (idx2>=0) {
         f=min2+(max2-min2)*((double)i)/nty;
         if (fabs(f/(max2-min2))<0.1/nty) f=0;
         y=sy2(f);
         sprintf(s,"  %g",f);
         set_xy_axis_color();
         X2_DrawString(xright,y,s,0,0.5);
      }
   }
   set_xy_axis_color();
   /* border around the graph */
   DrawLine(xleft,ybot,xright,ybot);
   DrawLine(xleft,ytop,xright,ytop);
   DrawLine(xleft,ybot,xleft,ytop);
   DrawLine(xright,ybot,xright,ytop);

   /* title(s) */
   if (title) {
      set_xy_axis_color();
      DrawString((xleft+xright)/2, ytop-1, title, 0.5,0);
   }

   /* marker cursor for the currently selected point */
   if (rp_index>=0 && rp_index<numneco && (!freqplot_swap_var || have_sweep_outputs())) {
      int xc = sx(fxval(neco+rp_index));
      SetForeground(&c_back);
      DrawLine(xc, ytop, xc, ybot);
   }
   if (title1) {
      set_xy_axis_color();
      DrawString(xleft-fh, ytop-1, title1, 0,0);
   }
   if (title2) {
      set_xy_axis_color();
      DrawString(xright+fh, ytop-1, title2, 1,0);
   }

   /* marker readout: draw it in the reserved strip to the right of the
      plot/right-axis labels, not inside the graph area. */
   if (rp_index>=0 && rp_index<numneco && (!freqplot_swap_var || have_sweep_outputs())) {
      NECoutput *mn=neco+rp_index;
      char v1[80], v2[80];
      int xtext = xright + 4*fh;
      if (xtext > win2sizex - 12*fh) xtext = win2sizex - 12*fh;
      if (xtext < xright + 2*fh) xtext = xright + 2*fh;
      if (have_sweep_outputs()) {
         draw_nec_sweep_marker_readout(xtext,ytop,fxval(mn),
            idx1,idx2,idx1a,idx2a,title1,title2,color1,color2);
      } else {
         v1[0]=0; v2[0]=0;
         if (idxOK(idx1,mn)) snprintf(v1,sizeof(v1),"%.6g",mn->d[idx1]);
         else if (idxOK(idx1a,mn)) snprintf(v1,sizeof(v1),"%.6g",mn->d[idx1a]);
         if (idxOK(idx2,mn)) snprintf(v2,sizeof(v2),"%.6g",mn->d[idx2]);
         else if (idxOK(idx2a,mn)) snprintf(v2,sizeof(v2),"%.6g",mn->d[idx2a]);
         {
            /* Marker swatches must match the actual curve colour, not the
               left/right axis colour.  For ordinary .out plots the first
               quantity is drawn with the output/curve slot colour; the second
               quantity, when present on the right axis, keeps its own curve
               colour because the drawing path uses color2 for it. */
            GdkColor *mcolor1 = NULL, *mcolor2 = NULL;
            if (idx1>=0 || idx1a>=0) {
               mcolor1 = curve_color_for_outindex(mn->out_index);
            }
            if (idx2>=0 || idx2a>=0) mcolor2 = color2;
            draw_nec_marker_readout(xtext,ytop,mn->f,
               title1?title1:"Y1",v1,mcolor1,
               title2?title2:"Y2",v2,mcolor2);
         }
      }
   }

   if (have_sweep_outputs() && !freqplot_swap_var) {
      int li, shown=0, seen[256];
      memset(seen,0,sizeof(seen));
      for (li=0; li<numneco && shown<8; li++) if (neco[li].out_index>=0 && neco[li].out_index<256 && !seen[neco[li].out_index]) {
         int yy = ytop + fh*(shown+1);
         int line_y = yy + fh/2;
         GdkColor *cc = curve_color_for_outindex(neco[li].out_index);
         char *lab = neco[li].sweep_label[0] ? neco[li].sweep_label : "output";
         seen[neco[li].out_index]=1;
         SetForeground(cc);
         DrawLine(xright-8*fh, line_y, xright-5*fh, line_y);
         DrawLine(xright-13*fh/2, line_y-2, xright-13*fh/2, line_y+2);
         X2_DrawStringSmall(xright-4*fh, line_y, lab, 0, 0.5);
         shown++;
      }
   }

   /* the actual data points and connecting lines */
   SetClipRectangle(xleft-2,ytop,xright+2,ybot);
   if (freqplot_swap_var && have_sweep_outputs()) {
      int hx1=0, hx2=0, hx1a=0, hx2a=0;
      int lx1=0, ly1=0, lx2=0, ly2=0, lx1a=0, ly1a=0, lx2a=0, ly2a=0;
      for (i=0, ne=neco; i<numneco; i++, ne++) {
         int x,y;
         if (!freqplot_entry_visible(ne)) continue;
         x=sx(fxval(ne));
         if (idx1a>=0 || idx2a>=0) SetLineAttributes(0, GDK_LINE_ON_OFF_DASH, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         if (idxOK(idx1a,ne)) {
            y=sy1(ne->d[idx1a]); SetForeground(color1);
            if (numneco < win2sizex / 4) { DrawLine(x-2,y-2,x+2,y-2); DrawLine(x-2,y+2,x+2,y+2); DrawLine(x-2,y-2,x-2,y+2); DrawLine(x+2,y-2,x+2,y+2); }
            if (hx1a) DrawLine(lx1a,ly1a,x,y);
            lx1a=x; ly1a=y; hx1a=1;
         }
         if (idxOK(idx2a,ne)) {
            y=sy2(ne->d[idx2a]); SetForeground(color2);
            if (numneco < win2sizex / 4) { DrawLine(x-3,y,x,y-3); DrawLine(x-3,y,x,y+3); DrawLine(x+3,y,x,y-3); DrawLine(x+3,y,x,y+3); }
            if (hx2a) DrawLine(lx2a,ly2a,x,y);
            lx2a=x; ly2a=y; hx2a=1;
         }
         if (idx1a>=0 || idx2a>=0) SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         if (idxOK(idx1,ne)) {
            y=sy1(ne->d[idx1]); SetForeground(color1);
            if (numneco < win2sizex / 4) { DrawLine(x-2,y-2,x+2,y-2); DrawLine(x-2,y+2,x+2,y+2); DrawLine(x-2,y-2,x-2,y+2); DrawLine(x+2,y-2,x+2,y+2); }
            if (hx1) DrawLine(lx1,ly1,x,y);
            lx1=x; ly1=y; hx1=1;
         }
         if (idxOK(idx2,ne)) {
            y=sy2(ne->d[idx2]); SetForeground(color2);
            if (numneco < win2sizex / 4) { DrawLine(x-3,y,x,y-3); DrawLine(x-3,y,x,y+3); DrawLine(x+3,y,x,y-3); DrawLine(x+3,y,x,y+3); }
            if (hx2) DrawLine(lx2,ly2,x,y);
            lx2=x; ly2=y; hx2=1;
         }
      }
   } else {
      int lastx1_by_out[256], lasty1_by_out[256], have1[256];
      int lastx2_by_out[256], lasty2_by_out[256], have2[256];
      int lastx1a_by_out[256], lasty1a_by_out[256], have1a[256];
      int lastx2a_by_out[256], lasty2a_by_out[256], have2a[256];
      int oi;
      memset(have1,0,sizeof(have1)); memset(have2,0,sizeof(have2));
      memset(have1a,0,sizeof(have1a)); memset(have2a,0,sizeof(have2a));
      for (i=0, ne=neco; i<numneco; i++, ne++) {
         int x,y;
         GdkColor *cc;
         if (!freqplot_entry_visible(ne)) continue;
         x=sx(fxval(ne));
         oi=(ne->out_index>=0 && ne->out_index<256) ? ne->out_index : 0;
         cc = curve_color_for_outindex(ne->out_index);
         if (idx1a>=0 || idx2a>=0) SetLineAttributes(0, GDK_LINE_ON_OFF_DASH, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         if (idxOK(idx1a,ne)) {
            y = sy1(ne->d[idx1a]);
            SetForeground(cc);
            if (numneco < win2sizex / 4) { DrawLine(x-2,y-2,x+2,y-2); DrawLine(x-2,y+2,x+2,y+2); DrawLine(x-2,y-2,x-2,y+2); DrawLine(x+2,y-2,x+2,y+2); }
            if (have1a[oi]) DrawLine(lastx1a_by_out[oi],lasty1a_by_out[oi],x,y);
            lastx1a_by_out[oi]=x; lasty1a_by_out[oi]=y; have1a[oi]=1;
         }
         if (idxOK(idx2a,ne)) {
            y = sy2(ne->d[idx2a]);
            SetForeground(color2 ? color2 : cc);
            if (numneco < win2sizex / 4) { DrawLine(x-3,y,x,y-3); DrawLine(x-3,y,x,y+3); DrawLine(x+3,y,x,y-3); DrawLine(x+3,y,x,y+3); }
            if (have2a[oi]) DrawLine(lastx2a_by_out[oi],lasty2a_by_out[oi],x,y);
            lastx2a_by_out[oi]=x; lasty2a_by_out[oi]=y; have2a[oi]=1;
         }
         if (idx1a>=0 || idx2a>=0) SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         if (idxOK(idx1,ne)) {
            y = sy1(ne->d[idx1]);
            SetForeground(cc);
            if (numneco < win2sizex / 4) { DrawLine(x-2,y-2,x+2,y-2); DrawLine(x-2,y+2,x+2,y+2); DrawLine(x-2,y-2,x-2,y+2); DrawLine(x+2,y-2,x+2,y+2); }
            if (have1[oi]) DrawLine(lastx1_by_out[oi],lasty1_by_out[oi],x,y);
            lastx1_by_out[oi]=x; lasty1_by_out[oi]=y; have1[oi]=1;
         }
         if (idxOK(idx2,ne)) {
            y = sy2(ne->d[idx2]);
            SetForeground(color2 ? color2 : cc);
            if (numneco < win2sizex / 4) { DrawLine(x-3,y,x,y-3); DrawLine(x-3,y,x,y+3); DrawLine(x+3,y,x,y-3); DrawLine(x+3,y,x,y+3); }
            if (have2[oi]) DrawLine(lastx2_by_out[oi],lasty2_by_out[oi],x,y);
            lastx2_by_out[oi]=x; lasty2_by_out[oi]=y; have2[oi]=1;
         }
      }
   }

   /* In Swap Var mode, highlight the selected point with a more visible marker
      on the plotted data, not only via the vertical cursor/readout strip. */
   if (freqplot_swap_var && rp_index>=0 && rp_index<numneco && freqplot_entry_visible(neco+rp_index)) {
      int x = sx(fxval(neco+rp_index));
      int y;
      if (idxOK(idx1a,neco+rp_index)) { y=sy1(neco[rp_index].d[idx1a]); draw_highlight_box_marker(x,y,color1); }
      if (idxOK(idx2a,neco+rp_index)) { y=sy2(neco[rp_index].d[idx2a]); draw_highlight_cross_marker(x,y,color2); }
      if (idxOK(idx1,neco+rp_index))  { y=sy1(neco[rp_index].d[idx1]);  draw_highlight_box_marker(x,y,color1); }
      if (idxOK(idx2,neco+rp_index))  { y=sy2(neco[rp_index].d[idx2]);  draw_highlight_cross_marker(x,y,color2); }
   }
   SetClipRectangle(0,0,win2sizex,win2sizey);
}


static void smith_gamma(double r,double x,double *gr,double *gi)
{
   double den=(r+1.0)*(r+1.0)+x*x;
   *gr=((r-1.0)*(r+1.0)+x*x)/den;
   *gi=(2.0*x)/den;
}

static int smith_px(double gx,double cx,double rad) { return (int)(cx + rad*gx + 0.5); }
static int smith_py(double gy,double cy,double rad) { return (int)(cy - rad*gy + 0.5); }

static void smith_draw_label(double gx,double gy,double cx,double cy,double rad,const char *s,double extra)
{
   double rr = sqrt(gx*gx + gy*gy), ex = gx, ey = gy;
   if (rr>1e-9) { ex/=rr; ey/=rr; }
   X2_DrawStringSmall(smith_px(gx+extra*ex,cx,rad), smith_py(gy+extra*ey,cy,rad), (char *)s, 0.5, 0.5);
}

static void draw_smith_curve_fixed_r(double r,double xmin,double xmax,double cx,double cy,double rad)
{
   int k,px0=0,py0=0,have=0;
   for (k=0;k<=320;k++) {
      double x=xmin+(xmax-xmin)*k/320.0, gx,gy;
      smith_gamma(r,x,&gx,&gy);
      if (gx*gx+gy*gy>1.00001) { have=0; continue; }
      if (have) DrawLine(px0,py0,smith_px(gx,cx,rad),smith_py(gy,cy,rad));
      px0=smith_px(gx,cx,rad); py0=smith_py(gy,cy,rad); have=1;
   }
}

static void draw_smith_curve_fixed_x(double x,double cx,double cy,double rad)
{
   int k,px0=0,py0=0,have=0;

   if (fabs(x)<1e-12) return;

   /* Draw constant-reactance arc by sweeping the normalized resistance.
      Parameterizing the full circle directly causes most of the arc for
      |x|>=1 to fall outside the Smith chart and disappear after clipping.
      Sweeping r from 0..infinity follows the physically relevant branch
      entirely inside the unit circle. */
   for (k=0;k<=1200;k++) {
      double t=(double)k/1200.0;
      double r = 80.0*t/(1.0-t+1e-9);
      double gx,gy;
      smith_gamma(r,x,&gx,&gy);
      if (gx*gx+gy*gy>1.00001) { have=0; continue; }
      if (have) DrawLine(px0,py0,smith_px(gx,cx,rad),smith_py(gy,cy,rad));
      px0=smith_px(gx,cx,rad); py0=smith_py(gy,cy,rad); have=1;
   }
}

static void draw_smithchart(double ybotf,double ytopf)
{
   static double rvals[]={0.2,0.5,1.0,2.0,5.0,-1.0};
   static double xvals[]={0.2,0.5,1.0,2.0,5.0,-1.0};
   double ybot, ytop, cx, cy, rad;
   int i,k;
   int fh = freqplot_geom_fontheight();
   char buf[32];

   ybot = ybotf*win2sizey - fh;
   ytop = ytopf*win2sizey + fh;
   xleft = 2*fh;
   xright = win2sizex - nec_smith_readout_reserve(fh);
   if (win2sizex < 80 || win2sizey < 80) return;
   if (xright <= xleft + 4 || ybot <= ytop + 4) return;
   cx = (xleft + xright) / 2.0;
   cy = (ybot + ytop) / 2.0 + 0.15*fh;
   rad = (ybot - ytop) * 0.47;
   if (rad > (xright - xleft) * 0.47) rad = (xright - xleft) * 0.47;

   SetForeground(&c_axis);
   X2_DrawStringSmall(cx, ytop-fh, "Smith chart", 0.5, 0.0);

   /* outer circle */
   {
      int prevx=0, prevy=0;
      for (k=0;k<=360;k++) {
         double a=2*M_PI*k/360.0;
         int x=(int)(cx + rad*cos(a) + 0.5);
         int y=(int)(cy - rad*sin(a) + 0.5);
         if (k>0) DrawLine(prevx,prevy,x,y);
         prevx=x; prevy=y;
      }
   }

   /* horizontal axis */
   SetForeground(&c_scale);
   DrawLine((int)(cx-rad),(int)cy,(int)(cx+rad),(int)cy);

   /* constant resistance circles */
   for (i=0; rvals[i]>=0; i++) {
      draw_smith_curve_fixed_r(rvals[i],-20.0,20.0,cx,cy,rad);
      smith_gamma(rvals[i],0,&ybot,&ytop);
      sprintf(buf, "%g", rvals[i]);
      SetForeground(&c_axis);
      X2_DrawStringSmall(smith_px(ybot,cx,rad), smith_py(0,cy,rad), buf, 0.5, 0.0);
      SetForeground(&c_scale);
   }

   /* constant reactance arcs */
   for (i=0; xvals[i]>=0; i++) {
      double gx,gy;
      draw_smith_curve_fixed_x(xvals[i],cx,cy,rad);
      draw_smith_curve_fixed_x(-xvals[i],cx,cy,rad);
      smith_gamma(0,xvals[i],&gx,&gy);
      SetForeground(&c_axis);
      sprintf(buf,"j%g",xvals[i]);
      smith_draw_label(gx, gy, cx, cy, rad, buf, (xvals[i] < 1.0) ? 0.11 : 0.055);
      sprintf(buf,"-j%g",xvals[i]);
      smith_draw_label(gx, -gy, cx, cy, rad, buf, (xvals[i] < 1.0) ? 0.11 : 0.055);
      SetForeground(&c_scale);
   }

   /* draw impedance locus: one coloured curve per output-set */
   {
      int lastx_by_out[256], lasty_by_out[256], have_by_out[256];
      memset(have_by_out,0,sizeof(have_by_out));
      for (i=0;i<numneco;i++) {
         NECoutput *ne = neco+i;
         double zr, zi, gx, gy;
         int oi, x, y;
         if (!(idxOK(neco_zr,ne) && idxOK(neco_zi,ne))) continue;
         zr = ne->d[neco_zr] / r0;
         zi = ne->d[neco_zi] / r0;
         smith_gamma(zr,zi,&gx,&gy);
         if (gx*gx+gy*gy>1.00001) continue;
         oi=(ne->out_index>=0 && ne->out_index<256) ? ne->out_index : 0;
         SetForeground(curve_color_for_outindex(ne->out_index));
         x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
         if (have_by_out[oi]) DrawLine(lastx_by_out[oi],lasty_by_out[oi],x,y);
         if (numneco < win2sizex / 5) {
            DrawLine(x-2,y-2,x+2,y-2); DrawLine(x-2,y+2,x+2,y+2);
            DrawLine(x-2,y-2,x-2,y+2); DrawLine(x+2,y-2,x+2,y+2);
         }
         lastx_by_out[oi]=x; lasty_by_out[oi]=y; have_by_out[oi]=1;
      }
   }

   /* marker(s) for the selected point(s) plus a right-side marker readout */
   if (rp_index>=0 && rp_index<numneco) {
      if (have_sweep_outputs()) {
         int outs[256], nout, k;
         nout=unique_visible_out_indices(outs,256);
         for (k=0;k<nout;k++) {
            int mi=find_visible_entry_for_out_and_x(outs[k],fxval(neco+rp_index));
            double gx,gy; int x,y;
            if (mi<0 || !(idxOK(neco_zr,neco+mi) && idxOK(neco_zi,neco+mi))) continue;
            smith_gamma(neco[mi].d[neco_zr]/r0, neco[mi].d[neco_zi]/r0, &gx,&gy);
            x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
            draw_highlight_cross_marker(x,y,curve_color_for_outindex(outs[k]));
         }
      } else if (idxOK(neco_zr,neco+rp_index) && idxOK(neco_zi,neco+rp_index)) {
         double gx,gy; int x,y;
         smith_gamma(neco[rp_index].d[neco_zr]/r0, neco[rp_index].d[neco_zi]/r0, &gx,&gy);
         x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
         draw_highlight_cross_marker(x,y,&c_gain);
      }
      draw_nec_smith_marker_readout(cx,rad,ytop);
   }
}

double xfreq(int x)
{
   if (freqplot_xright==freqplot_xleft) return freqplot_minx;
   return ((double)x-freqplot_xleft)/(freqplot_xright-freqplot_xleft)*(freqplot_maxx-freqplot_minx)+freqplot_minx;
}


int freqx(double f)
{
   if (freqplot_maxx==freqplot_minx) return freqplot_xleft;
   return (int)(((f)-freqplot_minx)/(freqplot_maxx-freqplot_minx)*(freqplot_xright-freqplot_xleft)+freqplot_xleft+0.5);
}


int freqindex_preferred(double f,int preferred_out_index)
{
   double d,dbest;
   int i,ibest,pass;

   for (pass=0; pass<2; pass++) {
      ibest=-1;
      dbest=DBL_MAX;
      for (i=0;i<numneco;i++) {
         if (!neco[i].rp && !neco[i].cu && !neco[i].nf) continue;
         if (pass==0 && preferred_out_index>=0 && neco[i].out_index!=preferred_out_index) continue;
         d=fabs(f-neco[i].f);
         if (d<dbest) {
            ibest=i;
            dbest=d;
         }
      }
      if (ibest>=0) return ibest;
      if (preferred_out_index<0) break;
   }
   return -1;
}

int freqindex(double f)
{
   return freqindex_preferred(f,rp_out_index_pref);
}




static int sparam_any_enabled(void)
{
   int i,j;
   for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) return 1;
   return 0;
}

static double sparam_mag_db_val_sw(int sw,int r,int i,int j)
{
   double sr,si,m;
   sparam_display_s(0,sw,r,i,j,&sr,&si);
   m=hypot(sr,si);
   if (m<1e-12) m=1e-12;
   return 20.0*log10(m);
}

static double sparam_phase_val_sw(int sw,int r,int i,int j)
{
   double sr,si;
   sparam_display_s(0,sw,r,i,j,&sr,&si);
   return atan2(si,sr)*180.0/M_PI;
}

static double sparam_inter_mag_db_val_sw(int sw,int r,int i,int j)
{
   double sr,si,m;
   sparam_display_s(1,sw,r,i,j,&sr,&si);
   m=hypot(sr,si);
   if (m<1e-12) m=1e-12;
   return 20.0*log10(m);
}

static double sparam_inter_phase_val_sw(int sw,int r,int i,int j)
{
   double sr,si;
   sparam_display_s(1,sw,r,i,j,&sr,&si);
   return atan2(si,sr)*180.0/M_PI;
}

static int nearest_sparam_inter_index(double f)
{
   int i,ib=0;
   double db=DBL_MAX;
   if (sparam_inter_nfreq<=0) return 0;
   for (i=0;i<sparam_inter_nfreq;i++) {
      double d=fabs(sparam_inter_freq[i]-f);
      if (d<db) { db=d; ib=i; }
   }
   return ib;
}

static void sparam_range(int want_phase,double *minv,double *maxv)
{
   int sw,r,i,j;
   *minv=DBL_MAX; *maxv=-DBL_MAX;
   for (sw=0; sw<sparam_nsweeps; sw++) for (r=0;r<sparam_nfreq;r++) for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
      double v=want_phase ? sparam_phase_val_sw(sw,r,i,j) : sparam_mag_db_val_sw(sw,r,i,j);
      if (v<*minv) *minv=v;
      if (v>*maxv) *maxv=v;
   }
   if (sparam_use_inter) {
      for (sw=0; sw<sparam_inter_nsweeps; sw++) for (r=0;r<sparam_inter_nfreq;r++) for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
         double v=want_phase ? sparam_inter_phase_val_sw(sw,r,i,j) : sparam_inter_mag_db_val_sw(sw,r,i,j);
         if (v<*minv) *minv=v;
         if (v>*maxv) *maxv=v;
      }
   }
   if (*minv>*maxv) { *minv=-1; *maxv=1; }
}

static double sparam_mag_db_val(int r,int i,int j)
{
   double m=smag(r,i,j);
   if (m<1e-12) m=1e-12;
   return 20.0*log10(m);
}

static double sparam_phase_val(int r,int i,int j)
{
   return sphase(r,i,j);
}

static int sparam_label_is_inter(int sw)
{
   return (sw>=0 && sw<sparam_nsweeps && strstr(sparam_sweep_label[sw]," inter")!=NULL);
}


static void sparam_base_label(int sw,char *buf,size_t cap)
{
   const char *p;
   size_t n;
   if (!buf || cap==0) return;
   buf[0]=0;
   if (sw<0 || sw>=sparam_nsweeps) return;
   p=strstr(sparam_sweep_label[sw]," inter");
   if (!p) {
      snprintf(buf,cap,"%s",sparam_sweep_label[sw]);
      return;
   }
   n=(size_t)(p-sparam_sweep_label[sw]);
   if (n>=cap) n=cap-1;
   memcpy(buf,sparam_sweep_label[sw],n);
   buf[n]=0;
}

static int sparam_base_slot(int sw)
{
   int k,slot=0;
   char b[128],bk[128];
   if (sw<0) return 0;
   sparam_base_label(sw,b,sizeof(b));
   for (k=0;k<sw && k<sparam_nsweeps;k++) {
      sparam_base_label(k,bk,sizeof(bk));
      if (!strcmp(b,bk)) return slot;
      slot++;
   }
   return slot;
}

static int sparam_inter_base_slot(int isw)
{
   int sw;
   char b[128],bk[128];
   const char *p;
   size_t n;
   if (isw<0 || isw>=sparam_inter_nsweeps) return 0;
   p=strstr(sparam_inter_sweep_label[isw]," inter");
   if (p) {
      n=(size_t)(p-sparam_inter_sweep_label[isw]);
      if (n>=sizeof(b)) n=sizeof(b)-1;
      memcpy(b,sparam_inter_sweep_label[isw],n); b[n]=0;
   } else snprintf(b,sizeof(b),"%s",sparam_inter_sweep_label[isw]);
   for (sw=0; sw<sparam_nsweeps; sw++) {
      sparam_base_label(sw,bk,sizeof(bk));
      if (!strcmp(b,bk)) return sparam_base_slot(sw);
   }
   return isw;
}

static int sparam_enabled_trace_count(void)
{
   int i,j,n=0;
   for (i=0;i<sparam_nports;i++)
      for (j=0;j<sparam_nports;j++)
         if (sparam_trace_enabled[i][j]) n++;
   return n;
}

static int sparam_enabled_diag_trace_count(void)
{
   int i,n=0;
   for (i=0;i<sparam_nports;i++)
      if (sparam_trace_enabled[i][i]) n++;
   return n;
}

static int sparam_logical_curve_count(void)
{
   int n=sparam_enabled_trace_count();
   if (n<=0) n=1;
   if (sparam_nsweeps>1) n*=sparam_nsweeps;
   return n;
}

static int sparam_smith_logical_curve_count(void)
{
   int n=sparam_enabled_diag_trace_count();
   if (n<=0) n=1;
   if (sparam_nsweeps>1) n*=sparam_nsweeps;
   return n;
}

static GdkColor *sparam_curve_color_by_slot(int slot)
{
   if (sparam_logical_curve_count() <= 1) return &c_gain;
   return curve_color_by_slot(slot);
}

static GdkColor *sparam_smith_curve_color_by_slot(int slot)
{
   if (sparam_smith_logical_curve_count() <= 1) return &c_gain;
   return curve_color_by_slot(slot);
}

static void sparam_set_line_style_for_sw(int sw)
{
   if (sparam_label_is_inter(sw))
      SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
   else
      SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
}


static void draw_sparam_marker_readout(int xtext,int ytop,int rec,int want_phase)
{
   int i,j,sw,shown=0;
   int fh = freqplot_geom_fontheight();
   char buf[200];
   if (rec<0 || rec>=sparam_nfreq) return;

   set_plot_text_color();
   snprintf(buf,sizeof(buf),"f %.6g MHz",sparam_freq[rec]);
   X2_DrawStringSmall(xtext,ytop+1.2*fh,buf,0,0.0);

   if (sparam_nsweeps>1) {
      for (sw=0; sw<sparam_nsweeps && shown<SPARAM_MARKER_READOUT_MAX; sw++) {
         for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
            int yline=(int)(ytop+(2.85+shown*1.15)*fh);
            snprintf(buf,sizeof(buf),"%s  S%d%d %.5g %s",sparam_sweep_label[sw],i+1,j+1,
                     want_phase ? sparam_phase_val_sw(sw,rec,i,j) : sparam_mag_db_val_sw(sw,rec,i,j),
                     want_phase ? "deg" : "dB");
            SetForeground(sparam_curve_color_by_slot(sparam_base_slot(sw)));
            if (sparam_label_is_inter(sw)) SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
            DrawLine(xtext,yline,xtext+2*fh,yline);
            SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
            set_plot_text_color();
            X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
            shown++;
            if (shown>=SPARAM_MARKER_READOUT_MAX) break;
         }
      }
      return;
   }

   for (i=0;i<sparam_nports && shown<SPARAM_MARKER_READOUT_MAX;i++) for (j=0;j<sparam_nports && shown<SPARAM_MARKER_READOUT_MAX;j++) if (sparam_trace_enabled[i][j]) {
      int yline = (int)(ytop+(2.85+shown*1.15)*fh);
      int slot = i*sparam_nports+j;
      if (want_phase) snprintf(buf,sizeof(buf),"S%d%d %.5g deg",i+1,j+1,sparam_phase_val(rec,i,j));
      else snprintf(buf,sizeof(buf),"S%d%d %.5g dB",i+1,j+1,sparam_mag_db_val(rec,i,j));
      SetForeground(sparam_curve_color_by_slot(slot));
      DrawLine(xtext,yline,xtext+2*fontheight,yline);
      set_plot_text_color();
      X2_DrawStringSmall(xtext+2.6*fontheight,yline,buf,0,0.5);
      shown++;
   }
}

static void draw_sparam_marker_readout_swap(int xtext,int ytop,int rec,int sw,int want_phase)
{
   int i,j,shown=0;
   int fh = freqplot_geom_fontheight();
   char buf[220];
   if (rec<0 || rec>=sparam_nfreq || sw<0 || sw>=sparam_nsweeps) return;

   set_plot_text_color();
   snprintf(buf,sizeof(buf),"f %.6g MHz   %s %.6g",sparam_freq[rec],
            sparam_sweep_var[0]?sparam_sweep_var:"var",sparam_sweep_value[sw]);
   X2_DrawStringSmall(xtext,ytop+1.2*fh,buf,0,0.0);

   for (i=0;i<sparam_nports && shown<SPARAM_MARKER_READOUT_MAX;i++) for (j=0;j<sparam_nports && shown<SPARAM_MARKER_READOUT_MAX;j++) if (sparam_trace_enabled[i][j]) {
      int yline=(int)(ytop+(2.85+shown*1.15)*fh);
      int slot=i*sparam_nports+j;
      snprintf(buf,sizeof(buf),"S%d%d %.5g %s",i+1,j+1,
               want_phase ? sparam_phase_val_sw(sw,rec,i,j) : sparam_mag_db_val_sw(sw,rec,i,j),
               want_phase ? "deg" : "dB");
      SetForeground(sparam_curve_color_by_slot(slot));
      DrawLine(xtext,yline,xtext+2*fontheight,yline);
      set_plot_text_color();
      X2_DrawStringSmall(xtext+2.6*fontheight,yline,buf,0,0.5);
      shown++;
   }
}


static void draw_sparam_plot(int want_phase,double ybotf,double ytopf)
{
   int ybot,ytop,ntx,nty,i,j,r;
   int fh = freqplot_geom_fontheight();
   double minf2,maxf2,minv,maxv;
   int mark=-1;
   int swapmode;
   ybot = ybotf*win2sizey - 2*fh;
   ytop = ytopf*win2sizey + fh;
   xleft = sim_xy_xleft(fh);
   xright = sim_xy_xright(fh);
   if (xright < xleft + 20*fh) xright = sim_xy_xright(fh);
   if (win2sizex < 80 || win2sizey < 80) return;
   if (xright <= xleft + 4 || ybot <= ytop + 4) return;
   if (!sparam_loaded || sparam_nfreq<=0) return;
   if (!sparam_any_enabled()) sparam_trace_enabled[0][0]=1;

   swapmode = freqplot_swap_var && sparam_nsweeps>1;
   if (sparam_marker_rec<0 || sparam_marker_rec>=sparam_nfreq) sparam_marker_rec=0;
   if (sparam_marker_sw<0 || sparam_marker_sw>=sparam_nsweeps) sparam_marker_sw=0;
   if (freqplot_swap_freq>=0) sparam_marker_rec=nearest_sparam_index(freqplot_swap_freq);

   if (swapmode) {
      int sw;
      minf2=sparam_sweep_value[0]; maxf2=sparam_sweep_value[0];
      minv=DBL_MAX; maxv=-DBL_MAX;
      for (sw=0; sw<sparam_nsweeps; sw++) {
         if (sparam_sweep_value[sw]<minf2) minf2=sparam_sweep_value[sw];
         if (sparam_sweep_value[sw]>maxf2) maxf2=sparam_sweep_value[sw];
         for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
            double v=want_phase ? sparam_phase_val_sw(sw,sparam_marker_rec,i,j) : sparam_mag_db_val_sw(sw,sparam_marker_rec,i,j);
            if (v<minv) minv=v;
            if (v>maxv) maxv=v;
         }
      }
      if (sparam_use_inter && sparam_inter_nsweeps>0) {
         int ir=nearest_sparam_inter_index(sparam_freq[sparam_marker_rec]);
         for (sw=0; sw<sparam_inter_nsweeps; sw++) {
            if (sparam_inter_sweep_value[sw]<minf2) minf2=sparam_inter_sweep_value[sw];
            if (sparam_inter_sweep_value[sw]>maxf2) maxf2=sparam_inter_sweep_value[sw];
            for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
               double v=want_phase ? sparam_inter_phase_val_sw(sw,ir,i,j) : sparam_inter_mag_db_val_sw(sw,ir,i,j);
               if (v<minv) minv=v;
               if (v>maxv) maxv=v;
            }
         }
      }
      if (minv>maxv) { minv=-1; maxv=1; }
   } else {
      minf2=sparam_freq[0]; maxf2=sparam_freq[sparam_nfreq-1];
      minv=DBL_MAX; maxv=-DBL_MAX;
      sparam_range(want_phase,&minv,&maxv);
   }

   ntx=(xright-xleft)/fh/3; if (ntx<2) ntx=2;
   nty=sim_xy_yticks(ybot,ytop,fh);
   minf=minf2; maxf=maxf2; fixrange1(&minf,&maxf,&ntx);
   fixrange1(&minv,&maxv,&nty);
#define ssx(f) (((f)-minf)/(maxf-minf)*(xright-xleft)+xleft)
#define ssy(v) (((v)-minv)/(maxv-minv)*(ytop-ybot)+ybot)
   freqplot_xleft=xleft; freqplot_xright=xright; freqplot_minx=minf; freqplot_maxx=maxf;
   SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
   for (i=0;i<=ntx;i++) {
      double f=minf+(maxf-minf)*(double)i/ntx;
      int x=ssx(f); char sb[32];
      if (i>0 && i<ntx) { SetForeground(&c_scale); DrawLine(x,ybot,x,ytop); }
      set_xy_axis_color(); snprintf(sb,sizeof(sb),"%g",f); X2_DrawString(x,ybot+1,sb,0.5,1);
      if (i==ntx) DrawString(xright+3*fh,ybot+1,swapmode?(sparam_sweep_var[0]?sparam_sweep_var:"var"):"MHz",0,1);
   }
   for (i=0;i<=nty;i++) {
      double v=minv+(maxv-minv)*(double)i/nty;
      int y=ssy(v); char sb[32];
      if (i>0 && i<nty) { SetForeground(&c_scale); DrawLine(xleft,y,xright,y); }
      set_xy_axis_color(); snprintf(sb,sizeof(sb),"%g",v); X2_DrawString(xleft,y,sb,1,0.5);
   }
   set_xy_axis_color();
   DrawLine(xleft,ybot,xright,ybot); DrawLine(xleft,ytop,xright,ytop);
   DrawLine(xleft,ybot,xleft,ytop); DrawLine(xright,ybot,xright,ytop);
   set_plot_text_color();
   X2_DrawStringSmall(xleft+fh,ytop-fh,want_phase?"S-parameter phase":"S-parameter magnitude",0,0);
   X2_DrawStringSmall(xleft+fh,ytop+0.2*fh,want_phase?"phase [deg]":"|Sij| [dB]",0,0);
   SetClipRectangle(xleft-2,ytop,xright+2,ybot);
   if (swapmode) {
      int sw,ipass;
      for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
         int slot=i*sparam_nports+j;
         for (ipass=0; ipass<=(sparam_use_inter?1:0); ipass++) {
            int lx=0,ly=0,have=0;
            if (ipass==0) {
               for (sw=0; sw<sparam_nsweeps; sw++) {
                  int x=ssx(sparam_sweep_value[sw]);
                  int y=ssy(want_phase ? sparam_phase_val_sw(sw,sparam_marker_rec,i,j) : sparam_mag_db_val_sw(sw,sparam_marker_rec,i,j));
                  SetForeground(sparam_curve_color_by_slot(slot));
                  SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
                  if (have) DrawLine(lx,ly,x,y);
                  DrawLine(x-2,y-2,x+2,y+2); DrawLine(x-2,y+2,x+2,y-2);
                  if (sw==sparam_marker_sw) draw_highlight_cross_marker(x,y,sparam_curve_color_by_slot(slot));
                  lx=x; ly=y; have=1;
               }
            } else {
               int ir=nearest_sparam_inter_index(sparam_freq[sparam_marker_rec]);
               for (sw=0; sw<sparam_inter_nsweeps; sw++) {
                  int x=ssx(sparam_inter_sweep_value[sw]);
                  int y=ssy(want_phase ? sparam_inter_phase_val_sw(sw,ir,i,j) : sparam_inter_mag_db_val_sw(sw,ir,i,j));
                  SetForeground(sparam_curve_color_by_slot(slot));
                  SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
                  if (have) DrawLine(lx,ly,x,y);
                  lx=x; ly=y; have=1;
               }
            }
         }
      }
   } else {
      int sw;
      for (sw=0; sw<sparam_nsweeps; sw++) for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
         int lx=0,ly=0,have=0,slot=(sparam_nsweeps>1)?sparam_base_slot(sw):(i*sparam_nports+j);
         SetForeground(sparam_curve_color_by_slot(slot));
         sparam_set_line_style_for_sw(sw);
         for (r=0;r<sparam_nfreq;r++) {
            int x=ssx(sparam_freq[r]);
            int y=ssy(want_phase ? sparam_phase_val_sw(sw,r,i,j) : sparam_mag_db_val_sw(sw,r,i,j));
            if (have) DrawLine(lx,ly,x,y);
            if (!sparam_label_is_inter(sw) && sparam_nfreq < win2sizex/4) {
               DrawLine(x-2,y-2,x+2,y+2); DrawLine(x-2,y+2,x+2,y-2);
            }
            lx=x; ly=y; have=1;
         }
         SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
      }
      if (sparam_use_inter && sparam_inter_nsweeps>0) {
         int isw;
         for (isw=0; isw<sparam_inter_nsweeps; isw++) for (i=0;i<sparam_nports;i++) for (j=0;j<sparam_nports;j++) if (sparam_trace_enabled[i][j]) {
            int lx=0,ly=0,have=0,slot=(sparam_nsweeps>1)?sparam_inter_base_slot(isw):(i*sparam_nports+j);
            SetForeground(sparam_curve_color_by_slot(slot));
            SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
            for (r=0;r<sparam_inter_nfreq;r++) {
               int x=ssx(sparam_inter_freq[r]);
               int y=ssy(want_phase ? sparam_inter_phase_val_sw(isw,r,i,j) : sparam_inter_mag_db_val_sw(isw,r,i,j));
               if (have) DrawLine(lx,ly,x,y);
               lx=x; ly=y; have=1;
            }
            SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
         }
      }
   }
   SetClipRectangle(0,0,win2sizex,win2sizey);

   /* S-parameter markers must be independent from NEC .out rp_index.  When
      .out data has been deleted or is stale, using neco[rp_index].f here
      pins the S-parameter marker to the old .out frequency. */
   mark = sparam_marker_rec;
   if (mark<0) mark=0;
   if (mark>=sparam_nfreq) mark=sparam_nfreq-1;
   sparam_marker_rec=mark;
   if (swapmode) {
      int xc=ssx(sparam_sweep_value[sparam_marker_sw]);
      int xtext = xright + 2*fh;
      SetForeground(&c_back); DrawLine(xc,ytop,xc,ybot);
      if (xtext > win2sizex - sparam_xy_readout_reserve(fh) + fh) xtext = win2sizex - sparam_xy_readout_reserve(fh) + fh;
      if (xtext < xright + fh) xtext = xright + fh;
      draw_sparam_marker_readout_swap(xtext,ytop,mark,sparam_marker_sw,want_phase);
   } else if (mark>=0) {
      int xc=ssx(sparam_freq[mark]);
      int xtext = xright + 2*fh;
      SetForeground(&c_back); DrawLine(xc,ytop,xc,ybot);
      if (xtext > win2sizex - sparam_xy_readout_reserve(fh) + fh) xtext = win2sizex - sparam_xy_readout_reserve(fh) + fh;
      if (xtext < xright + fh) xtext = xright + fh;
      draw_sparam_marker_readout(xtext,ytop,mark,want_phase);
   }
#undef ssx
#undef ssy
}

static double smith_re(double r,double x)
{
   double a=r+1.0, den=a*a+x*x;
   return ((r*r+x*x)-1.0)/den;
}

static double smith_im(double r,double x)
{
   double a=r+1.0, den=a*a+x*x;
   return (2.0*x)/den;
}

static void draw_smith_grid_line(double cx,double cy,double rad,double rconst,double xconst,int is_r)
{
   int k,have=0,lx=0,ly=0;
   for (k=0;k<=360;k++) {
      double t;
      double r,x,gx,gy;
      int px,py;
      if (is_r) {
         t=-10.0 + 20.0*(double)k/360.0;
         r=rconst; x=t;
      } else {
         t=0.0 + 10.0*(double)k/360.0;
         r=t; x=xconst;
      }
      gx=smith_re(r,x); gy=smith_im(r,x);
      if (gx*gx+gy*gy>1.0001) { have=0; continue; }
      px=smith_px(gx,cx,rad); py=smith_py(gy,cy,rad);
      if (have) DrawLine(lx,ly,px,py);
      lx=px; ly=py; have=1;
   }
}

static void draw_sparam_smith_marker_symbol(int x,int y,GdkColor *color)
{
   if (color) SetForeground(color);
   /* Asterisk marker: easy to distinguish from the ordinary x/square sample markers. */
   DrawLine(x-6,y,x+6,y);
   DrawLine(x,y-6,x,y+6);
   DrawLine(x-5,y-5,x+5,y+5);
   DrawLine(x-5,y+5,x+5,y-5);
}

static void draw_sparam_smith(double ybotf,double ytopf)
{
   double ybot,ytop,cx,cy,rad;
   int i,r,k,mark=-1;
   int fh = freqplot_geom_fontheight();
   static const double rgrid[]={0.2,0.5,1.0,2.0,5.0};
   static const double xgrid[]={0.2,0.5,1.0,2.0,5.0};
   if (!sparam_loaded || sparam_nfreq<=0) return;
   ybot = ybotf*win2sizey - fh;
   ytop = ytopf*win2sizey + fh;
   /* v2.22: align the S-parameter Smith chart horizontally with the
      NEC .out Smith chart. */
   xleft=2*fh; xright=win2sizex-nec_smith_readout_reserve(fh);
   if (xright < xleft + 12*fh) xright = win2sizex-4*fh;
   if (win2sizex < 80 || win2sizey < 80) return;
   if (xright <= xleft + 4 || ybot <= ytop + 4) return;
   cx=(xleft+xright)/2.0; cy=(ybot+ytop)/2.0 + 0.15*fh; rad=(ybot-ytop)*0.47;
   if (rad>(xright-xleft)*0.47) rad=(xright-xleft)*0.47;
   if (rad<5) return;

   set_plot_text_color();
   X2_DrawStringSmall(cx,ytop-fh,"Sii Smith chart",0.5,0.0);

   SetForeground(&c_axis);
   { int px=0,py=0; for (k=0;k<=360;k++) { double a=2*M_PI*k/360.0; int x=cx+rad*cos(a)+0.5; int y=cy-rad*sin(a)+0.5; if (k) DrawLine(px,py,x,y); px=x; py=y; } }
   SetForeground(&c_scale); DrawLine((int)(cx-rad),(int)cy,(int)(cx+rad),(int)cy);
   for (k=0;k<(int)(sizeof(rgrid)/sizeof(rgrid[0]));k++) {
      char buf[32];
      double gx,gy;
      draw_smith_grid_line(cx,cy,rad,rgrid[k],0,1);
      smith_gamma(rgrid[k],0,&gx,&gy);
      SetForeground(&c_axis);
      snprintf(buf,sizeof(buf),"%g",rgrid[k]);
      X2_DrawStringSmall(smith_px(gx,cx,rad), smith_py(0,cy,rad), buf, 0.5, 0.0);
      SetForeground(&c_scale);
   }
   for (k=0;k<(int)(sizeof(xgrid)/sizeof(xgrid[0]));k++) {
      char buf[32];
      double gx,gy;
      draw_smith_grid_line(cx,cy,rad,0,xgrid[k],0);
      draw_smith_grid_line(cx,cy,rad,0,-xgrid[k],0);
      smith_gamma(0,xgrid[k],&gx,&gy);
      SetForeground(&c_axis);
      snprintf(buf,sizeof(buf),"j%g",xgrid[k]);
      smith_draw_label(gx, gy, cx, cy, rad, buf, (xgrid[k] < 1.0) ? 0.11 : 0.055);
      snprintf(buf,sizeof(buf),"-j%g",xgrid[k]);
      smith_draw_label(gx, -gy, cx, cy, rad, buf, (xgrid[k] < 1.0) ? 0.11 : 0.055);
      SetForeground(&c_scale);
   }

   SetClipRectangle((int)(cx-rad-2),(int)(cy-rad-2),(int)(cx+rad+2),(int)(cy+rad+2));
   {
      int sw;
      for (sw=0; sw<sparam_nsweeps; sw++) for (i=0;i<sparam_nports;i++) if (sparam_trace_enabled[i][i]) {
         int lx=0,ly=0,have=0,slot=(sparam_nsweeps>1)?sparam_base_slot(sw):(i*sparam_nports+i);
         SetForeground(sparam_smith_curve_color_by_slot(slot));
         sparam_set_line_style_for_sw(sw);
         for (r=0;r<sparam_nfreq;r++) {
            double gx, gy;
            int x,y;
            sparam_display_s(0,sw,r,i,i,&gx,&gy);
            if (gx*gx+gy*gy>1.00001) { have=0; continue; }
            x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
            if (have) DrawLine(lx,ly,x,y);
            if (!sparam_label_is_inter(sw) && sparam_nfreq < win2sizex/4) {
               DrawLine(x-2,y-2,x+2,y+2); DrawLine(x-2,y+2,x+2,y-2);
            }
            lx=x; ly=y; have=1;
         }
         SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
      }
      if (sparam_use_inter && sparam_inter_nsweeps>0) {
         int isw;
         for (isw=0; isw<sparam_inter_nsweeps; isw++) for (i=0;i<sparam_nports;i++) if (sparam_trace_enabled[i][i]) {
            int lx=0,ly=0,have=0,slot=(sparam_nsweeps>1)?sparam_inter_base_slot(isw):(i*sparam_nports+i);
            SetForeground(sparam_smith_curve_color_by_slot(slot));
            SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
            for (r=0;r<sparam_inter_nfreq;r++) {
               double gx, gy;
               int x,y;
               sparam_display_s(1,isw,r,i,i,&gx,&gy);
               if (gx*gx+gy*gy>1.00001) { have=0; continue; }
               x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
               if (have) DrawLine(lx,ly,x,y);
               lx=x; ly=y; have=1;
            }
            SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
         }
      }
   }
   SetClipRectangle(0,0,win2sizex,win2sizey);

   /* Current marker on Smith chart.  Draw only for the normal curves; the
      interpolated overlays remain marker-less. */
   mark=sparam_marker_rec;
   if (mark<0) mark=0;
   if (mark>=sparam_nfreq) mark=sparam_nfreq-1;
   if (mark>=0) {
      int swm;
      for (swm=0; swm<sparam_nsweeps; swm++) for (i=0;i<sparam_nports;i++) if (sparam_trace_enabled[i][i]) {
         double gx,gy;
         int x,y,slot;
         sparam_display_s(0,swm,mark,i,i,&gx,&gy);
         if (gx*gx+gy*gy>1.00001) continue;
         x=smith_px(gx,cx,rad); y=smith_py(gy,cy,rad);
         slot=(sparam_nsweeps>1)?sparam_base_slot(swm):(i*sparam_nports+i);
         draw_sparam_smith_marker_symbol(x,y,sparam_smith_curve_color_by_slot(slot));
      }
   }

   mark=sparam_marker_rec;
   if (mark<0) mark=0;
   if (mark>=sparam_nfreq) mark=sparam_nfreq-1;
   if (mark>=0) {
      int shown=0,sw;
      int xtext = (int)(cx + rad + 2*fh);
      char buf[240];
      if (xtext < 2*fh) xtext = 2*fh;
      if (xtext > win2sizex - nec_smith_readout_reserve(fh) + fh) xtext = win2sizex - nec_smith_readout_reserve(fh) + fh;
      set_plot_text_color();
      snprintf(buf,sizeof(buf),"f %.6g MHz",sparam_freq[mark]);
      X2_DrawStringSmall(xtext,ytop+1.2*fh,buf,0,0);
      for (sw=0; sw<sparam_nsweeps && shown<SPARAM_MARKER_READOUT_MAX; sw++) for (i=0;i<sparam_nports && shown<SPARAM_MARKER_READOUT_MAX;i++) if (sparam_trace_enabled[i][i]) {
         double zr,zi;
         int yline;
         sparam_display_z(0,sw,mark,i,i,&zr,&zi);
         yline = (int)(ytop+(2.85+shown*1.25)*fh);
         SetForeground(sparam_smith_curve_color_by_slot((sparam_nsweeps>1)?sparam_base_slot(sw):(i*sparam_nports+i)));
         if (sparam_label_is_inter(sw)) SetLineAttributes(0,GDK_LINE_ON_OFF_DASH,GDK_CAP_ROUND,GDK_JOIN_ROUND);
         DrawLine(xtext,yline,xtext+2*fh,yline);
         SetLineAttributes(0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
         set_plot_text_color();
         if (sparam_nsweeps>1) snprintf(buf,sizeof(buf),"%s  S%d%d R=%.5g X=%.5g",sparam_sweep_label[sw],i+1,i+1,zr,zi);
         else snprintf(buf,sizeof(buf),"S%d%d R=%.5g  X=%.5g",i+1,i+1,zr,zi);
         X2_DrawStringSmall(xtext+2.6*fh,yline,buf,0,0.5);
         shown++;
      }
   }
}

static void draw_sim_no_data(const char *msg)
{
   ClearWindow();
   SetForeground(&c_axis);
   DrawString(win2sizex/2,win2sizey/2,(char *)msg,0.5,0.5);
   out->Complete();
}

static int have_nec_out_data(void)
{
   return numneco>0;
}

enum nec_xy_plot_id {
   NEC_XY_VGAIN=1,
   NEC_XY_MAXGAIN,
   NEC_XY_REALGAIN,
   NEC_XY_FB,
   NEC_XY_SWR,
   NEC_XY_Z,
   NEC_XY_Z2,
   NEC_XY_DIR
};

static int nec_xy_plot_count(void)
{
   return plot2_swr + plot2_z + plot2_z2 + plot2_maxgain +
          plot2_realgain + plot2_fb + plot2_dir + plot2_vgain;
}

static int nec_xy_plot_ids(int ids[8])
{
   int n=0;
   /* Keep the vertical order tied to the Sim Results toolbar order.  In
      particular, GAIN/MaxGAIN must stay above SWR when Smith + two X-Y
      plots are shown, matching the well-spaced .out layout. */
   if (plot2_vgain)   ids[n++]=NEC_XY_VGAIN;
   if (plot2_maxgain) ids[n++]=NEC_XY_MAXGAIN;
   if (plot2_realgain) ids[n++]=NEC_XY_REALGAIN;
   if (plot2_fb)      ids[n++]=NEC_XY_FB;
   if (plot2_swr)     ids[n++]=NEC_XY_SWR;
   if (plot2_z)       ids[n++]=NEC_XY_Z;
   if (plot2_z2)      ids[n++]=NEC_XY_Z2;
   if (plot2_dir)     ids[n++]=NEC_XY_DIR;
   return n;
}

static void draw_nec_xy_plot_id(int id,double ybot,double ytop,int onlyvgain)
{
   switch (id) {
   case NEC_XY_Z2:
      if (!onlyvgain) freqplot(neco_zphi,neco_zabs,-1,-1,"phi(Z) [deg]","[ohm] |Z|","impedance",&c_exci,&c_load,ybot,ytop);
      break;
   case NEC_XY_Z:
      if (!onlyvgain) freqplot(neco_zr,neco_zi,-1,-1,"real [ohm]","[ohm] imag","impedance",&c_exci,&c_load,ybot,ytop);
      break;
   case NEC_XY_SWR:
      if (!onlyvgain) freqplot(neco_swr,-1,-1,-1,"SWR",NULL,NULL,&c_wire,NULL,ybot,ytop);
      break;
   case NEC_XY_DIR:
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour) freqplot(neco_phi,neco_theta,-1,-1,"phi [deg]","[deg] theta","direction of maximum gain",&c_exci,&c_load,ybot,ytop);
         else freqplot(Neco_polphi+Neco_gsize*polarization,
                       Neco_poltheta+Neco_gsize*polarization,
                       neco_phi,neco_theta,"phi","theta","direction of maximum gain",&c_exci,&c_load,ybot,ytop);
      }
      break;
   case NEC_XY_MAXGAIN:
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour) freqplot(neco_maxgain,-1,-1,-1,"gain [dB]",NULL,"in direction of maximum gain",&c_gain,NULL,ybot,ytop);
         else freqplot(Neco_polgain+Neco_gsize*polarization,
                       neco_maxgain,
                       -1,
                       -1,
                       "gain","total","in direction of maximum gain",&c_gain,&c_surf,ybot,ytop);
      }
      break;
   case NEC_XY_REALGAIN:
      if (!onlyvgain) freqplot(neco_realized_maxgain,-1,-1,-1,
                               "realized gain [dB]",NULL,
                               "estimated max realized gain to Z0",&c_gain,NULL,ybot,ytop);
      break;
   case NEC_XY_VGAIN:
      if (onlyvgain) ClearRectangle(0,ytop*win2sizey,win2sizex,ybot*win2sizey);
      if (polarization==POLnone || polarization==POLcolour) freqplot(neco_vgain,-1,-1,-1,"gain [dB]",NULL,"in direction toward viewer",&c_gain,NULL,ybot,ytop);
      else freqplot(neco_vgain2,-1,neco_vgain,-1,"gain [dB]",NULL,"in direction toward viewer",&c_gain,NULL,ybot,ytop);
      break;
   case NEC_XY_FB:
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour)
            freqplot(neco_fb,-1,-1,-1,"max F/B [dB]",NULL,"front/back ratio",&c_gain,NULL,ybot,ytop);
         else
            freqplot(Neco_polfb1+Neco_gsize*polarization,
                     -1,
                     -1,
                     -1,
                     "pol F/B [dB]",NULL,"front/back ratio",&c_gain,NULL,ybot,ytop);
      }
      break;
   }
}

static int nec_standard_3panel_active(void)
{
   /* v2.22: Any NEC .out view with Smith + exactly two X-Y plots uses the
      same fixed 3-panel geometry.  Previously only MaxGAIN+SWR used it;
      selecting GAIN+SWR or other two-plot combinations resized the Smith
      chart and compressed the X-Y plots. */
   return plot2_smith && nec_xy_plot_count()==2;
}

static void draw_nec_standard_3panel(int onlyvgain)
{
   int ids[8], n;
   n = nec_xy_plot_ids(ids);
   if (!onlyvgain) {
      ClearWindow();
      draw_smithchart(SIM3_SMITH_BOT,SIM3_SMITH_TOP);
      if (n>0) draw_nec_xy_plot_id(ids[0],SIM3_XY1_BOT,SIM3_XY1_TOP,onlyvgain);
      if (n>1) draw_nec_xy_plot_id(ids[1],SIM3_XY2_BOT,SIM3_XY2_TOP,onlyvgain);
   } else {
      int i;
      for (i=0;i<n;i++) if (ids[i]==NEC_XY_VGAIN)
         draw_nec_xy_plot_id(ids[i], i==0?SIM3_XY1_BOT:SIM3_XY2_BOT, i==0?SIM3_XY1_TOP:SIM3_XY2_TOP, onlyvgain);
   }
   out->Complete();
}

static int nec_standard_2panel_active(void)
{
   return !plot2_smith && nec_xy_plot_count()==2;
}

static void draw_nec_standard_2panel(int onlyvgain)
{
   int ids[8], n;
   n = nec_xy_plot_ids(ids);
   if (!onlyvgain) {
      ClearWindow();
      if (n>0) draw_nec_xy_plot_id(ids[0],SIM2_XY1_BOT,SIM2_XY1_TOP,onlyvgain);
      if (n>1) draw_nec_xy_plot_id(ids[1],SIM2_XY2_BOT,SIM2_XY2_TOP,onlyvgain);
   } else {
      int i;
      for (i=0;i<n;i++) if (ids[i]==NEC_XY_VGAIN)
         draw_nec_xy_plot_id(ids[i], i==0?SIM2_XY1_BOT:SIM2_XY2_BOT, i==0?SIM2_XY1_TOP:SIM2_XY2_TOP, onlyvgain);
   }
   out->Complete();
}

static void draw_sparam_all(void)
{
   int have_reflection;
   ClearWindow();
   if (!sparam_load_for_current_design()) {
      SetForeground(&c_axis);
      DrawString(win2sizex/2,win2sizey/2,"No S-parameter data found",0.5,0.5);
      out->Complete();
      return;
   }
   if (!sparam_any_enabled()) sparam_trace_enabled[0][0]=1;

   have_reflection = (sparam_enabled_diag_trace_count() > 0);

   /* S-parameter tab contextual Smith layout:
      - If at least one reflection parameter Sii is selected, show the Smith
        chart and plot only the selected Sii traces on it.  Mag/phase still
        include all selected S-parameters.
      - If all selected traces are transmission/coupling Sij (i!=j), do not
        reserve a Smith area; enlarge the magnitude/phase X-Y plots. */
   if (have_reflection) {
      draw_sparam_smith(SIM3_SMITH_BOT,SIM3_SMITH_TOP);
      draw_sparam_plot(1,SIM3_XY1_BOT,SIM3_XY1_TOP);
      draw_sparam_plot(0,SIM3_XY2_BOT,SIM3_XY2_TOP);
   } else {
      draw_sparam_plot(1,SIM2_XY1_BOT,SIM2_XY1_TOP);
      draw_sparam_plot(0,SIM2_XY2_BOT,SIM2_XY2_TOP);
   }
   out->Complete();
}


typedef struct {
   double x;
   double y;
} NF1DPoint;

static int nf1d_point_compare(const void *a,const void *b)
{
   const NF1DPoint *pa=(const NF1DPoint*)a;
   const NF1DPoint *pb=(const NF1DPoint*)b;
   return (pa->x>pb->x) - (pa->x<pb->x);
}

static double nf1d_total_mag(const float *re,const float *im)
{
   int i;
   double s=0.0;
   for (i=0;i<3;i++) s += (double)re[i]*(double)re[i] + (double)im[i]*(double)im[i];
   return sqrt(s);
}

static double nf1d_unit_dot(Point *a,Point *b)
{
   double ra=sqrt(a->x*a->x+a->y*a->y+a->z*a->z);
   double rb=sqrt(b->x*b->x+b->y*b->y+b->z*b->z);
   double d;
   if (ra<=0.0 || rb<=0.0) return 1.0;
   d=(a->x*b->x+a->y*b->y+a->z*b->z)/(ra*rb);
   if (d>1.0) d=1.0;
   if (d<-1.0) d=-1.0;
   return d;
}

static int nf1d_collect(NECoutput *ne,int want_h,NF1DPoint **outp,int *axis_type)
{
   Nearfield *nf;
   NF1DPoint *pts=NULL;
   int n=0,cap=0,first=1;
   double rmin=0,rmax=0,thmin=0,thmax=0,phmin=0,phmax=0;
   double rtol, thspan, phspan, rspan;
   int ax=0,use_ordered_arc=0;

   if (outp) *outp=NULL;
   if (axis_type) *axis_type=0;
   if (!ne || !ne->nf) return 0;

   for (nf=ne->nf; nf; nf=nf->next) {
      if (nf->coord!=1) continue;
      if (want_h) {
         if (!nf->hvalid) continue;
      } else {
         if (!nf->evalid) continue;
      }
      if (first) {
         rmin=rmax=nf->sph[0];
         thmin=thmax=nf->sph[1];
         phmin=phmax=nf->sph[2];
         first=0;
      } else {
         if (nf->sph[0]<rmin) rmin=nf->sph[0];
         if (nf->sph[0]>rmax) rmax=nf->sph[0];
         if (nf->sph[1]<thmin) thmin=nf->sph[1];
         if (nf->sph[1]>thmax) thmax=nf->sph[1];
         if (nf->sph[2]<phmin) phmin=nf->sph[2];
         if (nf->sph[2]>phmax) phmax=nf->sph[2];
      }
   }
   if (first) return 0;

   rspan=fabs(rmax-rmin);
   thspan=fabs(thmax-thmin);
   phspan=fabs(phmax-phmin);
   rtol=fmax(1.0e-6, fmax(fabs(rmin),fabs(rmax))*1.0e-4);

   /* True spherical angular 1-D cuts are one shell.  For theta/elevation cuts
      that pass through a pole, Cartesian reconstruction makes phi jump by 180
      degrees although the NEC data are still a single 1-D theta/elevation cut.
      Accept that case by plotting cumulative great-circle angle in sample order. */
   if (rspan>rtol) return 0;
   if (thspan>1.0e-6 && phspan<=1.0e-6) ax=1;       /* theta */
   else if (phspan>1.0e-6 && thspan<=1.0e-6) ax=2;  /* phi */
   else if (thspan>1.0e-6 && phspan>1.0e-6) { ax=1; use_ordered_arc=1; }
   else return 0;

   {
      Point prevp={0.0,0.0,0.0};
      double arcdeg=0.0;
      int haveprev=0;
      for (nf=ne->nf; nf; nf=nf->next) {
         double mag,xval;
         if (nf->coord!=1) continue;
         if (fabs(nf->sph[0]-0.5*(rmin+rmax))>rtol) continue;
         if (want_h) {
            if (!nf->hvalid) continue;
            mag=nf1d_total_mag(nf->hre,nf->him);
         } else {
            if (!nf->evalid) continue;
            mag=nf1d_total_mag(nf->ere,nf->eim);
         }
         if (n>=cap) {
            int ncap=cap?2*cap:128;
            NF1DPoint *np=(NF1DPoint*)realloc(pts,(size_t)ncap*sizeof(NF1DPoint));
            if (!np) { free(pts); return 0; }
            pts=np; cap=ncap;
         }
         if (use_ordered_arc) {
            if (haveprev) arcdeg += acos(nf1d_unit_dot(&prevp,&nf->p))*180.0/M_PI;
            xval=arcdeg;
            prevp=nf->p;
            haveprev=1;
         } else {
            xval = (ax==1) ? nf->sph[1] : nf->sph[2];
         }
         pts[n].x=xval;
         pts[n].y=mag;
         n++;
      }
   }
   if (n<2) { free(pts); return 0; }
   if (!use_ordered_arc) qsort(pts,n,sizeof(NF1DPoint),nf1d_point_compare);
   if (outp) *outp=pts; else free(pts);
   if (axis_type) *axis_type=ax;
   return n;
}

int nf1d_available_any(void)
{
   int i,ax;
   for (i=0;i<numneco;i++) {
      if (nf1d_collect(neco+i,0,NULL,&ax)>=2) return 1;
      if (nf1d_collect(neco+i,1,NULL,&ax)>=2) return 1;
   }
   return 0;
}

static NECoutput *nf1d_current_ne(void)
{
   NECoutput *ne=NULL;
   int k;
   if (rp_index>=0 && rp_index<numneco) ne=neco+rp_index;
   if (!ne || !ne->nf) {
      for (k=0;k<numneco;k++) if (neco[k].nf) { ne=neco+k; break; }
   }
   return ne;
}

static int nf1d_current_ne_index(void)
{
   int k;
   if (rp_index>=0 && rp_index<numneco && neco[rp_index].nf) return rp_index;
   for (k=0;k<numneco;k++) if (neco[k].nf) return k;
   return -1;
}

static double nf1d_plot_y_value(double y,double ymin_pos)
{
   if (!nf1d_log_scale) return y;
   if (y<=0.0) y=ymin_pos;
   if (y<=0.0) y=1.0e-30;
   return log10(y);
}

static void nf1d_format_value(char *buf,size_t n,double v)
{
   if (fabs(v)>=1000.0 || (fabs(v)>0.0 && fabs(v)<0.01)) snprintf(buf,n,"%.3e",v);
   else snprintf(buf,n,"%.4g",v);
}

static int nf1d_plot_geometry(NF1DPoint *pts,int n,int *axp,int *xleftp,int *xrightp,int *ytopp,int *ybotp,
                              double *xminp,double *xmaxp,double *yminp,double *ymaxp,double *ymin_posp)
{
   int i;
   int fh=freqplot_geom_fontheight();
   double xmin=0.0,xmax=0.0,ymin=0.0,ymax=0.0,ymin_pos=0.0;
   if (!pts || n<2) return 0;
   (void)axp;
   xmin=pts[0].x; xmax=pts[n-1].x;
   if (nf1d_log_scale) {
      int havepos=0;
      for (i=0;i<n;i++) if (pts[i].y>0.0) {
         if (!havepos) { ymin_pos=ymax=pts[i].y; havepos=1; }
         else { if (pts[i].y<ymin_pos) ymin_pos=pts[i].y; if (pts[i].y>ymax) ymax=pts[i].y; }
      }
      if (!havepos) { ymin_pos=1.0e-30; ymax=1.0; }
      ymin=log10(ymin_pos);
      ymax=log10(ymax);
      if (ymax<=ymin+1.0e-12) { ymin-=1.0; ymax+=1.0; }
      else { double pad=0.05*(ymax-ymin); ymin-=pad; ymax+=pad; }
   } else {
      ymin=0.0; ymax=pts[0].y;
      for (i=1;i<n;i++) if (pts[i].y>ymax) ymax=pts[i].y;
      if (ymax<=0.0) ymax=1.0;
      ymax*=1.05;
      ymin_pos=0.0;
   }
   if (xmax<=xmin) xmax=xmin+1.0;
   if (xleftp) *xleftp=10*fh;
   if (xrightp) *xrightp=win2sizex-5*fh;
   if (ytopp) *ytopp=4*fh;
   if (ybotp) *ybotp=win2sizey-4*fh;
   if (xminp) *xminp=xmin;
   if (xmaxp) *xmaxp=xmax;
   if (yminp) *yminp=ymin;
   if (ymaxp) *ymaxp=ymax;
   if (ymin_posp) *ymin_posp=ymin_pos;
   return 1;
}

void nf1d_marker_clear(void)
{
   nf1d_marker_active=0;
   nf1d_marker_rp_index=-1;
   nf1d_marker_field_mode=-1;
   nf1d_marker_index=-1;
}

int nf1d_select_marker_at_screen(double sx,double sy)
{
   NECoutput *ne;
   NF1DPoint *pts=NULL;
   int n,ax,i,neidx;
   int xleft,xright,ytop,ybot;
   double xmin,xmax,ymin,ymax,ymin_pos;
   double bestd2=1.0e99;
   int best=-1;

   neidx=nf1d_current_ne_index();
   if (neidx<0) return 0;
   ne=neco+neidx;
   n=nf1d_collect(ne,nf1d_field_mode,&pts,&ax);
   if (n<2) return 0;
   if (!nf1d_plot_geometry(pts,n,&ax,&xleft,&xright,&ytop,&ybot,&xmin,&xmax,&ymin,&ymax,&ymin_pos)) { free(pts); return 0; }

#define NF1D_SX_LOCAL(x) (xleft + (int)(((x)-xmin)/(xmax-xmin)*(xright-xleft)+0.5))
#define NF1D_SY_LOCAL(y) (ybot - (int)(((y)-ymin)/(ymax-ymin)*(ybot-ytop)+0.5))
   for (i=0;i<n;i++) {
      double py=nf1d_plot_y_value(pts[i].y,ymin_pos);
      double dx=NF1D_SX_LOCAL(pts[i].x)-sx;
      double dy=NF1D_SY_LOCAL(py)-sy;
      double d2=dx*dx+dy*dy;
      if (d2<bestd2) { bestd2=d2; best=i; }
   }
#undef NF1D_SX_LOCAL
#undef NF1D_SY_LOCAL
   free(pts);
   if (best<0 || bestd2>28.0*28.0) return 0;
   nf1d_marker_active=1;
   nf1d_marker_rp_index=neidx;
   nf1d_marker_field_mode=nf1d_field_mode;
   nf1d_marker_index=best;
   return 1;
}

static void draw_nf1d_plot(void)
{
   NECoutput *ne=NULL;
   NF1DPoint *pts=NULL;
   int n,ax,i;
   int fh=freqplot_geom_fontheight();
   int xleft,xright,ytop,ybot;
   double xmin,xmax,ymin,ymax,ymin_pos;
   char s[160];

   ne=nf1d_current_ne();
   n=nf1d_collect(ne,nf1d_field_mode,&pts,&ax);
   if (n<2) {
      ClearWindow();
      set_plot_text_color();
      X2_DrawString(win2sizex/2,win2sizey/2,"No spherical 1-D near-field data for selected NE/NH",0.5,0.5);
      return;
   }

   nf1d_plot_geometry(pts,n,&ax,&xleft,&xright,&ytop,&ybot,&xmin,&xmax,&ymin,&ymax,&ymin_pos);

#define NF1D_SX(x) (xleft + (int)(((x)-xmin)/(xmax-xmin)*(xright-xleft)+0.5))
#define NF1D_SY_RAW(y) (ybot - (int)(((y)-ymin)/(ymax-ymin)*(ybot-ytop)+0.5))
#define NF1D_SY(y) NF1D_SY_RAW(nf1d_plot_y_value((y),ymin_pos))

   ClearWindow();
   SetForeground(&c_scale);
   for (i=0;i<=10;i++) {
      int x=xleft + (xright-xleft)*i/10;
      int y=ybot - (ybot-ytop)*i/10;
      DrawLine(x,ybot,x,ytop);
      DrawLine(xleft,y,xright,y);
   }
   set_xy_axis_color();
   DrawLine(xleft,ybot,xright,ybot); DrawLine(xleft,ytop,xright,ytop);
   DrawLine(xleft,ybot,xleft,ytop); DrawLine(xright,ybot,xright,ytop);

   for (i=0;i<=5;i++) {
      double xv=xmin+(xmax-xmin)*i/5.0;
      double yplot=ymin+(ymax-ymin)*i/5.0;
      double yv=nf1d_log_scale ? pow(10.0,yplot) : yplot;
      snprintf(s,sizeof(s),"%.4g",xv); X2_DrawString(NF1D_SX(xv),ybot+2*fh,s,0.5,0.0);
      nf1d_format_value(s,sizeof(s),yv); X2_DrawString(xleft-fh,NF1D_SY_RAW(yplot),s,1.0,0.5);
   }

   SetForeground(nf1d_field_mode?&c_hfield:&c_efield);
   for (i=1;i<n;i++) DrawLine(NF1D_SX(pts[i-1].x),NF1D_SY(pts[i-1].y),NF1D_SX(pts[i].x),NF1D_SY(pts[i].y));
   for (i=0;i<n;i++) {
      int x=NF1D_SX(pts[i].x), y=NF1D_SY(pts[i].y);
      if (n<400) { DrawLine(x-2,y,x+2,y); DrawLine(x,y-2,x,y+2); }
   }

   if (nf1d_marker_active && nf1d_marker_field_mode==nf1d_field_mode &&
       nf1d_marker_rp_index==nf1d_current_ne_index() && nf1d_marker_index>=0 && nf1d_marker_index<n) {
      int mi=nf1d_marker_index;
      int mx=NF1D_SX(pts[mi].x), my=NF1D_SY(pts[mi].y);
      char val[64];
      SetForeground(&c_exci);
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      DrawLine(mx-8,my,mx+8,my);
      DrawLine(mx,my-8,mx,my+8);
      SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      nf1d_format_value(val,sizeof(val),pts[mi].y);
      snprintf(s,sizeof(s),"NF-1D marker: %s=%.4g deg   |%c|=%s %s", ax==1?"theta":"phi", pts[mi].x,
               nf1d_field_mode?'H':'E', val, nf1d_field_mode?"A/m":"V/m");
      X2_DrawString(12,win2sizey-2*fh,s,0.0,0.0);
   }

   set_plot_text_color();
   snprintf(s,sizeof(s),"NF-1D %s: |%c| vs %s%s   f = %.6g MHz", nf1d_field_mode?"NH":"NE", nf1d_field_mode?'H':'E', ax==1?"theta [deg]":"phi [deg]", nf1d_log_scale?"   log Y":"", ne?ne->f:0.0);
   X2_DrawString(win2sizex/2,fh,s,0.5,0.0);
   snprintf(s,sizeof(s),"|%c| [%s]%s", nf1d_field_mode?'H':'E', nf1d_field_mode?"A/m":"V/m", nf1d_log_scale?" log":"");
   X2_DrawString(2*fh,ytop,s,0.0,0.0);
   X2_DrawString((xleft+xright)/2,win2sizey-fh,ax==1?"theta [deg]":"phi [deg]",0.5,1.0);

#undef NF1D_SX
#undef NF1D_SY_RAW
#undef NF1D_SY
   free(pts);
   out->Complete();
}

void draw_all2(int onlyvgain)
{
   double n;
   if (win2sizex < 16 || win2sizey < 16) return;
   plot2_sparam = (sim_results_tab==1);
   if (!onlyvgain && sim_results_tab==1) { draw_sparam_all(); return; }
   if (!onlyvgain && sim_results_tab==0 && plot2_nf1d) { draw_nf1d_plot(); return; }
   if (!have_nec_out_data()) { draw_sim_no_data("No NEC .out data found"); return; }
   if (nec_standard_3panel_active()) { draw_nec_standard_3panel(onlyvgain); return; }
   if (nec_standard_2panel_active()) { draw_nec_standard_2panel(onlyvgain); return; }
   double size,step,y;

   n = plot2_swr+plot2_z+plot2_z2+plot2_maxgain+plot2_realgain+plot2_fb+plot2_dir+plot2_vgain + 1.5*plot2_smith;
   if (n<=0) n=1;
   size = 1.0/(n+((int)(plot2_swr+plot2_z+plot2_z2+plot2_maxgain+plot2_realgain+plot2_fb+plot2_dir+plot2_vgain+plot2_smith)-1)*0.05);
   step = 1.05*size;
   y = 1.0;

   if (!onlyvgain) ClearWindow();
   if (plot2_z2) {
      if (!onlyvgain) freqplot(neco_zphi,neco_zabs,-1,-1,"phi(Z) [deg]","[ohm] |Z|","impedance",&c_exci,&c_load,y,y-size);
      y-=step;
   }
   if (plot2_z) {
      if (!onlyvgain) freqplot(neco_zr,neco_zi,-1,-1,"real [ohm]","[ohm] imag","impedance",&c_exci,&c_load,y,y-size);
      y-=step;
   }
   if (plot2_swr) {
      if (!onlyvgain) freqplot(neco_swr,-1,-1,-1,"SWR",NULL,NULL,&c_wire,NULL,y,y-size);
      y-=step;
   }
   if (plot2_dir) {
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour) freqplot(neco_phi,neco_theta,-1,-1,"phi [deg]","[deg] theta","direction of maximum gain",&c_exci,&c_load,y,y-size);
         else freqplot(Neco_polphi+Neco_gsize*polarization,
                       Neco_poltheta+Neco_gsize*polarization,
                       neco_phi,neco_theta,"phi","theta","direction of maximum gain",&c_exci,&c_load,y,y-size);
      }
      y-=step;
   }
   if (plot2_maxgain) {
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour) freqplot(neco_maxgain,-1,-1,-1,"gain [dB]",NULL,"in direction of maximum gain",&c_gain,NULL,y,y-size);
         else freqplot(Neco_polgain+Neco_gsize*polarization,
                       neco_maxgain,
                       -1,
                       -1,
                       "gain","total","in direction of maximum gain",&c_gain,&c_surf,y,y-size);
      }
      y-=step;
   }
   if (plot2_realgain) {
      if (!onlyvgain) freqplot(neco_realized_maxgain,-1,-1,-1,
                               "realized gain [dB]",NULL,
                               "estimated max realized gain to Z0",&c_gain,NULL,y,y-size);
      y-=step;
   }
   if (plot2_vgain) {
      if (onlyvgain) ClearRectangle(0,(y-size)*win2sizey,win2sizex,y*win2sizey);
      if (polarization==POLnone || polarization==POLcolour) freqplot(neco_vgain,-1,-1,-1,"gain [dB]",NULL,"in direction toward viewer",&c_gain,NULL,y,y-size);
      else freqplot(neco_vgain2,-1,neco_vgain,-1,"gain [dB]",NULL,"in direction toward viewer",&c_gain,NULL,y,y-size);
      y-=step;
   }
   if (plot2_fb) {
      if (!onlyvgain) {
         if (polarization==POLnone || polarization==POLcolour)
            freqplot(neco_fb,-1,-1,-1,"max F/B [dB]",NULL,"front/back ratio",&c_gain,NULL,y,y-size);
         else
            freqplot(Neco_polfb1+Neco_gsize*polarization,
                     -1,
                     -1,
                     -1,
                     "pol F/B [dB]",NULL,"front/back ratio",&c_gain,NULL,y,y-size);
      }
      y-=step;
   }
   if (plot2_smith) {
      if (!onlyvgain) {
         ClearRectangle(0,(y-1.5*size)*win2sizey,win2sizex,y*win2sizey);
         draw_smithchart(y, y-1.5*size);
      }
      y-=1.05*1.5*size;
   }
   out->Complete();
}


