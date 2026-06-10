/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  This module parses the NEC input file (i.e., the file describing the
 *  antenna's structure).
 */

#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>

#include "gefans.h"


/* some error codes for internal use: */
#define Err_misc          1
#define Err_scan          2
#define Err_nwires        3
#define Err_nsurfaces     4
#define Err_nexcis        5
#define Err_nloads        6
#define Err_nnetws        7

void removecommas(char *p);

static int preprocess_4nec2_comment_for_view(char *s)
{
   char *p,*q;
   int c0,c1;

   if (!s) return 0;
   p=s;
   while (*p && isspace((unsigned char)*p)) p++;
   if (*p==0) return 0;

   /* 4nec2 accepts #, ! and ' as whole-line comment markers.  Apply the
      same cleanup in the geometry/view parser, not only in the solver temp
      deck path, so the displayed structure and the solver see the same deck. */
   if (*p=='#' || *p=='!' || *p=='\'') return 0;

   if (p!=s) memmove(s,p,strlen(p)+1);

   c0=toupper((unsigned char)s[0]);
   c1=toupper((unsigned char)s[1]);

   /* Preserve standard NEC comment cards exactly.  CM/CE text may contain
      apostrophes, exclamation marks or # characters as normal text. */
   if (c0=='C' && (c1=='M' || c1=='E')) return 1;

   for (q=s; *q; q++) {
      if (*q=='#' || *q=='!' || *q=='\'') {
         *q='\n';
         q[1]=0;
         break;
      }
   }
   return 1;
}


int nextabs;        /* next absolute segment number to be assigned */
int nextnecelem;    /* next NEC global geometry element number (wires and patches share one sequence) */
char lastCard[2];   /* type of previous card */

#define MaxPA 512
typedef struct {
   char name[32];
   char value[64];
} PAdef;
static PAdef padefs[MaxPA];
static int numpadefs=0;

static int pa_find(const char *name)
{
   int i;
   for (i=0;i<numpadefs;i++) if (!strcmp(padefs[i].name,name)) return i;
   return -1;
}

static void pa_add(const char *name,const char *value)
{
   int i=pa_find(name);
   if (i>=0) return;   /* NEC5 keeps first definition */
   if (numpadefs>=MaxPA) return;
   snprintf(padefs[numpadefs].name,sizeof(padefs[numpadefs].name),"%s",name);
   snprintf(padefs[numpadefs].value,sizeof(padefs[numpadefs].value),"%s",value);
   numpadefs++;
}

static void pa_expand_line(char *dst,size_t dsz,const char *src);


static char *trim_ws(char *s)
{
   char *e;
   while (*s && isspace((unsigned char)*s)) s++;
   e=s+strlen(s);
   while (e>s && isspace((unsigned char)e[-1])) *--e=0;
   return s;
}

static const char *expr_p;
static int expr_err;

static void expr_skip(void)
{
   while (*expr_p && isspace((unsigned char)*expr_p)) expr_p++;
}

static double expr_factor(void);
static double expr_primary(void);
static double expr_unary(void);
static double expr_power(void);

static double expr_parse_argument(void)
{
   return expr_factor();
}

static double expr_apply_function(const char *name)
{
   double args[16];
   int nargs=0;
   double v;

   expr_skip();
   if (*expr_p!='(') { expr_err=1; return 0.0; }
   expr_p++;
   expr_skip();
   if (*expr_p==')') {
      expr_p++;
   } else {
      for (;;) {
         if (nargs >= (int)(sizeof(args)/sizeof(args[0]))) { expr_err=1; return 0.0; }
         args[nargs++]=expr_parse_argument();
         expr_skip();
         if (*expr_p==',') { expr_p++; continue; }
         if (*expr_p==')') { expr_p++; break; }
         expr_err=1;
         return 0.0;
      }
   }

   /* 4nec2-style symbolic expressions use common function names in SY/PA
      formulas.  Angles are in degrees for the trigonometric helpers, matching
      the way these expressions are normally written in antenna decks. */
   if (!strcmp(name,"ABS")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return fabs(args[0]);
   }
   if (!strcmp(name,"SQRT")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return sqrt(args[0]);
   }
   if (!strcmp(name,"SQR")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return args[0]*args[0];
   }
   if (!strcmp(name,"MIN")) {
      int i;
      if (nargs<1) { expr_err=1; return 0.0; }
      v=args[0];
      for (i=1;i<nargs;i++) if (args[i]<v) v=args[i];
      return v;
   }
   if (!strcmp(name,"MAX")) {
      int i;
      if (nargs<1) { expr_err=1; return 0.0; }
      v=args[0];
      for (i=1;i<nargs;i++) if (args[i]>v) v=args[i];
      return v;
   }
   if (!strcmp(name,"ATN") || !strcmp(name,"ATAN")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return atan(args[0])*180.0/M_PI;
   }
   if (!strcmp(name,"SIN")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return sin(args[0]*M_PI/180.0);
   }
   if (!strcmp(name,"COS")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return cos(args[0]*M_PI/180.0);
   }
   if (!strcmp(name,"TAN")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return tan(args[0]*M_PI/180.0);
   }
   if (!strcmp(name,"LOG") || !strcmp(name,"LN")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return log(args[0]);
   }
   if (!strcmp(name,"LOG10")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return log10(args[0]);
   }
   if (!strcmp(name,"EXP")) {
      if (nargs!=1) { expr_err=1; return 0.0; }
      return exp(args[0]);
   }
   if (!strcmp(name,"POW")) {
      if (nargs!=2) { expr_err=1; return 0.0; }
      return pow(args[0],args[1]);
   }

   expr_err=1;
   return 0.0;
}

static int apply_4nec2_number_suffix(const char **ep,double *vp)
{
   const char *p=*ep;
   char suf[32];
   int n=0,i;
   double mul=1.0;

   if (!p || !isalpha((unsigned char)*p)) return 1;
   while ((isalpha((unsigned char)*p) || *p==0xB5) && n<(int)sizeof(suf)-1) {
      unsigned char c=(unsigned char)*p++;
      if (c==0xB5) suf[n++]='U';
      else suf[n++]=(char)toupper(c);
   }
   suf[n]=0;
   if (n<=0) return 1;

   if (!strcmp(suf,"OHM") || !strcmp(suf,"OHMS")) mul=1.0;
   else if (!strcmp(suf,"HZ")) mul=1.0e-6;
   else if (!strcmp(suf,"KHZ")) mul=1.0e-3;
   else if (!strcmp(suf,"MHZ")) mul=1.0;
   else if (!strcmp(suf,"GHZ")) mul=1.0e3;
   else if (!strcmp(suf,"MM")) mul=1.0e-3;
   else if (!strcmp(suf,"CM")) mul=1.0e-2;
   else if (!strcmp(suf,"M")) mul=1.0;
   else if (!strcmp(suf,"IN")) mul=0.0254;
   else if (!strcmp(suf,"FT")) mul=0.3048;
   else if (!strncmp(suf,"MEG",3)) mul=1.0e6;
   else {
      switch (suf[0]) {
         case 'P': mul=1.0e-12; break;
         case 'N': mul=1.0e-9;  break;
         case 'U': mul=1.0e-6;  break;
         case 'M': mul=1.0e-3;  break;
         case 'K': mul=1.0e3;   break;
         case 'G': mul=1.0e9;   break;
         case 'T': mul=1.0e12;  break;
         default: return 0;
      }
      for (i=1;i<n;i++) {
         if (!isalpha((unsigned char)suf[i])) return 0;
      }
   }
   *vp *= mul;
   *ep=p;
   return 1;
}

static double expr_primary(void)
{
   char *end;
   double v;
   expr_skip();
   if (*expr_p=='(') {
      expr_p++;
      v=expr_factor();
      expr_skip();
      if (*expr_p==')') expr_p++; else expr_err=1;
      return v;
   }
   if (isalpha((unsigned char)*expr_p) || *expr_p=='_') {
      char name[64];
      int i=0;
      while ((isalnum((unsigned char)*expr_p) || *expr_p=='_') && i<(int)sizeof(name)-1)
         name[i++]=toupper((unsigned char)*expr_p++);
      name[i]=0;
      expr_skip();
      if (*expr_p=='(') return expr_apply_function(name);
      if (!strcmp(name,"PI")) return M_PI;
      /* 4nec2 predefined unit constants used in many example decks.
         They convert entered lengths to metres; FT is one foot in metres. */
      if (!strcmp(name,"M")) return 1.0;
      if (!strcmp(name,"CM")) return 0.01;
      if (!strcmp(name,"MM")) return 0.001;
      if (!strcmp(name,"IN")) return 0.0254;
      if (!strcmp(name,"FT")) return 0.3048;
      expr_err=1;
      return 0.0;
   }
   v=strtod(expr_p,&end);
   if (end==expr_p) { expr_err=1; return 0.0; }
   {
      const char *p2=end;
      if (!apply_4nec2_number_suffix(&p2,&v)) { expr_err=1; return 0.0; }
      expr_p=p2;
   }
   return v;
}

static double expr_unary(void)
{
   expr_skip();
   if (*expr_p=='+') { expr_p++; return expr_unary(); }
   if (*expr_p=='-') { expr_p++; return -expr_unary(); }
   return expr_primary();
}

static double expr_power(void)
{
   double v=expr_unary();
   expr_skip();
   if (*expr_p=='^') {
      expr_p++;
      v=pow(v,expr_power());
   }
   return v;
}

static double expr_term(void)
{
   double v=expr_power();
   for (;;) {
      expr_skip();
      if (*expr_p=='*') { expr_p++; v*=expr_power(); }
      else if (*expr_p=='/') { expr_p++; v/=expr_power(); }
      else break;
   }
   return v;
}

static double expr_factor(void)
{
   double v=expr_term();
   for (;;) {
      expr_skip();
      if (*expr_p=='+') { expr_p++; v+=expr_term(); }
      else if (*expr_p=='-') { expr_p++; v-=expr_term(); }
      else break;
   }
   return v;
}

static int eval_real_expr(const char *s,double *out)
{
   double v;
   expr_p=s;
   expr_err=0;
   v=expr_factor();
   expr_skip();
   if (expr_err || *expr_p) return 0;
   *out=v;
   return 1;
}

static int pa_add_from_expr(const char *raw_name,const char *raw_value)
{
   char name[32], valexpr[160], expanded[256], resolved[64];
   const char *rn=raw_name;
   const char *rv=raw_value;
   char nbuf[96], vbuf[192];
   double dval;
   int j;

   snprintf(nbuf,sizeof(nbuf),"%s",rn?rn:"");
   snprintf(vbuf,sizeof(vbuf),"%s",rv?rv:"");
   rn=trim_ws(nbuf);
   rv=trim_ws(vbuf);
   if (!*rn || !*rv) return Err_scan;

   snprintf(name,sizeof(name),"%s",rn);
   for (j=0;name[j];j++) name[j]=toupper((unsigned char)name[j]);

   snprintf(valexpr,sizeof(valexpr),"%s",rv);
   pa_expand_line(expanded,sizeof(expanded),valexpr);

   if (eval_real_expr(expanded,&dval)) {
      snprintf(resolved,sizeof(resolved),"%.17g",dval);
   } else {
      if (sscanf(expanded,"%63s",resolved)!=1) return Err_scan;
   }

   pa_add(name,resolved);
   return 0;
}

static int read_nec_PA(char *s)
{
   char work[512];
   char *p, *comment;
   int got=0;

   strncpy(work,s,sizeof(work)-1);
   work[sizeof(work)-1]=0;

   /* 4nec2 SY comments usually start with an apostrophe.  NEC comments may
      also use '!'.  Strip both before parsing the parameter definition. */
   comment=strchr(work,'\'');
   if (comment) *comment=0;
   comment=strchr(work,'!');
   if (comment) *comment=0;
   comment=strchr(work,'#');
   if (comment) *comment=0;

   p=work+2;
   while (*p) {
      char name[96], value[192];
      char *n0, *v0, *vend;
      int ni=0, vi=0;

      while (*p && (isspace((unsigned char)*p) || *p==',')) p++;
      if (!*p) break;

      n0=p;
      while (*p && *p!='=' && *p!=',' && !isspace((unsigned char)*p)) p++;
      while (n0<p && ni<(int)sizeof(name)-1) name[ni++]=*n0++;
      name[ni]=0;

      while (*p && isspace((unsigned char)*p)) p++;

      if (*p=='=') {
         p++;
         int depth=0;
         while (*p && isspace((unsigned char)*p)) p++;
         v0=p;
         while (*p) {
            if (*p=='(') depth++;
            else if (*p==')' && depth>0) depth--;
            else if (*p==',' && depth==0) break;
            p++;
         }
         vend=p;
      } else {
         /* Also accept the older whitespace form: PA/SY NAME VALUE */
         int depth=0;
         while (*p && (*p==',' || isspace((unsigned char)*p))) p++;
         v0=p;
         while (*p) {
            if (*p=='(') depth++;
            else if (*p==')' && depth>0) depth--;
            else if (*p==',' && depth==0) break;
            p++;
         }
         vend=p;
      }

      while (vend>v0 && isspace((unsigned char)vend[-1])) vend--;
      while (v0<vend && vi<(int)sizeof(value)-1) value[vi++]=*v0++;
      value[vi]=0;

      if (!*name || !*value) return Err_scan;
      if (pa_add_from_expr(name,value)!=0) return Err_scan;
      got=1;

      if (*p==',') p++;
   }

   return got ? 0 : Err_scan;
}

static void pa_expand_line(char *dst,size_t dsz,const char *src)
{
   const char *p=src;
   char *q=dst;
   size_t left=(dsz>0)?dsz-1:0;

   while (*p && left>0) {
      if (isalpha((unsigned char)*p) || *p=='_') {
         char tok[64];
         int i=0,idx;
         const char *t=p;
         while ((isalnum((unsigned char)*t) || *t=='_') && i<(int)sizeof(tok)-1) tok[i++]=toupper((unsigned char)*t++);
         tok[i]=0;
         idx=pa_find(tok);
         if (idx>=0) {
            const char *v=padefs[idx].value;
            while (*v && left>0) { *q++=*v++; left--; }
            p=t;
            continue;
         }
      }
      *q++=*p++;
      left--;
   }
   *q=0;
}

static void pa_eval_numeric_fields(char *dst,size_t dsz,const char *src)
{
   const char *p=src;
   char *q=dst;
   size_t left=(dsz>0)?dsz-1:0;

   /* Keep the two-character NEC mnemonic untouched.  For the remaining
      numeric fields, evaluate compact expressions such as -A, B/2, A*2,
      after pa_expand_line() has substituted symbols.  This is needed for
      many 4nec2 SY-based designs. */
   while (*p && left>0) {
      if ((p-src)<2) { *q++=*p++; left--; continue; }
      if (*p=='\'' || *p=='!') break;
      if (isspace((unsigned char)*p) || *p==',') { *q++=*p++; left--; continue; }
      {
         char tok[160], out[192];
         int i=0;
         double v;
         while (*p && *p!=',' && !isspace((unsigned char)*p) && *p!='\'' && *p!='!' && i<(int)sizeof(tok)-1)
            tok[i++]=*p++;
         tok[i]=0;
         if (eval_real_expr(tok,&v)) snprintf(out,sizeof(out),"%.17g",v);
         else snprintf(out,sizeof(out),"%s",tok);
         for (i=0;out[i] && left>0;i++) { *q++=out[i]; left--; }
      }
   }
   *q=0;
}
static int pending_surface_tag=0;   /* tag of the current SM/SP/SC patch sequence */

double len3d(Point p1)    /* calculates length of 3D vector p1 */
{
   return sqrt(p1.x*p1.x+p1.y*p1.y+p1.z*p1.z);
}

Point int3d(Point p1, Point p2, double f)  /* calculate intermediate point (3D); f=0..1 -> p1..p2 */
{
   Point p;
   p.x=(1-f)*p1.x+f*p2.x;
   p.y=(1-f)*p1.y+f*p2.y;
   p.z=(1-f)*p1.z+f*p2.z;
   return p;
}

void out3d(Surface *su,double f)  /* calculates su->pa, with f determining the length of the arrow */
{
   Point d0,d1,no;
   d0.x=su->p0.x-su->pc.x;   d0.y=su->p0.y-su->pc.y;    d0.z=su->p0.z-su->pc.z;
   d1.x=su->p1.x-su->pc.x;   d1.y=su->p1.y-su->pc.y;    d1.z=su->p1.z-su->pc.z;
   no.x=d0.y*d1.z-d0.z*d1.y; no.y=-d0.x*d1.z+d0.z*d1.x; no.z=d0.x*d1.y-d0.y*d1.x;
   f *= (len3d(d0)+len3d(d1))/len3d(no);
   no.x*=f;                  no.y*=f;                   no.z*=f; 
   su->pa.x=su->pc.x+no.x;   su->pa.y=su->pc.y+no.y;    su->pa.z=su->pc.z+no.z;
}


void updateextremes(Point *p)
{
   if (p->x>extr_str) extr_str=p->x;
   if (p->y>extr_str) extr_str=p->y;
   if (p->z>extr_str) extr_str=p->z;
   if (-p->x>extr_str) extr_str=-p->x;
   if (-p->y>extr_str) extr_str=-p->y;
   if (-p->z>extr_str) extr_str=-p->z;
}

static int nl_has_real_token(const char *tok)
{
   while (*tok) {
      if (*tok=='.' || *tok=='e' || *tok=='E' || *tok=='d' || *tok=='D') return 1;
      tok++;
   }
   return 0;
}

static int read_nec_NL(char *s)
{
   char fn[1024], fullpath[2048], line[4096];
   char *p, *slash, *slash2;
   char *tokv[5], *tok;
   FILE *f;
   int i, nnode, nelem, ntok, nl_elemnum;
   int i1=0, i2=0, i3=0, i4=0;
   double rad;
   Point *nodes;
   Surface *su;
   Wire *wi;
   int lineno;
   int third_is_real;

   s += 2;
   while (*s==' ' || *s=='\t' || *s==',') s++;
   strncpy(fn,s,sizeof(fn)-1);
   fn[sizeof(fn)-1]='\0';
   p=fn+strlen(fn);
   while (p>fn && (p[-1]=='\n' || p[-1]=='\r' || p[-1]==' ' || p[-1]=='\t')) *--p='\0';
   if (!*fn) {
      fprintf(stderr,"Missing filename on NL card.\n");
      return Err_scan;
   }

   if (fn[0]=='/' || fn[0]=='\\' || (isalpha((unsigned char)fn[0]) && fn[1]==':')) {
      strncpy(fullpath,fn,sizeof(fullpath)-1);
      fullpath[sizeof(fullpath)-1]='\0';
   } else {
      if (inputfilename && *inputfilename) {
         strncpy(fullpath,inputfilename,sizeof(fullpath)-1);
         fullpath[sizeof(fullpath)-1]='\0';
         slash=strrchr(fullpath,'/');
         slash2=strrchr(fullpath,'\\');
         if (!slash || (slash2 && slash2>slash)) slash=slash2;
         if (slash) slash[1]='\0';
         else fullpath[0]='\0';
         strncat(fullpath,fn,sizeof(fullpath)-strlen(fullpath)-1);
      } else {
         strncpy(fullpath,fn,sizeof(fullpath)-1);
         fullpath[sizeof(fullpath)-1]='\0';
      }
   }

   f=fopen(fullpath,"r");
   if (!f) {
      fprintf(stderr,"Cannot open NL file: %s\n",fullpath);
      return Err_misc;
   }

   lineno=1;
   if (!fgets(line,sizeof(line),f)) {
      fprintf(stderr,"Empty NL file: %s\n",fullpath);
      fclose(f);
      return Err_misc;
   }
   if (sscanf(line,"%d",&nnode)!=1 || nnode<0) {
      fprintf(stderr,"Invalid node count in NL file %s\n",fullpath);
      fclose(f);
      return Err_misc;
   }

   nodes=(Point*)malloc((nnode+1)*sizeof(Point));
   if (!nodes) {
      fprintf(stderr,"Out of memory while reading NL file %s\n",fullpath);
      fclose(f);
      return Err_misc;
   }

   for (i=1;i<=nnode;i++) {
      lineno++;
      if (!fgets(line,sizeof(line),f)) {
         fprintf(stderr,"Unexpected end of node list in NL file %s\n",fullpath);
         free(nodes);
         fclose(f);
         return Err_misc;
      }
      if (sscanf(line,"%f%f%f",&nodes[i].x,&nodes[i].y,&nodes[i].z)!=3) {
         fprintf(stderr,"Invalid node line %d in NL file %s\n",lineno,fullpath);
         free(nodes);
         fclose(f);
         return Err_misc;
      }
      updateextremes(nodes+i);
   }

   lineno++;
   if (!fgets(line,sizeof(line),f)) {
      fprintf(stderr,"Missing element count in NL file %s\n",fullpath);
      free(nodes);
      fclose(f);
      return Err_misc;
   }
   if (sscanf(line,"%d",&nelem)!=1 || nelem<0) {
      fprintf(stderr,"Invalid element count in NL file %s\n",fullpath);
      free(nodes);
      fclose(f);
      return Err_misc;
   }

   rad=1e-6;
   nl_elemnum=0;
   for (i=0;i<nelem;i++) {
      lineno++;
      if (!fgets(line,sizeof(line),f)) {
         fprintf(stderr,"Unexpected end of element list in NL file %s\n",fullpath);
         free(nodes);
         fclose(f);
         return Err_misc;
      }

      ntok=0;
      tok=strtok(line," ,\t\r\n");
      while (tok && ntok<5) {
         tokv[ntok++]=tok;
         tok=strtok(NULL," ,\t\r\n");
      }
      if (tok || ntok<2) {
         fprintf(stderr,"Invalid NL element line %d in %s\n",lineno,fullpath);
         free(nodes);
         fclose(f);
         return Err_misc;
      }

      i1=atoi(tokv[0]);
      i2=atoi(tokv[1]);
      if (i1<1 || i1>nnode || i2<1 || i2>nnode) {
         fprintf(stderr,"Node index out of range in NL file %s, line %d\n",fullpath,lineno);
         free(nodes);
         fclose(f);
         return Err_misc;
      }

      third_is_real = (ntok>=3 && nl_has_real_token(tokv[2]));

      nl_elemnum++;

      if (ntok==2 || (ntok==3 && third_is_real)) {
         if (ntok==3) rad=atof(tokv[2]);
         EXPAND_IF_NECESSARY(numwires,maxwires,wires)
         wi=wires+numwires;
         wi->p0=nodes[i1];
         wi->p1=nodes[i2];
         wi->rad=rad;
         wi->itg=0;
         wi->ns=1;
         wi->abs=nextabs++;
         wi->nec_elem=nextnecelem++;
         wi->dispnr=1;
         numwires++;
         continue;
      }

      if (ntok==3) {
         i3=atoi(tokv[2]);
         if (i3<1 || i3>nnode) {
            fprintf(stderr,"Node index out of range in NL file %s, line %d\n",fullpath,lineno);
            free(nodes);
            fclose(f);
            return Err_misc;
         }
         EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
         su=surfaces+numsurfaces;
         su->type=SU_tri;
         su->itg=nl_elemnum;
         su->dispnr=nl_elemnum;
         su->nec_elem=nextnecelem++;
         su->p0=nodes[i1];
         su->p1=nodes[i2];
         su->p2=nodes[i3];
         su->p3=su->p2;
         su->pc=int3d(int3d(su->p0,su->p1,0.5),su->p2,1.0/3.0);
         out3d(su,0.05);
         numsurfaces++;
         continue;
      }

      if (ntok==4) {
         i3=atoi(tokv[2]);
         i4=atoi(tokv[3]);
         if (i3<1 || i3>nnode || i4<1 || i4>nnode) {
            fprintf(stderr,"Node index out of range in NL file %s, line %d\n",fullpath,lineno);
            free(nodes);
            fclose(f);
            return Err_misc;
         }
         EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
         su=surfaces+numsurfaces;
         su->type=SU_quad;
         su->itg=nl_elemnum;
         su->dispnr=nl_elemnum;
         su->nec_elem=nextnecelem++;
         su->p0=nodes[i1];
         su->p1=nodes[i2];
         su->p2=nodes[i3];
         su->p3=nodes[i4];
         su->pc=int3d(int3d(su->p0,su->p1,0.5),int3d(su->p2,su->p3,0.5),0.5);
         out3d(su,0.05);
         numsurfaces++;
         continue;
      }

      fprintf(stderr,"Unsupported NL element format in %s, line %d\n",fullpath,lineno);
      free(nodes);
      fclose(f);
      return Err_misc;
   }

   free(nodes);
   fclose(f);
   return 0;
}


static int gm_surface_nec_order(int idx);
static void gm_sort_surfaces_by_nec_order(int *sel,int n);

int reflect(int plane,int inc)           /* perform a reflection of all antenna elements */
{
   Wire *w,*w0;
   Surface *s,*s0;
   int i,k,oldnumwires,oldnumsurfaces;
   int *sels=NULL;

   /* NEC GX reflects the complete structure that exists at the time the card
      is read.  For multiple reflection planes read_nec_GX() calls this
      routine repeatedly in the NEC order z, y, x, doubling the tag increment
      after each step.

      Surface patches need one extra care compared with the old gefans
      implementation: RP/QP/CY/CR/ST can store patches in a drawing-friendly
      order while their NEC element numbers are kept in Surface::dispnr.  The
      reflected copy must be generated in NEC element order, otherwise the
      new patch element numbers shown by patches-tags start walking by rows
      instead of by the NEC order. */

   oldnumwires=numwires;
   EXPAND_IF_NECESSARY(numwires+oldnumwires,maxwires,wires)
   for ( i=oldnumwires, w0=wires, w=wires+numwires ; i>0 ; i--, w0++, w++, numwires++ ) {
      *w=*w0;
      switch (plane) {
         case 0: w->p0.x=-w->p0.x; w->p1.x=-w->p1.x; break;
         case 1: w->p0.y=-w->p0.y; w->p1.y=-w->p1.y; break;
         case 2: w->p0.z=-w->p0.z; w->p1.z=-w->p1.z; break;
      }
      if (w->itg>0) w->itg+=inc;
      w->abs=nextabs; nextabs+=w->ns;
   }

   oldnumsurfaces=numsurfaces;
   sels=(int*)malloc((oldnumsurfaces>0?oldnumsurfaces:1)*sizeof(int));
   if (!sels) return Err_misc;
   for (i=0;i<oldnumsurfaces;i++) sels[i]=i;
   gm_sort_surfaces_by_nec_order(sels,oldnumsurfaces);

   EXPAND_IF_NECESSARY(numsurfaces+oldnumsurfaces,maxsurfaces,surfaces)
   for ( k=0 ; k<oldnumsurfaces ; k++ ) {
      s0=surfaces+sels[k];
      s=surfaces+numsurfaces;
      *s=*s0;
      switch (plane) {
         case 0: s->p0.x=-s->p0.x; s->p1.x=-s->p1.x; s->p2.x=-s->p2.x; s->p3.x=-s->p3.x; s->pc.x=-s->pc.x; s->pa.x=-s->pa.x; break;
         case 1: s->p0.y=-s->p0.y; s->p1.y=-s->p1.y; s->p2.y=-s->p2.y; s->p3.y=-s->p3.y; s->pc.y=-s->pc.y; s->pa.y=-s->pa.y; break;
         case 2: s->p0.z=-s->p0.z; s->p1.z=-s->p1.z; s->p2.z=-s->p2.z; s->p3.z=-s->p3.z; s->pc.z=-s->pc.z; s->pa.z=-s->pa.z; break;
      }
      if (s->itg>0) s->itg+=inc;
      s->dispnr=numsurfaces+1;
      s->nec_elem=nextnecelem++;
      numsurfaces++;
   }
   free(sels);
   return 0;
}


void removecommas(char *p)        /* change commas in string into spaces */
{
   while ((p=strchr(p,','))) *p++=' ';
}


int find_segment(int tag, int seg, char *card, Wire **wirep, int *segp)
{
   int i;
   if (tag>0) {                   /* location specified as tag,seg pair */
      for (i=0;i<numwires;i++) if (wires[i].itg==tag) break;
      if (i==numwires) { fprintf(stderr,"Unknown tag number on %s card: %i\n",card,tag); return Err_misc; }
      if (wires[i].ns>0) {
         if (seg<=0 || seg>wires[i].ns) { fprintf(stderr,"Incorrect segment number on %s card: %i\n",card,seg); return Err_misc; }
      } else {
         while (wires[i].ns!=-seg && wires[i].itg==tag) i++;
         if (wires[i].itg!=tag) { fprintf(stderr,"Incorrect segment number on %s card: %i\n",card,seg); return Err_misc; }
      }
      *segp = seg;
   } else {                       /* location specified as absolute segment number */
      for (i=0;i<numwires;i++) if (seg>=wires[i].abs && seg<wires[i].abs+wires[i].ns) break;
      if (i==numwires) { fprintf(stderr,"Incorrect absolute segment number on %s card: %i\n",card,seg); return Err_misc; }
      *segp = seg-wires[i].abs+1;
   }
   *wirep=wires+i;
   return 0;
}

static int find_surface(int tag, int elem, int edge, char *card, Surface **surfp)
{
   int i, ord, nedge;

   if (elem<=0) { fprintf(stderr,"Incorrect patch element number on %s card: %i\n",card,elem); return Err_misc; }
   if (tag>0) {
      ord=0;
      for (i=0;i<numsurfaces;i++) {
         if (surfaces[i].itg==tag) {
            ord++;
            if (ord==elem) break;
         }
      }
      if (i==numsurfaces) { fprintf(stderr,"Incorrect patch element/tag on %s card: tag %i element %i\n",card,tag,elem); return Err_misc; }
   } else {
      for (i=0;i<numsurfaces;i++) {
         int n=(surfaces[i].dispnr>0) ? surfaces[i].dispnr : i+1;
         if (n==elem) break;
      }
      if (i==numsurfaces) { fprintf(stderr,"Incorrect absolute patch element number on %s card: %i\n",card,elem); return Err_misc; }
   }

   nedge = (surfaces[i].type==SU_tri) ? 3 : 4;
   if (edge<1 || edge>nedge) { fprintf(stderr,"Incorrect patch edge number on %s card: %i\n",card,edge); return Err_misc; }
   *surfp=surfaces+i;
   return 0;
}

static int segment_exists_abs_or_tag(int tag,int seg)
{
   int i;
   if (tag>0) {
      for (i=0;i<numwires;i++) if (wires[i].itg==tag) break;
      if (i==numwires) return 0;
      if (wires[i].ns>0) return (seg>0 && seg<=wires[i].ns);
      while (wires[i].itg==tag) { if (wires[i].ns==-seg) return 1; i++; }
      return 0;
   } else {
      for (i=0;i<numwires;i++) if (seg>=wires[i].abs && seg<wires[i].abs+wires[i].ns) return 1;
      return 0;
   }
}


int read_nec_CM(char *s)     /* CM -> comment card; check whether it contains gefans options */
{
   s+=2;
   while (*s==' ') s++;
   if (strncmp(s,"gefans:",7)==0) process_optionstring(s+7);
   return 0;
}


int read_nec_EX(char *s)     /* EX -> excitation */
{
   int type,tag,elem,edge=0;
   int nread, err;

   removecommas(s);
   nread=sscanf(s,"EX%d%d%d%d",&type,&tag,&elem,&edge);
   if (nread < 3) return Err_scan;
   if (type!=0 && type!=4 && type!=5 && type!=6) { fprintf(stderr,"Only voltage/current sources can be displayed: %s\n",s); return Err_misc; }

   EXPAND_IF_NECESSARY(numexcis,maxexcis,excis)
   excis[numexcis].is_surface=0;
   excis[numexcis].wire=NULL;
   excis[numexcis].seg=0;
   excis[numexcis].surf=NULL;
   excis[numexcis].edge=edge;

   /* Display voltage and current EX sources.  NEC wire excitations include
      I1=0/5 and current-source forms I1=4/6 used by NEC5/NEC4.
      NEC-5 also permits EX sources on patch edges.  If I2/tag is zero,
      I3 is the absolute element number; I4 is the segment end or patch edge.
      Keep legacy wire-source behavior when the requested element exists
      as a wire; otherwise interpret it as a surface patch edge. */
   if (segment_exists_abs_or_tag(tag,elem)) {
      err=find_segment(tag, elem, "EX", &excis[numexcis].wire, &excis[numexcis].seg);
      if (err) return err;
   } else if (nread>=4) {
      excis[numexcis].is_surface=1;
      err=find_surface(tag, elem, edge, "EX", &excis[numexcis].surf);
      if (err) return err;
   } else {
      err=find_segment(tag, elem, "EX", &excis[numexcis].wire, &excis[numexcis].seg);
      if (err) return err;
   }

   numexcis++;
   return 0;
}


int read_nec_TL(char *s)     /* TL -> transmission line */
{
   int tag1,seg1,tag2,seg2;
   int err;
   double imp;

   removecommas(s);
   if (sscanf(s,"TL%d%d%d%d%lg",&tag1,&seg1,&tag2,&seg2,&imp) != 5) return Err_scan;

   EXPAND_IF_NECESSARY(numnetws,maxnetws,netws)
   err=find_segment(tag1, seg1, "TL", &netws[numnetws].wire1, &netws[numnetws].seg1);
   if (err) return err;
   err=find_segment(tag2, seg2, "TL", &netws[numnetws].wire2, &netws[numnetws].seg2);
   if (err) return err;
   if (imp<0) netws[numnetws].type = -1; else netws[numnetws].type = 1;
   numnetws++;
   return 0;
}


int read_nec_NT(char *s)     /* NT -> network */
{
   int tag1,seg1,tag2,seg2;
   int err;

   removecommas(s);
   if (sscanf(s,"NT%d%d%d%d",&tag1,&seg1,&tag2,&seg2) != 4) return Err_scan;

   EXPAND_IF_NECESSARY(numnetws,maxnetws,netws)
   err=find_segment(tag1, seg1, "NT", &netws[numnetws].wire1, &netws[numnetws].seg1);
   if (err) return err;
   err=find_segment(tag2, seg2, "NT", &netws[numnetws].wire2, &netws[numnetws].seg2);
   if (err) return err;
   netws[numnetws].type = 0;
   numnetws++;
   return 0;
}


int addload(Wire *wi,int first,int last)   /* add one load */
{
   EXPAND_IF_NECESSARY(numloads,maxloads,loads)
   loads[numloads].wire=wi;
   loads[numloads].firstseg=first;
   loads[numloads].lastseg=last;
   numloads++;
   return 0;
}

int read_nec_LD(char *s)     /* LD -> loading */
{
   int type,tag,segf,segl;
   int i;
   Wire *wi;

   removecommas(s);
   tag=-2;
   segf=segl=0;
   if (sscanf(s,"LD%d%d%d%d",&type,&tag,&segf,&segl) < 1) return Err_scan;
   if (tag==-2) return Err_scan;

   if (type==-1) { numloads=0; return 0; }

   if (tag>0) {                   /* location specified as tag,seg pair */
      for (i=0;i<numwires;i++) if (wires[i].itg==tag) break;
      if (i==numwires) { fprintf(stderr,"Unknown tag number on LD card: %i\n",tag); return Err_misc; }
      if (wires[i].ns>0) {
         if (segf==0) segf=1;
         if (segl==0) segl=wires[i].ns;
         if (segf<=0 || segl>wires[i].ns || segf>segl) { fprintf(stderr,"Incorrect segment numbers on LD card: %i, %i\n",segf,segl); return Err_misc; }
         addload(wires+i,segf,segl);
         return 0;
      } else {
         if (segf==0) segf=-1;
         else segf=-segf;
         if (segl==0) segl=-INT_MAX;
         else segl=-segl;
         while (wires[i].ns!=segf && wires[i].itg==tag && i<numwires) i++;
         if (wires[i].itg!=tag || i>=numwires) { fprintf(stderr,"Incorrect first segment number on LD card: %i\n",segf); return Err_misc; }
         while (wires[i].ns>=segl && wires[i].itg==tag && i<numwires) {
            addload(wires+i,1,1);
            i++;
         }
         if ((wires[i].itg!=tag || i>=numwires) && segl!=-INT_MAX) { fprintf(stderr,"Incorrect last segment number on LD card: %i\n",-segl); return Err_misc; }
      }
   } else {                       /* location specified as absolute segment number */
      if (segf==0 && segl==0) {
         for (i=0;i<numwires;i++)  /* load all wires */
            if (wires[i].ns>0) addload(wires+i,1,wires[i].ns);
            else addload(wires+i,1,1);
         return 0;
      }
      if (segf==0 || segl==0 || segf>segl) { fprintf(stderr,"Incorrect absolute segment numbers on LD card: %i %i\n",segf,segl); return Err_misc; }
      for (wi=wires;wi<wires+numwires;wi++) {
         if (wi->ns>0) {
            int f,l;
            f=segf-wi->abs+1;
            if (f>wi->ns) continue;
            l=segl-wi->abs+1;
            if (l<1) continue;
            if (f<1) f=1;
            if (l>wi->ns) l=wi->ns;
            addload(wi,f,l);
         } else {
            if (wi->abs>=segf && wi->abs<=segl) addload(wi,1,1);
         }
      }
   }
   return 0;
}




static double gc_sum_lengths(double del1,double r,int n)
{
   if (n<=0) return 0;
   if (fabs(r-1.0)<1e-12) return del1*n;
   return del1*(1.0-pow(r,n))/(1.0-r);
}

static double gc_solve_r_from_del1(double L,double del1,int n)
{
   double target=L;
   double avg=L/n;
   double lo,hi,mid,fm;
   int it;

   if (n<=1) return 1.0;
   if (fabs(del1-avg) <= 1e-12*(fabs(avg)+1.0)) return 1.0;

   if (del1 < avg) {
      lo=1.0;
      hi=2.0;
      while (gc_sum_lengths(del1,hi,n) < target) {
         hi*=2.0;
         if (hi>1e6) break;
      }
   } else {
      hi=1.0;
      lo=0.5;
      while (gc_sum_lengths(del1,lo,n) > target) {
         lo*=0.5;
         if (lo<1e-12) break;
      }
   }

   for (it=0; it<80; it++) {
      mid=0.5*(lo+hi);
      fm=gc_sum_lengths(del1,mid,n)-target;
      if (fabs(fm) < 1e-12*(fabs(target)+1.0)) return mid;
      if (del1 < avg) {
         if (fm<0) lo=mid; else hi=mid;
      } else {
         if (fm>0) hi=mid; else lo=mid;
      }
   }
   return 0.5*(lo+hi);
}

int read_nec_GC(char *s)     /* GC -> continuation data for tapered wire */
{
   int ix,nscan;
   double rdel=0.0,rad1=0.0,rad2=0.0,del1=0.0,del2=0.0;
   Wire base,*w;
   int oldns,newns,segnr;
   double L,rrad,acc;
   Point dir,po;

   if (lastCard[0]!='G' || lastCard[1]!='W' || numwires<=0) {
      fprintf(stderr,"GC card not preceded by GW card.\n");
      return Err_misc;
   }

   removecommas(s);
   nscan=sscanf(s,"GC%d%*d%lg%lg%lg%lg%lg",&ix,&rdel,&rad1,&rad2,&del1,&del2);
   if ((ix==0 && nscan<4) || (ix==1 && nscan<5) || (ix==2 && nscan<6)) return Err_scan;

   w=wires+(numwires-1);
   base=*w;
   oldns=base.ns;
   if (oldns<=0) {
      fprintf(stderr,"GC card requires preceding GW with NS>0.\n");
      return Err_misc;
   }

   dir.x=base.p1.x-base.p0.x;
   dir.y=base.p1.y-base.p0.y;
   dir.z=base.p1.z-base.p0.z;
   L=sqrt(dir.x*dir.x + dir.y*dir.y + dir.z*dir.z);
   if (L<=0) return 0;
   dir.x/=L; dir.y/=L; dir.z/=L;

   newns=oldns;
   switch (ix) {
      case 0:
         if (rdel<=0) { fprintf(stderr,"GC card has invalid RDEL=%g.\n",rdel); return Err_misc; }
         break;
      case 1:
         if (del1<=0 || del1>=L) { fprintf(stderr,"GC card has invalid DEL1=%g.\n",del1); return Err_misc; }
         rdel=gc_solve_r_from_del1(L,del1,oldns);
         break;
      case 2: {
         double nreal;
         if (del1<=0 || del2<=0 || del1>=L || del2>=L) { fprintf(stderr,"GC card has invalid DEL1/DEL2.\n"); return Err_misc; }
         rdel=(L-del1)/(L-del2);
         if (rdel<=0) { fprintf(stderr,"GC card produced invalid segment ratio.\n"); return Err_misc; }
         if (fabs(rdel-1.0)<1e-12) newns=(int)(L/del1 + 0.5);
         else {
            nreal=1.0 + log(del2/del1)/log(rdel);
            newns=(int)(nreal+0.5);
         }
         if (newns<1) newns=1;
         if (newns>100000) { fprintf(stderr,"GC card produced too many segments.\n"); return Err_misc; }
         if (newns>1) rdel=gc_solve_r_from_del1(L,del1,newns);
         else rdel=1.0;
         break;
      }
      default:
         fprintf(stderr,"Unsupported GC IX=%d.\n",ix);
         return Err_misc;
   }

   if (rad1<=0) rad1=base.rad;
   if (rad2<=0) rad2=rad1;

   nextabs-=oldns;
   numwires--;
   EXPAND_IF_NECESSARY(numwires+newns,maxwires,wires)
   po=base.p0;
   if (newns>1 && rad1>0 && rad2>0) rrad=pow(rad2/rad1,1.0/(newns-1));
   else rrad=1.0;
   acc=0.0;
   for (segnr=1; segnr<=newns; segnr++) {
      double seglen,rad;
      w=wires+numwires;
      w->p0=po;
      if (ix==0) {
         if (fabs(rdel-1.0)<1e-12) seglen=L/newns;
         else seglen=L*(1.0-rdel)/(1.0-pow(rdel,newns))*pow(rdel,segnr-1);
      } else {
         if (segnr==1) seglen=del1;
         else if (fabs(rdel-1.0)<1e-12) seglen=del1;
         else seglen=del1*pow(rdel,segnr-1);
      }
      if (segnr==newns) seglen=L-acc;
      acc+=seglen;
      po.x=base.p0.x + dir.x*acc;
      po.y=base.p0.y + dir.y*acc;
      po.z=base.p0.z + dir.z*acc;
      w->p1=po;
      rad=(newns>1)? rad1*pow(rrad,segnr-1) : rad1;
      w->rad=rad;
      w->itg=base.itg;
      w->ns=(newns>1)? -segnr : 1;
      w->abs=nextabs; nextabs++;
      w->nec_elem=nextnecelem++;
      w->dispnr=(newns>1)? (segnr-1==newns/2) : 1;
      numwires++;
   }

   return 0;
}

int read_nec_GA(char *s)     /* GA -> wire arc */
{
   int ns,itg,segnr;
   double rada,ang1,ang2,rad;
   double phi,incphi;
   Point po;
   Wire *w;

   removecommas(s);
   if (sscanf(s,"GA%d%d%lg%lg%lg%lg",&itg,&ns,&rada,&ang1,&ang2,&rad) != 6) return Err_scan;
   EXPAND_IF_NECESSARY(numwires+ns,maxwires,wires)
   phi=ang1*M_PI/180;
   incphi=(ang2-ang1)*M_PI/180/ns;
   po.x=cos(phi)*rada; po.y=0; po.z=sin(phi)*rada; updateextremes(&po);
   w=wires+numwires; numwires+=ns;
   for (segnr=1; segnr<=ns; segnr++) {
      w->p0=po;
      phi+=incphi;
      po.x=cos(phi)*rada; po.y=0; po.z=sin(phi)*rada; updateextremes(&po);
      w->p1=po;
      w->rad=rad;
      w->itg=itg;
      w->ns=-segnr;
      w->abs=nextabs; nextabs++;
      w->nec_elem=nextnecelem++;
      w->dispnr=(segnr-1==ns/2);
      w++;
   }
   return 0;
}


int read_nec_GH(char *s)     /* GH -> NEC5 wire helix/spiral */
{
   int ns,itg,segnr;
   double turns,zlen,hr1,hr2,wr1,wr2,ispx_d;
   double z,incz;
   double phi,incphi;
   double r,incr;
   double wr,incwr;
   Point po;
   Wire *w;

   removecommas(s);

   /*
    * NEC5 GH syntax is:
    *   GH ITG NS TURNS ZLEN HR1 HR2 WR1 WR2 ISPX
    * Older xnecview code treated the first real field as pitch/spacing,
    * so a NEC5 card such as
    *   GH 10 96 4.0 0.250 0.025 0.120 0.0015 0.0015 1
    * was drawn as only a very small fraction of a turn.  NEC5GI interprets
    * the 4.0 as four turns and HR1/HR2 as the start/end spiral radii.
    * ISPX is a NEC5 helix/spiral selector; for visualization we currently
    * draw the generated centerline as a circular/conical helix/spiral using
    * HR1 -> HR2 and WR1 -> WR2.  This is the important geometry users see.
    */
   if (sscanf(s,"GH%d%d%lg%lg%lg%lg%lg%lg%lg",&itg,&ns,&turns,&zlen,&hr1,&hr2,&wr1,&wr2,&ispx_d) != 9) return Err_scan;
   (void)ispx_d;

   if (ns<=0) return Err_misc;
   if (hr2==0.0) hr2=hr1;
   if (wr2==0.0) wr2=wr1;

   EXPAND_IF_NECESSARY(numwires+ns,maxwires,wires)

   z=0.0;
   incz=zlen/ns;
   r=hr1;
   incr=(hr2-hr1)/ns;
   wr=wr1;
   incwr=(wr2-wr1)/ns;
   phi=0.0;
   incphi=2.0*M_PI*turns/ns;

   po.x=cos(phi)*r; po.y=sin(phi)*r; po.z=z; updateextremes(&po);
   w=wires+numwires; numwires+=ns;
   for (segnr=1; segnr<=ns; segnr++) {
      w->p0=po;
      z+=incz; r+=incr; wr+=incwr; phi+=incphi;
      po.x=cos(phi)*r; po.y=sin(phi)*r; po.z=z; updateextremes(&po);
      w->p1=po;
      w->rad=wr;
      w->itg=itg;
      w->ns=-segnr;
      w->abs=nextabs; nextabs++;
      w->nec_elem=nextnecelem++;
      w->dispnr=(segnr-1==ns/2);
      w++;
   }
   return 0;
}

void pointtransf(Point *p0,Point *p1,double *mat,double xs,double ys,double zs)
{
   Point po;
   po.x= xs + mat[0]*p0->x + mat[1]*p0->y + mat[2]*p0->z;
   po.y= ys + mat[3]*p0->x + mat[4]*p0->y + mat[5]*p0->z;
   po.z= zs + mat[6]*p0->x + mat[7]*p0->y + mat[8]*p0->z;
   *p1=po;
   updateextremes(&po);
}

static int nec_round_int(double x)
{
   return (int)(x>=0 ? x+0.5 : x-0.5);
}

static int gm_item_selected(int tag,int ord,int it1,int is1,int it2,int is2)
{
   int after_start, before_end;

   /* If no range is supplied, NEC GM applies to all presently defined elements. */
   if (it1==0 && is1==0 && it2==0 && is2==0) return 1;

   /* If only IT1/IS1 is effectively supplied, the range extends to the last element. */
   if (it2==0 && is2==0) {
      if (it1==0) return (ord>=is1);
      return (tag>it1 || (tag==it1 && ord>=is1));
   }

   if (it1==0) after_start=(ord>=is1);
   else after_start=(tag>it1 || (tag==it1 && ord>=is1));

   if (it2==0) before_end=(ord<=is2);
   else before_end=(tag<it2 || (tag==it2 && ord<=is2));

   return after_start && before_end;
}

static int *gm_select_wires(int it1,int is1,int it2,int is2,int *nout)
{
   int *tagcnt=NULL, maxtag=0, i, ord, n=0;
   int *sel;

   for (i=0;i<numwires;i++) if (wires[i].itg>maxtag) maxtag=wires[i].itg;
   tagcnt=(int*)calloc((maxtag>0?maxtag:0)+1,sizeof(int));
   sel=(int*)malloc((numwires>0?numwires:1)*sizeof(int));
   if (!tagcnt || !sel) { if (tagcnt) free(tagcnt); if (sel) free(sel); *nout=0; return NULL; }

   for (i=0;i<numwires;i++) {
      if (wires[i].itg>0) ord=++tagcnt[wires[i].itg];
      else ord=i+1;  /* zero-tag fallback: absolute storage order in gefans */
      if (gm_item_selected(wires[i].itg,ord,it1,is1,it2,is2)) sel[n++]=i;
   }
   free(tagcnt);
   *nout=n;
   return sel;
}

static int *gm_select_surfaces(int it1,int is1,int it2,int is2,int *nout)
{
   int *tagcnt=NULL, maxtag=0, i, ord, n=0;
   int *sel;

   for (i=0;i<numsurfaces;i++) if (surfaces[i].itg>maxtag) maxtag=surfaces[i].itg;
   tagcnt=(int*)calloc((maxtag>0?maxtag:0)+1,sizeof(int));
   sel=(int*)malloc((numsurfaces>0?numsurfaces:1)*sizeof(int));
   if (!tagcnt || !sel) { if (tagcnt) free(tagcnt); if (sel) free(sel); *nout=0; return NULL; }

   for (i=0;i<numsurfaces;i++) {
      if (surfaces[i].itg>0) ord=++tagcnt[surfaces[i].itg];
      else ord=i+1;  /* zero-tag fallback: absolute storage order in gefans */
      if (gm_item_selected(surfaces[i].itg,ord,it1,is1,it2,is2)) sel[n++]=i;
   }
   free(tagcnt);
   *nout=n;
   return sel;
}


static int gm_surface_nec_order(int idx)
{
   /* dispnr is the NEC surface element number shown by patches-tags.
      For older/generated surfaces that do not yet have it, fall back to
      storage order so legacy cards still behave as before. */
   if (idx>=0 && idx<numsurfaces && surfaces[idx].dispnr>0)
      return surfaces[idx].dispnr;
   return idx+1;
}

static void gm_sort_surfaces_by_nec_order(int *sel,int n)
{
   int i,j,v,ov;
   if (!sel || n<=1) return;
   for (i=1;i<n;i++) {
      v=sel[i];
      ov=gm_surface_nec_order(v);
      j=i-1;
      while (j>=0 && gm_surface_nec_order(sel[j])>ov) {
         sel[j+1]=sel[j];
         j--;
      }
      sel[j+1]=v;
   }
}

int read_nec_GM(char *s)    /* GM -> coordinate transformation */
{
   int itgi,nrpt,it1=0,is1=0,it2=0,is2=0;
   int i,r,k,nselw=0,nsels=0,oldnumwires,oldnumsurfaces;
   int *selw=NULL,*sels=NULL;
   int dst_base,srcidx,dstidx;
   double rox=0,roy=0,roz=0,xs=0,ys=0,zs=0;
   double d_itgi=0,d_nrpt=0,d_it1=0,d_is1=0,d_it2=0,d_is2=0;
   double mat[9],mmat[9];
   double co,si;
   Wire *w0,*w1;
   Surface *su0,*su1;

   removecommas(s);
   i=sscanf(s,"GM%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg",
            &d_itgi,&d_nrpt,&rox,&roy,&roz,&xs,&ys,&zs,
            &d_it1,&d_is1,&d_it2,&d_is2);
   if (i<2) return Err_scan;

   itgi=nec_round_int(d_itgi);
   nrpt=nec_round_int(d_nrpt);
   if (i>=9)  it1=nec_round_int(d_it1);
   if (i>=10) is1=nec_round_int(d_is1);
   if (i>=11) it2=nec_round_int(d_it2);
   if (i>=12) is2=nec_round_int(d_is2);

   if (it1!=0 && is1==0) is1=1;
   if (it2!=0 && is2==0) is2=1;

   rox*=M_PI/180.0; roy*=M_PI/180.0; roz*=M_PI/180.0;

   mat[0]=mat[4]=mat[8]=1;
   mat[1]=mat[2]=mat[3]=0;
   mat[5]=mat[6]=mat[7]=0;

   co=cos(rox); si=sin(rox);
   memcpy(mmat,mat,sizeof(mat));
   mat[3] = co*mmat[3] - si*mmat[6];
   mat[4] = co*mmat[4] - si*mmat[7];
   mat[5] = co*mmat[5] - si*mmat[8];
   mat[6] = si*mmat[3] + co*mmat[6];
   mat[7] = si*mmat[4] + co*mmat[7];
   mat[8] = si*mmat[5] + co*mmat[8];

   co=cos(roy); si=-sin(roy);
   memcpy(mmat,mat,sizeof(mat));
   mat[0] = co*mmat[0] - si*mmat[6];
   mat[1] = co*mmat[1] - si*mmat[7];
   mat[2] = co*mmat[2] - si*mmat[8];
   mat[6] = si*mmat[0] + co*mmat[6];
   mat[7] = si*mmat[1] + co*mmat[7];
   mat[8] = si*mmat[2] + co*mmat[8];

   co=cos(roz); si=sin(roz);
   memcpy(mmat,mat,sizeof(mat));
   mat[0] = co*mmat[0] - si*mmat[3];
   mat[1] = co*mmat[1] - si*mmat[4];
   mat[2] = co*mmat[2] - si*mmat[5];
   mat[3] = si*mmat[0] + co*mmat[3];
   mat[4] = si*mmat[1] + co*mmat[4];
   mat[5] = si*mmat[2] + co*mmat[5];

   selw=gm_select_wires(it1,is1,it2,is2,&nselw);
   sels=gm_select_surfaces(it1,is1,it2,is2,&nsels);

   /* Important for NEC5 patch element numbers: cards such as RP store the
      generated patches in drawing order, but their NEC element numbering is
      column-major (N2 fastest).  When GM/GR duplicates surfaces, create the
      copies in NEC element order, not raw storage order, so the new copies
      continue numbering as NEC5GI does. */
   gm_sort_surfaces_by_nec_order(sels,nsels);

   if (nrpt==0) {
      for (k=0;k<nselw;k++) {
         w1=wires+selw[k];
         pointtransf(&w1->p0,&w1->p0,mat,xs,ys,zs);
         pointtransf(&w1->p1,&w1->p1,mat,xs,ys,zs);
         if (w1->itg>0) w1->itg+=itgi;
      }
      for (k=0;k<nsels;k++) {
         su1=surfaces+sels[k];
         pointtransf(&su1->p0,&su1->p0,mat,xs,ys,zs);
         pointtransf(&su1->p1,&su1->p1,mat,xs,ys,zs);
         pointtransf(&su1->p2,&su1->p2,mat,xs,ys,zs);
         pointtransf(&su1->p3,&su1->p3,mat,xs,ys,zs);
         pointtransf(&su1->pc,&su1->pc,mat,xs,ys,zs);
         pointtransf(&su1->pa,&su1->pa,mat,xs,ys,zs);
         if (su1->itg>0) su1->itg+=itgi;
      }
   } else {
      oldnumwires=numwires;
      oldnumsurfaces=numsurfaces;
      EXPAND_IF_NECESSARY(numwires+nselw*nrpt,maxwires,wires)
      EXPAND_IF_NECESSARY(numsurfaces+nsels*nrpt,maxsurfaces,surfaces)

      dst_base=numwires;
      for (r=0;r<nrpt;r++) {
         for (k=0;k<nselw;k++) {
            srcidx=(r==0) ? selw[k] : dst_base-nselw+k;
            dstidx=numwires++;
            w0=wires+srcidx; w1=wires+dstidx;
            pointtransf(&w0->p0,&w1->p0,mat,xs,ys,zs);
            pointtransf(&w0->p1,&w1->p1,mat,xs,ys,zs);
            w1->rad=w0->rad;
            w1->ns=w0->ns;
            if (w0->itg>0) w1->itg=w0->itg+itgi;
            else w1->itg=w0->itg;
            w1->abs=nextabs; nextabs+= (w1->ns>0 ? w1->ns : 1);
            w1->nec_elem=nextnecelem; nextnecelem += (w1->ns>0 ? w1->ns : 1);
            w1->dispnr=w0->dispnr;
         }
         dst_base=numwires;
      }

      dst_base=numsurfaces;
      for (r=0;r<nrpt;r++) {
         for (k=0;k<nsels;k++) {
            srcidx=(r==0) ? sels[k] : dst_base-nsels+k;
            dstidx=numsurfaces++;
            su0=surfaces+srcidx; su1=surfaces+dstidx;
            su1->type=su0->type;
            pointtransf(&su0->p0,&su1->p0,mat,xs,ys,zs);
            pointtransf(&su0->p1,&su1->p1,mat,xs,ys,zs);
            pointtransf(&su0->p2,&su1->p2,mat,xs,ys,zs);
            pointtransf(&su0->p3,&su1->p3,mat,xs,ys,zs);
            pointtransf(&su0->pc,&su1->pc,mat,xs,ys,zs);
            pointtransf(&su0->pa,&su1->pa,mat,xs,ys,zs);
            if (su0->itg>0) su1->itg=su0->itg+itgi;
            else su1->itg=su0->itg;
            /* GM/GR-generated patches are new NEC surface elements.
               Continue the global surface element numbering instead of
               showing the original card-local number or the patch tag. */
            su1->dispnr=dstidx+1;
            su1->nec_elem=nextnecelem++;
         }
         dst_base=numsurfaces;
      }
      (void)oldnumwires; (void)oldnumsurfaces;
   }

   if (selw) free(selw);
   if (sels) free(sels);
   return 0;
}

int read_nec_GR(char *s)    /* GR -> generate cylindrical structure */
{
   char gm[60];
   int n,inc;
   removecommas(s);
   if (sscanf(s,"GR%d%d",&inc,&n) != 2) return Err_scan;
   sprintf(gm,"GM %i %i 0 0 %g 0 0 0",inc,n-1,360./n);
   read_nec_GM(gm);           /* GR card is translated into equivalent GM card */
   return 0;
}

int read_nec_GE(char *s)      /* GE -> geometry end / ground flag */
{
   int gp1=0, gp2=0;
   double f1=0.0, f2=0.0, f3=0.0, f4=0.0, f5=0.0, f6=0.0;

   removecommas(s);
   /* For gefans, GE does not create geometry. We still parse and accept it
      so NEC5/NEC4 decks using GE are handled cleanly. Extra parameters are
      tolerated because NEC variants use them differently. */
   sscanf(s,"GE%d%d%lg%lg%lg%lg%lg%lg",&gp1,&gp2,&f1,&f2,&f3,&f4,&f5,&f6);
   return 0;
}

int read_nec_GN(char *s)      /* GN -> ground definition */
{
   int gtype=0;
   removecommas(s);
   if (sscanf(s,"GN%d",&gtype)>=1) {
      if (gtype!=-1) has_ground_plane=1;
   }
   return 0;
}

int read_nec_GS(char *s)      /* GS -> geometry scale */
{
   double a;
   Wire *w;
   Surface *su;
   int i;
   removecommas(s);
   if (sscanf(s,"GS%*d%*d%lg",&a) != 1) return Err_scan;
   for (i=0,w=wires;i<numwires;i++,w++) {
      w->p0.x*=a;
      w->p0.y*=a;
      w->p0.z*=a;
      w->p1.x*=a;
      w->p1.y*=a;
      w->p1.z*=a;
      w->rad*=a;
   }
   for (i=0,su=surfaces;i<numsurfaces;i++,su++) {
      su->p0.x*=a; su->p0.y*=a; su->p0.z*=a;
      su->p1.x*=a; su->p1.y*=a; su->p1.z*=a;
      su->p2.x*=a; su->p2.y*=a; su->p2.z*=a;
      su->p3.x*=a; su->p3.y*=a; su->p3.z*=a;
      su->pc.x*=a; su->pc.y*=a; su->pc.z*=a;
      su->pa.x*=a; su->pa.y*=a; su->pa.z*=a;
   }
   extr_str*=a;
   return 0;                               
}

int read_nec_GW(char *s)    /* GW -> straight wire */
{
   Wire *w;
   int i;
   EXPAND_IF_NECESSARY(numwires,maxwires,wires)
   w=wires+numwires++;
   removecommas(s);
   w->rad=0;
   i=sscanf(s,"GW%d%d%g%g%g%g%g%g%lg",&w->itg,&w->ns,&w->p0.x,&w->p0.y,&w->p0.z,&w->p1.x,&w->p1.y,&w->p1.z,&w->rad);
   if (i!=8 && i!=9) return Err_scan;  /* note: omitting the radius seems to be allowed, for tapered wires */
   w->abs=nextabs; nextabs+=w->ns;
   w->nec_elem=nextnecelem; nextnecelem += (w->ns>0 ? w->ns : 1);
   w->dispnr=1;
   updateextremes(&w->p0);
   updateextremes(&w->p1);
   return 0;
}

int read_nec_GX(char *s)     /* GX -> reflection in coordinate planes */
{
   int i,inc, err;
   removecommas(s);
   if (sscanf(s,"GX%d%d",&inc,&i) != 2) return Err_scan;
   if (i%10==1)      { err=reflect(2,inc); if (err) return err; inc*=2; }
   if ((i/10)%10==1) { err=reflect(1,inc); if (err) return err; inc*=2; }
   if ((i/100)==1) return reflect(0,inc);
   return 0;
}

int read_nec_SC(char *s)     /* SC -> continuation of SM, SP, or SC */
{
   Surface *su;
   int ns;
   Point p3;
   int n;

   if(lastCard[0]!='S'){ fprintf(stderr,"SC card not preceded by SM, SP, or SC.\n"); return Err_misc; }

   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces++;
   su->itg=pending_surface_tag;
   su->dispnr=0;
   su->nec_elem=nextnecelem++;
   removecommas(s);

   switch (lastCard[1]) {
      case 'M':
         if (sscanf(s,"SC%*i%*i%g%g%g",&su->p2.x,&su->p2.y,&su->p2.z) != 3) return Err_scan;
         updateextremes(&su->p2);
         su->pc=int3d(su->p0,su->p2,0.5);
         p3=int3d(su->p1,su->pc,2);
         updateextremes(&p3);
         out3d(su,0.05);
         su->type=SU_rect;
         break;
      case 'P':
         n=sscanf(s,"SC%*i%*i%g%g%g%g%g%g",&su->p2.x,&su->p2.y,&su->p2.z,&su->p3.x,&su->p3.y,&su->p3.z);
         if (n!=6 && n!=3) return Err_scan;
         updateextremes(&su->p2);
         switch (su->type) {
            case SU_rect:
               su->pc=int3d(su->p0,su->p2,0.5);
               su->p3=int3d(su->p1,su->pc,2);    // we don't really need su->p3 now, but do need it in case of continuation using more SC cards
               updateextremes(&su->p3);
               out3d(su,0.05);
               break;
            case SU_tri:
               su->pc=int3d(int3d(su->p0,su->p1,0.5),su->p2,1./3);
               out3d(su,0.05);
               break;
            case SU_quad:
               if (n!=6) return Err_scan;
               updateextremes(&su->p3);
               su->pc=int3d(int3d(su->p0,su->p1,0.5),int3d(su->p2,su->p3,0.5),0.5);
               out3d(su,0.05);
               break;
            default:
               fprintf(stderr,"SC card for surface type which is not rectangle/triangle/quadrilateral.\n"); return Err_misc; 
         }
         break;
      case 'C':
         n=sscanf(s,"SC%*i%d%g%g%g%g%g%g",&ns,&su->p2.x,&su->p2.y,&su->p2.z,&su->p3.x,&su->p3.y,&su->p3.z);
         if (n!=7 && n!=4) return Err_scan;
         Surface *suLast=surfaces+(numsurfaces-2);
         su->p0=suLast->p3;
         su->p1=suLast->p2;
         updateextremes(&su->p2);
         switch (ns) {
            case 1:
               su->type=SU_rect;
               su->pc=int3d(su->p0,su->p2,0.5);
               su->p3=int3d(su->p1,su->pc,2);
               updateextremes(&su->p3);
               out3d(su,0.05);
               break;
            case 3:
               if (n!=7) return Err_scan;
               su->type=SU_quad;
               updateextremes(&su->p3);
               su->pc=int3d(int3d(su->p0,su->p1,0.5),int3d(su->p2,su->p3,0.5),0.5);
               out3d(su,0.05);
               break;
            default:
               fprintf(stderr,"SC card specifying unsupported shape NS=%d.\n",ns); return Err_misc; 
         }
         break;
      default:
         fprintf(stderr,"SC card following card %c%c.\n",lastCard[0],lastCard[1]); return Err_misc; 
   }

   return 0;
}

int read_nec_SM(char *s)     /* SM -> multiple surface patch (shown as one large rectangular piece of surface) */
{
   Surface *su;
   int itg;
   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces;
   removecommas(s);
   if (sscanf(s,"SM%d%*i%g%g%g%g%g%g",&itg,&su->p0.x,&su->p0.y,&su->p0.z,&su->p1.x,&su->p1.y,&su->p1.z) !=7) return Err_scan;
   su->itg=itg;
   su->dispnr=0;
   su->nec_elem=0;
   pending_surface_tag=itg;
   updateextremes(&su->p0);
   updateextremes(&su->p1);
   return 0;
}

static Point sp_sphere_point(double xc,double yc,double zc,double rad,double th,double ph)
{
   Point p;
   double st=sin(th);
   p.x=xc + rad*st*cos(ph);
   p.y=yc + rad*st*sin(ph);
   p.z=zc + rad*cos(th);
   return p;
}

static void add_sp_triangle(int itg, int dispnr, Point p0, Point p1, Point p2)
{
   Surface *su;
   double ux,uy,uz,vx,vy,vz,nx,ny,nz;

   /* Avoid storing degenerate pole/seam triangles. */
   ux=p1.x-p0.x; uy=p1.y-p0.y; uz=p1.z-p0.z;
   vx=p2.x-p0.x; vy=p2.y-p0.y; vz=p2.z-p0.z;
   nx=uy*vz-uz*vy; ny=uz*vx-ux*vz; nz=ux*vy-uy*vx;
   if (nx*nx+ny*ny+nz*nz < 1e-20) return;

   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces++;
   su->type=SU_tri;
   su->itg=itg;
   su->dispnr=dispnr;
   su->nec_elem=nextnecelem++;
   su->p0=p0; su->p1=p1; su->p2=p2; su->p3=p2;
   su->pc=int3d(int3d(p0,p1,0.5),p2,1.0/3.0);
   out3d(su,0.05);
   updateextremes(&su->p0); updateextremes(&su->p1); updateextremes(&su->p2);
}

static void add_sp_quad_tris(int itg, int *elem, Point p00, Point p10, Point p11, Point p01, int diag)
{
   if (diag) {
      add_sp_triangle(itg,(*elem)++,p00,p10,p11);
      add_sp_triangle(itg,(*elem)++,p00,p11,p01);
   } else {
      add_sp_triangle(itg,(*elem)++,p00,p10,p01);
      add_sp_triangle(itg,(*elem)++,p10,p11,p01);
   }
}

static int sp_use_alt_diag(int ialt,int ith,int iph)
{
   switch (ialt & 3) {
      case 0: return 1;
      case 1: return 0;
      case 2: return ((ith+iph)&1)==0;
      default: return ((ith+iph)&1)!=0;
   }
}

static int read_nec_SP_sphere(int itg,int nth,int nph,int ialt,double xc,double yc,double zc,double rad,double th1,double th2,double ph1,double ph2)
{
   int ith,iph,elem;
   double dth,dph;

   if (nth<=0 || nph<=0 || rad<=0.0) return Err_misc;
   if (ialt<0 || ialt>3) ialt=0;

   th1*=M_PI/180.0; th2*=M_PI/180.0;
   ph1*=M_PI/180.0; ph2*=M_PI/180.0;
   dth=(th2-th1)/(double)nth;
   dph=(ph2-ph1)/(double)nph;
   elem=numsurfaces+1;

   for (ith=0; ith<nth; ith++) {
      double t0=th1 + dth*ith;
      double t1=th1 + dth*(ith+1);
      int at_north = fabs(sin(t0)) < 1e-12;
      int at_south = fabs(sin(t1)) < 1e-12;
      for (iph=0; iph<nph; iph++) {
         double p0a=ph1 + dph*iph;
         double p1a=ph1 + dph*(iph+1);
         Point p00=sp_sphere_point(xc,yc,zc,rad,t0,p0a);
         Point p10=sp_sphere_point(xc,yc,zc,rad,t0,p1a);
         Point p11=sp_sphere_point(xc,yc,zc,rad,t1,p1a);
         Point p01=sp_sphere_point(xc,yc,zc,rad,t1,p0a);

         if (at_north) {
            add_sp_triangle(itg,elem++,p00,p11,p01);
         } else if (at_south) {
            add_sp_triangle(itg,elem++,p00,p10,p11);
         } else {
            add_sp_quad_tris(itg,&elem,p00,p10,p11,p01,sp_use_alt_diag(ialt,ith,iph));
         }
      }
   }
   pending_surface_tag=itg;
   return 0;
}

int read_nec_SP(char *s)     /* SP -> NEC4 surface patch, or NEC5 sphere generator */
{
   Surface *su;
   int itg,ns;
   double x1,y1,z1,x2,y2,z2;
   double r;
   int itg5,nth,nph,ialt;
   double xc,yc,zc,rad,th1,th2,ph1,ph2;

   removecommas(s);

   /* NEC5 SP sphere generator:
      SP ITAG NTH NPH IALT X0 Y0 Z0 RAD TH1 TH2 PH1 PH2
      This intentionally has priority when the record is long enough and the
      third/fourth fields are valid integer sphere-grid fields.  It fixes the
      old behavior where the card was misread as an NEC4 SP patch with NS=16,
      producing "Unknown patch shape" and #Patches=0. */
   if (sscanf(s,"SP%d%d%d%d%lg%lg%lg%lg%lg%lg%lg%lg",
      &itg5,&nth,&nph,&ialt,&xc,&yc,&zc,&rad,&th1,&th2,&ph1,&ph2) == 12) {
      if (nth>0 && nph>0 && ialt>=0 && ialt<=3 && rad>0.0 && (nth>3 || nph>3))
         return read_nec_SP_sphere(itg5,nth,nph,ialt,xc,yc,zc,rad,th1,th2,ph1,ph2);
   }

   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces;
   su->type=SU_arb;
   if (sscanf(s,"SP%d%d%lg%lg%lg%lg%lg%lg",&itg,&ns,&x1,&y1,&z1,&x2,&y2,&z2) !=8) return Err_scan;
   su->itg=itg;
   su->dispnr=0;
   su->nec_elem=0;
   pending_surface_tag=itg;

   if (ns==0) {
      su->type=SU_arb;
      su->pc.x=x1; su->pc.y=y1; su->pc.z=z1;
      updateextremes(&su->pc);
      r=sqrt(z2/M_PI);
      x2*=M_PI/180; y2*=M_PI/180;
      su->p0.x = x1 - r*sin(y2);
      su->p0.y = y1 + r*cos(y2);
      su->p0.z = z1;
      su->p1.x = x1 - r*sin(x2)*cos(y2);
      su->p1.y = y1 - r*sin(x2)*sin(y2);
      su->p1.z = z1 + r*cos(x2);
      su->p2=int3d(su->p0,su->pc,2);
      out3d(su,0.1);
      su->nec_elem=nextnecelem++;
      ++numsurfaces;
      return 0;
   }

   switch (ns) {
      case 1:
         su->type=SU_rect;
         break;
      case 2:
         su->type=SU_tri;
         break;
      case 3:
         su->type=SU_quad;
         break;
      default:
         fprintf(stderr,"Unknown patch shape: NS=%i.\n",ns); return Err_misc;
   }
   su->p0.x=x1; su->p0.y=y1; su->p0.z=z1;
   su->p1.x=x2; su->p1.y=y2; su->p1.z=z2;
   updateextremes(&su->p0);
   updateextremes(&su->p1);
   return 0;
}



static void add_cy_triangle(int itg, int dispnr, Point p0, Point p1, Point p2)
{
   Surface *su;
   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces++;
   su->type=SU_tri;
   su->itg=itg;
   su->dispnr=dispnr;
   su->nec_elem=nextnecelem++;
   su->p0=p0; su->p1=p1; su->p2=p2; su->p3=p2;
   su->pc=int3d(int3d(p0,p1,0.5),p2,1.0/3.0);
   out3d(su,0.05);
   updateextremes(&su->p0); updateextremes(&su->p1); updateextremes(&su->p2);
}

static double cw_f1(double a,double x0,double H,double dz)
{
   return a*(cosh((H-x0)/a)-cosh((-x0)/a)) - dz;
}

static double cw_f2(double a,double x0,double r,double dzr)
{
   return a*(cosh((r-x0)/a)-cosh((-x0)/a)) - dzr;
}

static int solve_catenary_point(double H,double dz,double r,double dzr,double *a_out,double *x0_out)
{
   double a, x0;
   int it;

   if (H<=0) return 0;
   a = H;
   x0 = H/2.0;
   if (fabs(dzr - dz*(r/H)) > 1e-9) a = (H*H)/(8.0*fabs(dzr - dz*(r/H)) + 1e-9);
   if (a < H/1000.0) a = H/1000.0;
   if (a > H*1e6) a = H*1e6;

   for (it=0; it<80; it++) {
      double f1 = cw_f1(a,x0,H,dz);
      double f2 = cw_f2(a,x0,r,dzr);
      double da = a*1e-6 + 1e-8;
      double dx = H*1e-6 + 1e-8;
      double j11 = (cw_f1(a+da,x0,H,dz)-f1)/da;
      double j12 = (cw_f1(a,x0+dx,H,dz)-f1)/dx;
      double j21 = (cw_f2(a+da,x0,r,dzr)-f2)/da;
      double j22 = (cw_f2(a,x0+dx,r,dzr)-f2)/dx;
      double det = j11*j22 - j12*j21;
      double stepa, stepx;
      if (fabs(f1)+fabs(f2) < 1e-9*H) { *a_out=a; *x0_out=x0; return 1; }
      if (fabs(det) < 1e-20) break;
      stepa = (-f1*j22 + j12*f2)/det;
      stepx = (-j11*f2 + f1*j21)/det;
      if (fabs(stepa) > 0.5*a) stepa = (stepa>0?1:-1)*0.5*a;
      if (fabs(stepx) > H) stepx = (stepx>0?1:-1)*H;
      a += stepa;
      x0 += stepx;
      if (a < H/1e6) a = H/1e6;
      if (a > H*1e9) a = H*1e9;
   }
   return 0;
}

static int solve_catenary_length(double H,double dz,double S,double *a_out,double *x0_out)
{
   double a, lo, hi;
   double u, target;
   int it;

   if (H<=0 || S<=0 || S<=fabs(dz)) return 0;
   u = atanh(dz/S);
   target = S/cosh(u);
   lo = H/1e6;
   hi = H*1e6;
   for (it=0; it<200; it++) {
      a = 0.5*(lo+hi);
      {
         double val = 2.0*a*sinh(H/(2.0*a));
         if (fabs(val-target) < 1e-10*(1.0+target)) break;
         if (val > target) lo = a; else hi = a;
      }
   }
   a = 0.5*(lo+hi);
   *a_out = a;
   *x0_out = H/2.0 - a*u;
   return 1;
}

static int read_nec_CW(char *s)     /* CW -> catenary wire */
{
   int itg, ns, icat, k;
   double x1,y1,z1,x2,y2,z2,rad,rhm,zm;
   double dx,dy,H,dz,a,x0,c,S,sh0;
   Wire *w;

   removecommas(s);
   if (sscanf(s,"CW%d%d%lg%lg%lg%lg%lg%lg%lg%d%lg%lg",
      &itg,&ns,&x1,&y1,&z1,&x2,&y2,&z2,&rad,&icat,&rhm,&zm) != 12) return Err_scan;
   if (ns<1) return Err_misc;
   dx=x2-x1; dy=y2-y1; H=sqrt(dx*dx+dy*dy); dz=z2-z1;
   if (H<=0) {
      EXPAND_IF_NECESSARY(numwires,maxwires,wires)
      w=wires+numwires++;
      w->p0.x=x1; w->p0.y=y1; w->p0.z=z1;
      w->p1.x=x2; w->p1.y=y2; w->p1.z=z2;
      w->rad=rad; w->itg=itg; w->ns=ns; w->abs=nextabs; nextabs+=ns; w->nec_elem=nextnecelem; nextnecelem += ns; w->dispnr=1;
      updateextremes(&w->p0); updateextremes(&w->p1);
      return 0;
   }
   if (rhm<0) rhm=0;
   if (rhm>H) rhm=H;
   if (icat==1 || icat==2) {
      double zline = z1 + dz*(rhm/H);
      double dzr = (icat==1) ? (zm-z1) : (zline-zm-z1);
      if (!solve_catenary_point(H,dz,rhm,dzr,&a,&x0)) return Err_misc;
   } else if (icat==3) {
      if (!solve_catenary_length(H,dz,rhm,&a,&x0)) return Err_misc;
   } else return Err_misc;
   c = z1 - a*cosh((-x0)/a);
   sh0 = sinh((-x0)/a);
   S = a*(sinh((H-x0)/a) - sh0);

   for (k=0;k<ns;k++) {
      double s0 = S*k/ns;
      double s1 = S*(k+1)/ns;
      double xx0 = x0 + a*asinh(s0/a + sh0);
      double xx1 = x0 + a*asinh(s1/a + sh0);
      double zz0 = a*cosh((xx0-x0)/a) + c;
      double zz1 = a*cosh((xx1-x0)/a) + c;
      EXPAND_IF_NECESSARY(numwires,maxwires,wires)
      w=wires+numwires++;
      w->p0.x = x1 + (dx/H)*xx0;
      w->p0.y = y1 + (dy/H)*xx0;
      w->p0.z = zz0;
      w->p1.x = x1 + (dx/H)*xx1;
      w->p1.y = y1 + (dy/H)*xx1;
      w->p1.z = zz1;
      w->rad=rad;
      w->itg=itg;
      w->ns=- (k+1);
      w->abs=nextabs + k;
      w->nec_elem=nextnecelem + k;
      w->dispnr=(k==ns/2);
      updateextremes(&w->p0); updateextremes(&w->p1);
   }
   nextabs += ns;
   nextnecelem += ns;
   return 0;
}


static void add_cy_quad_tris(int itg, int *dispnr, Point p00, Point p10, Point p11, Point p01, int diag)
{
   if (diag) {
      add_cy_triangle(itg,(*dispnr)++,p00,p10,p11);
      add_cy_triangle(itg,(*dispnr)++,p00,p11,p01);
   } else {
      add_cy_triangle(itg,(*dispnr)++,p00,p10,p01);
      add_cy_triangle(itg,(*dispnr)++,p10,p11,p01);
   }
}

static int read_nec_CY(char *s)     /* CY -> cylinder/cone/disk with triangular patches */
{
   int itg,nphi,nz,ialt,ip,iz,diag,base,elem;
   double rad1,rad2,phi1,phi2,z1,z2;
   double a0,a1,r0,r1,zz0,zz1,tp0,tp1,tz0,tz1;
   Point p00,p10,p11,p01,pc;

   removecommas(s);
   if (sscanf(s,"CY%d%d%d%d%lg%lg%lg%lg%lg%lg",&itg,&nphi,&nz,&ialt,&rad1,&rad2,&phi1,&phi2,&z1,&z2) != 10) return Err_scan;
   if (nphi<=0 || nz<=0 || rad1<0.0 || rad2<0.0) return Err_misc;
   if (ialt<0 || ialt>3) ialt=0;

   phi1*=M_PI/180.0;
   phi2*=M_PI/180.0;
   base=numsurfaces;
   elem=base+1;

   /* Special handling for a flat disk/annulus at constant z. The NEC5 geometry
      viewer treats this as a true radial fan / annular strip rather than a
      stack of degenerate quads. */
   if (fabs(z2-z1) < 1e-12) {
      pc.x=pc.y=0.0; pc.z=z1;
      for (ip=0; ip<nphi; ip++) {
         tp0=(double)ip/(double)nphi;
         tp1=(double)(ip+1)/(double)nphi;
         a0=phi1 + (phi2-phi1)*tp0;
         a1=phi1 + (phi2-phi1)*tp1;

         p00.x=rad1*cos(a0); p00.y=rad1*sin(a0); p00.z=z1;
         p10.x=rad1*cos(a1); p10.y=rad1*sin(a1); p10.z=z1;
         p01.x=rad2*cos(a0); p01.y=rad2*sin(a0); p01.z=z1;
         p11.x=rad2*cos(a1); p11.y=rad2*sin(a1); p11.z=z1;

         /* Flat CY disk/annulus: use the same IALT convention as the
            unwrapped grid where 0/1 are the two uniform diagonals. */
         switch (ialt) {
            case 0: diag=1; break;
            case 1: diag=0; break;
            case 2: diag=((ip)&1)==0; break;
            default: diag=((ip)&1)!=0; break;
         }

         if (rad1<=1e-12) {
            add_cy_triangle(itg, elem++, pc, p11, p01);
         } else if (rad2<=1e-12) {
            add_cy_triangle(itg, elem++, p00, p10, pc);
         } else {
            add_cy_quad_tris(itg,&elem,p00,p10,p11,p01,diag);
         }
      }
      return 0;
   }

   for (iz=0; iz<nz; iz++) {
      tz0=(double)iz/(double)nz;
      tz1=(double)(iz+1)/(double)nz;
      zz0=z1 + (z2-z1)*tz0;
      zz1=z1 + (z2-z1)*tz1;
      r0=rad1 + (rad2-rad1)*tz0;
      r1=rad1 + (rad2-rad1)*tz1;

      for (ip=0; ip<nphi; ip++) {
         tp0=(double)ip/(double)nphi;
         tp1=(double)(ip+1)/(double)nphi;
         a0=phi1 + (phi2-phi1)*tp0;
         a1=phi1 + (phi2-phi1)*tp1;

         p00.x=r0*cos(a0); p00.y=r0*sin(a0); p00.z=zz0;
         p10.x=r0*cos(a1); p10.y=r0*sin(a1); p10.z=zz0;
         p11.x=r1*cos(a1); p11.y=r1*sin(a1); p11.z=zz1;
         p01.x=r1*cos(a0); p01.y=r1*sin(a0); p01.z=zz1;

         /* NEC-5 CY IALT follows Fig. 3 of the NEC-5 User Manual.
            IALT=0 and IALT=1 are the two uniform diagonal directions on
            the unwrapped cylinder/cone grid.  The previous implementation
            used a checkerboard for 0/1, which produced star-like nodes and
            did not match NEC5GI for IALT=0. */
         switch (ialt) {
            case 0: diag=1; break;                 /* uniform / */
            case 1: diag=0; break;                 /* uniform \ */
            case 2: diag=((ip+iz)&1)==0; break;    /* checkerboard */
            default: diag=((ip+iz)&1)!=0; break;   /* opposite checkerboard */
         }

         /* When one of the radii becomes zero, use a single fan triangle to the
            apex rather than splitting a degenerate quad into two triangles. */
         if (r0<=1e-12) {
            add_cy_triangle(itg, elem++, p00, p11, p01);
         } else if (r1<=1e-12) {
            add_cy_triangle(itg, elem++, p00, p10, p11);
         } else {
            add_cy_quad_tris(itg,&elem,p00,p10,p11,p01,diag);
         }
      }
   }
   return 0;
}
static int read_nec_CR(char *s)     /* CR -> cylinder on z axis with rectangular patches */
{
   int itg,nphi,nz;
   double rad,phi1,phi2,z1,z2;
   int ip,iz,base;

   removecommas(s);
   if (sscanf(s,"CR%d%d%d%lg%lg%lg%lg%lg",&itg,&nphi,&nz,&rad,&phi1,&phi2,&z1,&z2) != 8) return Err_scan;
   if (nphi<=0 || nz<=0 || rad<=0.0) return Err_misc;

   phi1*=M_PI/180.0;
   phi2*=M_PI/180.0;
   base=numsurfaces;

   for (iz=0; iz<nz; iz++) {
      double tz0=(double)iz/(double)nz;
      double tz1=(double)(iz+1)/(double)nz;
      double zz0=z1 + (z2-z1)*tz0;
      double zz1=z1 + (z2-z1)*tz1;
      for (ip=0; ip<nphi; ip++) {
         double tp0=(double)ip/(double)nphi;
         double tp1=(double)(ip+1)/(double)nphi;
         double a0=phi1 + (phi2-phi1)*tp0;
         double a1=phi1 + (phi2-phi1)*tp1;
         Surface *su;
         EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
         su=surfaces+numsurfaces++;
         su->type=SU_quad;
         su->itg=itg;
         su->dispnr=base + ip*nz + iz + 1;
         su->nec_elem=nextnecelem++;
         su->p0.x=rad*cos(a0); su->p0.y=rad*sin(a0); su->p0.z=zz0;
         su->p1.x=rad*cos(a1); su->p1.y=rad*sin(a1); su->p1.z=zz0;
         su->p2.x=rad*cos(a1); su->p2.y=rad*sin(a1); su->p2.z=zz1;
         su->p3.x=rad*cos(a0); su->p3.y=rad*sin(a0); su->p3.z=zz1;
         su->pc=int3d(int3d(su->p0,su->p1,0.5),int3d(su->p2,su->p3,0.5),0.5);
         out3d(su,0.05);
         updateextremes(&su->p0);
         updateextremes(&su->p1);
         updateextremes(&su->p2);
         updateextremes(&su->p3);
      }
   }
   return 0;
}
static int read_nec_RP(char *s)     /* RP -> rectangular plate with rectangular patches */
{
   int itg,n1,n2,i,j;
   Point v1,v2,v3,v4,a,b,bp,row0,row1,p00,p10,p11,p01;
   double aa,proj;
   double x1,y1,z1,x2,y2,z2,x3,y3,z3;
   Surface *su;
   int base;

   removecommas(s);
   if (sscanf(s,"RP%d%d%d%lg%lg%lg%lg%lg%lg%lg%lg%lg",
      &itg,&n1,&n2,&x1,&y1,&z1,&x2,&y2,&z2,&x3,&y3,&z3) != 12) return Err_scan;
   v1.x=x1; v1.y=y1; v1.z=z1;
   v2.x=x2; v2.y=y2; v2.z=z2;
   v3.x=x3; v3.y=y3; v3.z=z3;
   if (n1<=0 || n2<=0) return Err_scan;

   a.x=v2.x-v1.x; a.y=v2.y-v1.y; a.z=v2.z-v1.z;
   b.x=v3.x-v2.x; b.y=v3.y-v2.y; b.z=v3.z-v2.z;
   aa=a.x*a.x+a.y*a.y+a.z*a.z;
   if (aa<=0.0) return Err_misc;

   /* Force a right angle at V2 by removing the component of (V2,V3) parallel to (V1,V2). */
   proj=(a.x*b.x+a.y*b.y+a.z*b.z)/aa;
   bp.x=b.x-proj*a.x;
   bp.y=b.y-proj*a.y;
   bp.z=b.z-proj*a.z;
   v3.x=v2.x+bp.x; v3.y=v2.y+bp.y; v3.z=v2.z+bp.z;
   v4.x=v1.x+bp.x; v4.y=v1.y+bp.y; v4.z=v1.z+bp.z;

   /* NEC5 patch element numbers are global over all surface elements.
      Inside one RP card, N2 runs fastest. */
   base=numsurfaces;

   for (j=0;j<n2;j++) {
      row0=int3d(v1,v4,(double)j/n2);
      row1=int3d(v1,v4,(double)(j+1)/n2);
      for (i=0;i<n1;i++) {
         EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
         su=surfaces+numsurfaces++;
         su->type=SU_quad;
         su->itg=itg;
         su->dispnr=base+i*n2+j+1;  /* card-local drawing label; NEC global id is nec_elem */
         su->nec_elem=nextnecelem++;
         p00=int3d(row0,int3d(v2,v3,(double)j/n2),(double)i/n1);
         p10=int3d(row0,int3d(v2,v3,(double)j/n2),(double)(i+1)/n1);
         p01=int3d(row1,int3d(v2,v3,(double)(j+1)/n2),(double)i/n1);
         p11=int3d(row1,int3d(v2,v3,(double)(j+1)/n2),(double)(i+1)/n1);
         su->p0=p00; su->p1=p10; su->p2=p11; su->p3=p01;
         su->pc=int3d(int3d(su->p0,su->p1,0.5),int3d(su->p3,su->p2,0.5),0.5);
         out3d(su,0.05);
         updateextremes(&su->p0); updateextremes(&su->p1); updateextremes(&su->p2); updateextremes(&su->p3);
      }
   }
   return 0;
}


static void add_st_triangle(int itg, int dispnr, Point p0, Point p1, Point p2)
{
   Surface *su;
   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces++;
   su->type=SU_tri;
   su->itg=itg;
   su->dispnr=dispnr;
   su->nec_elem=nextnecelem++;
   su->p0=p0; su->p1=p1; su->p2=p2; su->p3=p2;
   su->pc=int3d(int3d(p0,p1,0.5),p2,1.0/3.0);
   out3d(su,0.05);
   updateextremes(&su->p0); updateextremes(&su->p1); updateextremes(&su->p2);
}

static int read_nec_ST(char *s)     /* ST -> surface edge transition */
{
   int itg,n1,n2,i,j;
   double x1,y1,z1,x2,y2,z2,x3,y3,z3,x4,y4,z4;
   Point *a,*b;
   Point v1,v2,v3,v4;
   int base, elem;

   removecommas(s);
   if (sscanf(s,"ST%d%d%d%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg",
      &itg,&n1,&n2,&x1,&y1,&z1,&x2,&y2,&z2,&x3,&y3,&z3,&x4,&y4,&z4) != 15) return Err_scan;
   if (n1<=0 || n2<=0) return Err_scan;

   v1.x=x1; v1.y=y1; v1.z=z1;
   v2.x=x2; v2.y=y2; v2.z=z2;
   v3.x=x3; v3.y=y3; v3.z=z3;
   v4.x=x4; v4.y=y4; v4.z=z4;

   a=(Point *)mymalloc((n1+1)*sizeof(Point));
   b=(Point *)mymalloc((n2+1)*sizeof(Point));
   for (i=0;i<=n1;i++) a[i]=int3d(v1,v2,(double)i/n1);
   /* NEC-5 ST uses the boundary order V1->V2->V3->V4.
      The transition is one element wide between the opposite edges
      (V1,V2) and (V3,V4), so the second edge must be traversed
      from V4 to V3.  This aligns a[0]=V1 with b[0]=V4 and
      a[N1]=V2 with b[N2]=V3.  Traversing V3->V4 mirrors/crosses
      the strip and gives the wrong NEC5GI topology. */
   for (j=0;j<=n2;j++) b[j]=int3d(v4,v3,(double)j/n2);

   base = numsurfaces;
   elem = 1;

   i=j=0;
   while (i<n1 || j<n2) {
      if (i<n1 && j<n2) {
         double d1,d2;
         d1=(a[i+1].x-b[j].x)*(a[i+1].x-b[j].x)+(a[i+1].y-b[j].y)*(a[i+1].y-b[j].y)+(a[i+1].z-b[j].z)*(a[i+1].z-b[j].z);
         d2=(a[i].x-b[j+1].x)*(a[i].x-b[j+1].x)+(a[i].y-b[j+1].y)*(a[i].y-b[j+1].y)+(a[i].z-b[j+1].z)*(a[i].z-b[j+1].z);
         if (d1<=d2) {
            add_st_triangle(itg,base+elem++,a[i],a[i+1],b[j]);
            i++;
         } else {
            add_st_triangle(itg,base+elem++,a[i],b[j+1],b[j]);
            j++;
         }
      } else if (i<n1) {
         add_st_triangle(itg,base+elem++,a[i],a[i+1],b[j]);
         i++;
      } else {
         add_st_triangle(itg,base+elem++,a[i],b[j+1],b[j]);
         j++;
      }
   }

   free(a);
   free(b);
   return 0;
}


static void add_qp_triangle(int itg, int dispnr, Point p0, Point p1, Point p2)
{
   Surface *su;
   EXPAND_IF_NECESSARY(numsurfaces,maxsurfaces,surfaces)
   su=surfaces+numsurfaces++;
   su->type=SU_tri;
   su->itg=itg;
   su->dispnr=dispnr;
   su->nec_elem=nextnecelem++;
   su->p0=p0; su->p1=p1; su->p2=p2; su->p3=p2;
   su->pc=int3d(int3d(p0,p1,0.5),p2,1.0/3.0);
   out3d(su,0.05);
   updateextremes(&su->p0); updateextremes(&su->p1); updateextremes(&su->p2);
}

static int qp_use_alt_diag(int ialt,int i,int j)
{
   /* NEC-5 QP IALT follows Fig. 4 of the NEC-5 User Manual.

      The return value selects the diagonal used below:
        1 -> p00--p11  (V1-to-V3 direction inside each sub-cell)
        0 -> p10--p01  (V2-to-V4 direction inside each sub-cell)

      IALT=0 and IALT=1 are NOT checkerboards; they are the two uniform
      diagonal directions.  IALT=2 alternates by the N1 direction, while
      IALT=3 alternates by the N2 direction.

      In NEC5GI/NEC-5 the alternating variants are striped patterns:
      IALT=2 and IALT=3 are the two checkerboard patterns shown in
      NEC5GI/Fig. 4.  They alternate on both subdivision indices. */
   switch (ialt & 3) {
      case 0: return 1;              /* uniform /  */
      case 1: return 0;              /* uniform \\  */
      case 2: return ((i + j) & 1) == 0;   /* checkerboard, starts like IALT=0 at V1 */
      default: return ((i + j) & 1) != 0;  /* checkerboard, opposite phase */
   }
}

static int read_nec_QP(char *s)     /* QP -> quadrilateral plate with triangular patches */
{
   int itg,n1,n2,ialt,i,j;
   int base;
   double x1,y1,z1,x2,y2,z2,x3,y3,z3,x4,y4,z4;
   Point v1,v2,v3,v4;

   removecommas(s);
   if (sscanf(s,"QP%d%d%d%d%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg",
      &itg,&n1,&n2,&ialt,&x1,&y1,&z1,&x2,&y2,&z2,&x3,&y3,&z3,&x4,&y4,&z4) != 16) return Err_scan;
   if (n1<=0 || n2<=0 || ialt<0 || ialt>3) return Err_scan;

   v1.x=x1; v1.y=y1; v1.z=z1;
   v2.x=x2; v2.y=y2; v2.z=z2;
   v3.x=x3; v3.y=y3; v3.z=z3;
   v4.x=x4; v4.y=y4; v4.z=z4;

   /* NEC5 patch element numbers are global over all surface elements.
      QP creates two triangular elements per N1/N2 cell.  As with RP,
      the N2 index runs fastest; IALT only changes which diagonal is
      used and therefore which two physical triangles get the two
      consecutive element numbers inside that cell. */
   base=numsurfaces;

   for (j=0;j<n2;j++) {
      double tj0=(double)j/n2, tj1=(double)(j+1)/n2;
      Point l0=int3d(v1,v4,tj0), r0=int3d(v2,v3,tj0);
      Point l1=int3d(v1,v4,tj1), r1=int3d(v2,v3,tj1);
      for (i=0;i<n1;i++) {
         Point p00=int3d(l0,r0,(double)i/n1);
         Point p10=int3d(l0,r0,(double)(i+1)/n1);
         Point p01=int3d(l1,r1,(double)i/n1);
         Point p11=int3d(l1,r1,(double)(i+1)/n1);
         int elem1=base + 2*(i*n2+j) + 1;
         int elem2=elem1 + 1;
         if (qp_use_alt_diag(ialt,i,j)) {
            add_qp_triangle(itg,elem1,p00,p10,p11);
            add_qp_triangle(itg,elem2,p00,p11,p01);
         } else {
            add_qp_triangle(itg,elem1,p00,p10,p01);
            add_qp_triangle(itg,elem2,p10,p11,p01);
         }
      }
   }
   return 0;
}

void read_nec_input(FILE *f)               /* read the input file, and update the arrays of wires and surfaces accordingly */
{
   char s[512], sexp[1024], seval[1024];
   int err;
   int last_was_NT_or_TL=0;
   int after_ge=0;

   nextabs=1;
   nextnecelem=1;
   numpadefs=0;
   pending_surface_tag=0;
   lastCard[0]=lastCard[1]=0;
   fgets(s,sizeof(s),f);
   while (!feof(f) && (s[0]!='E' || s[1]!='N')) {
      if (!preprocess_4nec2_comment_for_view(s)) {
         fgets(s,sizeof(s),f);
         continue;
      }
      s[0]=toupper((unsigned char)s[0]);
      s[1]=toupper((unsigned char)s[1]);
      if (s[0]=='E' && s[1]=='N') break;
      if ((s[0]=='P' && s[1]=='A') || (s[0]=='S' && s[1]=='Y')) {
         err=read_nec_PA(s);
         if (err==Err_misc) fprintf(stderr,"Undefined parameter in %c%c card: %s\n",s[0],s[1],s);
         else if (err==Err_scan) fprintf(stderr,"Error in parameters: %s\n",s);
         lastCard[0]=s[0];
         lastCard[1]=s[1];
         fgets(s,sizeof(s),f);
         continue;
      }

      /* Expand PA/SY symbols only after the two-character NEC mnemonic.
         Otherwise a 4nec2 variable can accidentally shadow a card name;
         e.g. "SY Ld=6" made the later "LD ..." card become "6 ...",
         so the load was silently not parsed/displayed. */
      if (strlen(s)>=2) {
         sexp[0]=s[0];
         sexp[1]=s[1];
         pa_expand_line(sexp+2,sizeof(sexp)-2,s+2);
      } else {
         pa_expand_line(sexp,sizeof(sexp),s);
      }
      pa_eval_numeric_fields(seval,sizeof(seval),sexp);
      strncpy(s,seval,sizeof(s)-1);
      s[sizeof(s)-1]=0;
      s[0]=toupper((unsigned char)s[0]);
      s[1]=toupper((unsigned char)s[1]);
      err=0;
      switch (s[0]) {
         case 'C':
            if (s[1]=='M') err=read_nec_CM(s);
            else if (s[1]=='R') err=read_nec_CR(s);
            else if (s[1]=='Y') err=read_nec_CY(s);
            else if (s[1]=='W') err=read_nec_CW(s);
            break;
         case 'E': 
            if (s[1]=='X') err=read_nec_EX(s);
            break;
         case 'G': 
            switch (s[1]) {
               case 'A': err=read_nec_GA(s); break;
               case 'C': err=read_nec_GC(s); break;
               case 'E': err=read_nec_GE(s); after_ge=1; break;
               case 'H': err=read_nec_GH(s); break;
               case 'M': err=read_nec_GM(s); break;
               case 'N': err=read_nec_GN(s); break;
               case 'R': err=read_nec_GR(s); break;
               case 'W': err=read_nec_GW(s); break;
               case 'X': err=read_nec_GX(s); break;
               case 'S': err=read_nec_GS(s); break;
               case 'F':
                  fprintf(stderr,"Warning: unhandled cardtype in %s",s);
                  break;
            }
            break;
         case 'L': 
            if (s[1]=='D') err=read_nec_LD(s);
            break;
         case 'M': 
            switch (s[1]) {
               case 'M':
               case 'E':
                  printf("%s",s);
                  break;
            }
            break;
         case 'Q': 
            if (s[1]=='P') err=read_nec_QP(s);
            break;
         case 'R': 
            /* Distinguish NEC geometry card RP (rectangular patch) from the
               standard radiation-pattern request card RP.  The geometry RP
               appears before GE; after GE, treat RP as a simulation/control
               card and do not try to parse it as a patch. */
            if (s[1]=='P' && !after_ge) err=read_nec_RP(s);
            break;
         case 'N': 
            if (s[1]=='T') {
               if (!last_was_NT_or_TL) numnetws=0;
               err=read_nec_NT(s);
               last_was_NT_or_TL=1;
            } else if (s[1]=='L') {
               err=read_nec_NL(s);
            }
            break;
         case 'S':
            switch (s[1]) {
               case 'C': err=read_nec_SC(s); break;
               case 'M': err=read_nec_SM(s); break;
               case 'P': err=read_nec_SP(s); break;
               case 'T': err=read_nec_ST(s); break;
               case 'Y': err=read_nec_PA(s); break;
            }
            break;
         case 'T': 
            if (s[1]=='L') {
               if (!last_was_NT_or_TL) numnetws=0;
               err=read_nec_TL(s);
               last_was_NT_or_TL=1;
            }
            break;
      }
      switch (err) {
         case Err_scan: fprintf(stderr,"Error in parameters: %s\n",s); break;
         case Err_nwires: fprintf(stderr,"Too many wires.\n"); break;
         case Err_nsurfaces: fprintf(stderr,"Too many surfaces.\n"); break;
         case Err_nexcis: fprintf(stderr,"Too many excitations.\n"); break;
         case Err_nloads: fprintf(stderr,"Too many loads.\n"); break;
         case Err_nnetws: fprintf(stderr,"Too many networks and/or transmission lines.\n"); break;
      }
      lastCard[0]=s[0];
      lastCard[1]=s[1];
      fgets(s,sizeof(s),f);
   }
   extr = extr_str;
}


