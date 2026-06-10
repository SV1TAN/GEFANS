/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  This module parses NEC2's output.
 *  Furthermore, it contains some functions for later processing of this
 *  data.
 */


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include <ctype.h>

#include "gefans.h"
extern int current_read_out_index;
extern double current_read_sweep_value;
extern int current_read_has_sweep_value;
extern char current_read_sweep_var[64];
extern char current_read_sweep_label[128];


static int parse_radiation_pattern_line(char *s,double *theta,double *phi,float *db,float *axial,float *tilt,char *polsense,float *etheta,float *ephi);

double globalmaxdb=-1e30;


static int contains_nocase(const char *haystack,const char *needle)
{
   size_t nlen;
   if (!haystack || !needle) return 0;
   nlen=strlen(needle);
   if (nlen==0) return 1;
   for (; *haystack; haystack++) {
      size_t i;
      for (i=0; i<nlen; i++) {
         unsigned char a=(unsigned char)haystack[i];
         unsigned char b=(unsigned char)needle[i];
         if (!a) return 0;
         if (tolower(a)!=tolower(b)) break;
      }
      if (i==nlen) return 1;
   }
   return 0;
}




static int parse_numeric_fields(const char *s, double *v, int maxv)
{
   int n=0;
   char *endp;
   while (*s) {
      double x;
      while (*s && isspace((unsigned char)*s)) s++;
      if (!*s) break;
      x=strtod(s,&endp);
      if (endp==s) break;
      if (n<maxv) v[n]=x;
      n++;
      s=endp;
   }
   return n;
}

static int parse_antenna_input_impedance_line(const char *s, double *zr, double *zi)
{
   double v[16];
   int n=parse_numeric_fields(s,v,16);
   if (n==12) {
      *zr=v[7];
      *zi=v[8];
      return 1;
   }
   if (n==11) {
      *zr=v[6];
      *zi=v[7];
      return 1;
   }
   return 0;
}

static double tri_area_pts(Point a,Point b,Point c)
{
   double ux=b.x-a.x, uy=b.y-a.y, uz=b.z-a.z;
   double vx=c.x-a.x, vy=c.y-a.y, vz=c.z-a.z;
   double cx=uy*vz-uz*vy;
   double cy=uz*vx-ux*vz;
   double cz=ux*vy-uy*vx;
   return 0.5*sqrt(cx*cx+cy*cy+cz*cz);
}

static Currents *build_currents_from_input_geometry(void)
{
   Currents *cu;
   int i,j;
   cu=mymalloc(sizeof(Currents));
   memset(cu,0,sizeof(*cu));
   cu->maxseg=numwires+numsurfaces+16;
   cu->s=mymalloc(cu->maxseg*sizeof(*(cu->s)));

   for (i=0;i<numwires;i++) {
      Wire *w=&wires[i];
      int ns = (w->ns>0)? w->ns : 1;
      for (j=0;j<ns;j++) {
         double t0=(double)j/ns, t1=(double)(j+1)/ns;
         double dx,dy,dz,l,alpha,beta;
         Segcur *se;
         EXPAND_IF_NECESSARY(cu->numseg,cu->maxseg,cu->s)
         se=&cu->s[cu->numseg++];
         memset(se,0,sizeof(*se));
         se->nec_elem = (w->nec_elem>0) ? (w->nec_elem + j) : (w->abs + j);
         se->p0.x=w->p0.x + (w->p1.x-w->p0.x)*t0;
         se->p0.y=w->p0.y + (w->p1.y-w->p0.y)*t0;
         se->p0.z=w->p0.z + (w->p1.z-w->p0.z)*t0;
         se->p1.x=w->p0.x + (w->p1.x-w->p0.x)*t1;
         se->p1.y=w->p0.y + (w->p1.y-w->p0.y)*t1;
         se->p1.z=w->p0.z + (w->p1.z-w->p0.z)*t1;
         se->c.x=(se->p0.x+se->p1.x)/2;
         se->c.y=(se->p0.y+se->p1.y)/2;
         se->c.z=(se->p0.z+se->p1.z)/2;
         updateextremes(&se->c);
         dx=se->p1.x-se->p0.x; dy=se->p1.y-se->p0.y; dz=se->p1.z-se->p0.z;
         l=sqrt(dx*dx+dy*dy+dz*dz);
         if (l<=0) l=1;
         se->re[0]=dx/l; se->re[1]=dy/l; se->re[2]=dz/l;
         alpha=asin(dz/l);
         beta=atan2(dy,dx);
         if (cos(alpha)==0) {
            se->q0[0]=1; se->q0[1]=0; se->q0[2]=0;
            se->q1[0]=0; se->q1[1]=1; se->q1[2]=0;
         } else {
            se->q0[0]=sin(alpha)*cos(beta); se->q0[1]=sin(alpha)*sin(beta); se->q0[2]=-cos(alpha);
            se->q1[0]=sin(beta); se->q1[1]=-cos(beta); se->q1[2]=0;
         }
         se->qre=se->qim=0;
      }
   }
   cu->numrealseg=cu->numseg;

   for (i=0;i<numsurfaces;i++) {
      Surface *su=&surfaces[i];
      Segcur *se;
      double area=0;
      EXPAND_IF_NECESSARY(cu->numseg,cu->maxseg,cu->s)
      se=&cu->s[cu->numseg++];
      memset(se,0,sizeof(*se));
      se->nec_elem = (su->nec_elem>0) ? su->nec_elem : ((su->dispnr>0) ? su->dispnr : (i+1));
      se->c=su->pc;
      updateextremes(&se->c);
      switch (su->type) {
         case SU_tri:
            area=tri_area_pts(su->p0,su->p1,su->p2);
            break;
         case SU_quad:
            area=tri_area_pts(su->p0,su->p1,su->p2)+tri_area_pts(su->p0,su->p2,su->p3);
            break;
         default:
            area=tri_area_pts(su->p0,su->p1,su->pc)+tri_area_pts(su->p1,su->p2,su->pc)+tri_area_pts(su->p2,su->p3,su->pc)+tri_area_pts(su->p3,su->p0,su->pc);
            break;
      }
      se->area=area;
   }
   cu->numanimseg=cu->numseg;
   return cu;
}

void calcswr(NECoutput *ne)
{
   double zr,zi,gamma,den;
   zr=ne->d[neco_zr];
   zi=ne->d[neco_zi];
   den=(zr+r0)*(zr+r0) + zi*zi;
   if (den<=0.0) {
      ne->d[neco_swr]=DBL_MAX;
      return;
   }
   gamma = sqrt( ( (zr-r0)*(zr-r0) + zi*zi )/den );
   if (gamma>=1.0) ne->d[neco_swr]=DBL_MAX;
   else ne->d[neco_swr] = (1+gamma)/(1-gamma);
}

void calc_realized_gain(NECoutput *ne)
{
   double zr,zi,den,gamma2,eff,loss;
   if (!ne) return;
   zr=ne->d[neco_zr];
   zi=ne->d[neco_zi];
   den=(zr+r0)*(zr+r0) + zi*zi;
   loss=200.0;
   if (den>0.0) {
      gamma2=((zr-r0)*(zr-r0) + zi*zi)/den;
      if (gamma2<0.0) gamma2=0.0;
      if (gamma2<1.0) {
         eff=1.0-gamma2;
         if (eff>1.0e-20) loss=-10.0*log10(eff);
      }
   }
   ne->d[neco_mismatch_loss]=loss;
   if (ne->d[neco_maxgain]>-DBL_MAX/4.0 && loss<199.0) ne->d[neco_realized_maxgain]=ne->d[neco_maxgain]-loss;
   else ne->d[neco_realized_maxgain]=-DBL_MAX;
}


void calcphiabs(NECoutput *ne)
{
   double zr,zi;
   zr=ne->d[neco_zr];
   zi=ne->d[neco_zi];
   ne->d[neco_zabs] = sqrt(zr*zr + zi*zi);
   ne->d[neco_zphi] = 180 * M_1_PI * atan2(zi, zr);
}

void set_vi_source_for_ne(NECoutput *ne)
{
   int idx;
   if (!ne) return;
   if (ne->num_vi_sources<=0) {
      ne->d[neco_zr]=0;
      ne->d[neco_zi]=0;
      ne->d[neco_swr]=0;
      ne->d[neco_mismatch_loss]=0;
      ne->d[neco_realized_maxgain]=-DBL_MAX;
      ne->d[neco_zphi]=0;
      ne->d[neco_zabs]=0;
      return;
   }
   idx=vi_source_sel;
   if (idx<0) idx=0;
   if (idx>=ne->num_vi_sources) idx=ne->num_vi_sources-1;
   ne->d[neco_zr]=ne->vi_zr[idx];
   ne->d[neco_zi]=ne->vi_zi[idx];
   calcswr(ne);
   calcphiabs(ne);
   calc_realized_gain(ne);
}

void update_vi_source_selection(void)
{
   int i;
   for (i=0;i<numneco;i++) set_vi_source_for_ne(neco+i);
}

void *mymalloc(size_t n)
{
   void *p;
   p=malloc(n);
   if (p==NULL) { fprintf(stderr,"Out of memory\n"); exit(1); }
   return p;
}

void *myrealloc(void *p,size_t n)
{
   p=realloc(p,n);
   if (p==NULL) { fprintf(stderr,"Out of memory\n"); exit(1); }
   return p;
}


double calc_polfactor(int pol,Gain *g)
{
   /* note: for efficiency reasons, these formulas are also in update_maxgains() */
   double a,b,f;
   switch (pol) {
      case POLhor:
         a=g->axial*g->axial;
         b=sin(g->tilt);
         f=(a+(1-a)*b*b)/(1+a);
         break;
      case POLvert:
         a=g->axial*g->axial;
         b=cos(g->tilt);
         f=(a+(1-a)*b*b)/(1+a);
         break;
      case POLlhcp:
         a=g->axial*g->axial;
         f=(1+2*g->axial+a)/2/(1+a);
         break;
      case POLrhcp:
         a=g->axial*g->axial;
         f=(1-2*g->axial+a)/2/(1+a);
         break;
      default: f=1; /* POLnone, POLcolour */
   }
   return f;
}

void update_maxgains(Gain *g,NECoutput *ne,double phi,double theta)
{
   double f;
   double a,b;

   if (g->total > ne->d[neco_maxgain]) {
      ne->d[neco_maxgain]=g->total;
      ne->d[neco_phi]=phi;
      ne->d[neco_theta]=theta;
   }

   a=g->axial*g->axial;

   f=(1+2*g->axial+a)/2/(1+a);
   f=g->total+10*log10(f);
   if (f > ne->d[neco_maxgain_lhcp]) {
      ne->d[neco_maxgain_lhcp]=f;
      ne->d[neco_phi_lhcp]=phi;
      ne->d[neco_theta_lhcp]=theta;
   }

   f=(1-2*g->axial+a)/2/(1+a);
   f=g->total+10*log10(f);
   if (f > ne->d[neco_maxgain_rhcp]) {
      ne->d[neco_maxgain_rhcp]=f;
      ne->d[neco_phi_rhcp]=phi;
      ne->d[neco_theta_rhcp]=theta;
   }

   b=sin(g->tilt);
   f=(a+(1-a)*b*b)/(1+a);
   f=g->total+10*log10(f);
   if (f > ne->d[neco_maxgain_hor]) {
      ne->d[neco_maxgain_hor]=f;
      ne->d[neco_phi_hor]=phi;
      ne->d[neco_theta_hor]=theta;
   }

   b=cos(g->tilt);
   f=(a+(1-a)*b*b)/(1+a);
   f=g->total+10*log10(f);
   if (f > ne->d[neco_maxgain_vert]) {
      ne->d[neco_maxgain_vert]=f;
      ne->d[neco_phi_vert]=phi;
      ne->d[neco_theta_vert]=theta;
   }
}

void find_fb(NECoutput *ne,Radpattern *r)
{
   int i,j,k;
   double theta,phi;

   theta=ne->d[neco_theta]*M_PI/180;
   phi=ne->d[neco_phi]*M_PI/180;
   for (k=POLnone;k<=POLrhcp;k++) {

      for (i=0;i<r->numtheta;i++) {
         double d;
         d = fmod(fabs(r->gtheta[i]+theta),2*M_PI);
         if (fabs(d-M_PI) < 0.00001) break;
      }
      for (j=0;j<r->numphi;j++) {
         double d;
         d = fmod(fabs(r->gphi[j]-phi),2*M_PI);
         if (fabs(d-M_PI) < 0.00001) break;
      }

      if (k==POLnone) {
         if (i<r->numtheta && j<r->numphi)
            ne->d[neco_fb] = ne->d[neco_maxgain] - r->gain[j][i].total;
         else
            ne->d[neco_fb] = -DBL_MAX;
      } else {
         if (i<r->numtheta && j<r->numphi) {
            double f;
            Gain *g=&r->gain[j][i];
            ne->d[Neco_gsize*k+Neco_polfb2] = ne->d[Neco_gsize*k+Neco_polgain] - g->total;
            f=calc_polfactor(k,g);
            ne->d[Neco_gsize*k+Neco_polfb1] = ne->d[Neco_gsize*k+Neco_polgain] - r->gain[j][i].total + 10*log10(f);
         }
         else {
            ne->d[Neco_gsize*k+Neco_polfb1] = -DBL_MAX;
            ne->d[Neco_gsize*k+Neco_polfb2] = -DBL_MAX;
         }
      }

      if (k<POLrhcp) {
         // load theta and phi relevant for next iteration, but skip in last iteration to avoid reading beyond end of array
         theta=ne->d[Neco_gsize*(k+1)+Neco_poltheta]*M_PI/180;
         phi=ne->d[Neco_gsize*(k+1)+Neco_polphi]*M_PI/180;
      }
   }
}


void read_nec_output_rad(FILE *f,NECoutput *ne)           /* tries to read (far field) radiation pattern data from f */
{
   char s[200];
   double phi,theta;
   float db,axial,tilt;
   float etmag,epmag;
   char polsense;
   int i;
   int end=0;
   int maxthetas, maxphis;
   Radpattern *r;

   /* Some versions of NEC output extraneous data after "RADIATION PATTERNS" before the actual data
    * and column labels (e.g. RANGE = and EXP (-JKR) values ).  Discard until
    * the true bottom of the column labels (look for DB) */
   do fgets(s,200,f);  while (!feof(f) && !strstr(s,"DB"));
   if (feof(f)) return;

   /* allocate some memory; several of these arrays may need to be reallocated later on, if it turns out that their initial size is too small */
   r=mymalloc(sizeof(Radpattern));
   maxphis=128;
   r->gain=mymalloc(maxphis*sizeof(Gain*));
   r->gphi=mymalloc(maxphis*sizeof(double));

   /* read the first actual radiation-data row. Be tolerant here: after the
      DB heading some NEC variants still emit one or more non-numeric or
      otherwise non-parseable lines (units, page decorations, blank lines).
      Skip until we find the first line that really parses. */
   while (1) {
      if (!fgets(s,200,f)) return;
      removecommas(s);
      if (parse_radiation_pattern_line(s,&theta,&phi,&db,&axial,&tilt,&polsense,&etmag,&epmag)) break;
      if (strstr(s,"FREQUENCY") || strstr(s,"ANTENNA INPUT PARAMETERS")
            || strstr(s,"NEAR ELECTRIC FIELDS") || strstr(s,"NEAR MAGNETIC FIELDS")
            || strstr(s,"RADIATION PATTERNS")) return;
   }
   r->gphi[0]=phi;
   r->numphi=1;
   r->numtheta=0;
   maxthetas=16;
   r->gtheta=mymalloc(maxthetas*sizeof(double));
   r->gain[0]=mymalloc(maxthetas*sizeof(Gain));
   do {
      Gain *g;
      if (r->numtheta>=maxthetas) {
         maxthetas*=2;
         r->gtheta=myrealloc(r->gtheta,maxthetas*sizeof(double));
         r->gain[0]=myrealloc(r->gain[0],maxthetas*sizeof(Gain));
      }
      g=&r->gain[r->numphi-1][r->numtheta];
      g->total=db;
      g->tilt=tilt*M_PI/180;
      if (polsense=='R') axial=-axial;
      g->axial=axial;
      g->etheta=etmag;
      g->ephi=epmag;
      update_maxgains(g,ne,phi,theta);
      r->gtheta[r->numtheta++]=theta*M_PI/180;
      fgets(s,200,f);
      removecommas(s);
      if (!parse_radiation_pattern_line(s,&theta,&phi,&db,&axial,&tilt,&polsense,&etmag,&epmag)) { end=1; break; }
   } while (phi==r->gphi[0]);
   r->gtheta=myrealloc(r->gtheta,r->numtheta*sizeof(double));
   r->gain[0]=myrealloc(r->gain[0],r->numtheta*sizeof(Gain));
   r->gphi[0]*=M_PI/180;

   /* next, read the rest of the data, i.e., for the same values of theta and the entire range of phi */
   if (!end) {
      i=0;
      while (1) {
         Gain *g;
         if (i==0) {
            if (r->numphi>=maxphis) {
               maxphis*=2;
               r->gain=myrealloc(r->gain,maxphis*sizeof(Gain*));
               r->gphi=myrealloc(r->gphi,maxphis*sizeof(double));
            }
            r->gain[r->numphi]=mymalloc(r->numtheta*sizeof(Gain));
            r->gphi[r->numphi++]=phi*M_PI/180;
         }
         g=&r->gain[r->numphi-1][i];
         g->total=db;
         g->tilt=tilt*M_PI/180;
         if (polsense=='R') axial=-axial;
         g->axial=axial;
         g->etheta=etmag;
         g->ephi=epmag;
         update_maxgains(g,ne,phi,theta);
         if (++i==r->numtheta) i=0;
         fgets(s,200,f);
         removecommas(s);
         if (!parse_radiation_pattern_line(s,&theta,&phi,&db,&axial,&tilt,&polsense,&etmag,&epmag)) break;
      }
   }
   r->gain=myrealloc(r->gain,r->numphi*sizeof(Gain*));
   r->gphi=myrealloc(r->gphi,r->numphi*sizeof(double));

   /* further processing of maximum gain info */
   if (ne->d[neco_maxgain] > globalmaxdb) globalmaxdb=ne->d[neco_maxgain];
   calc_realized_gain(ne);
   find_fb(ne,r);

   /* allocate arrays which will later be filled with the grid coordinates in 3D space */
   r->gpo=mymalloc(r->numphi*sizeof(Point*));
   for (i=0;i<r->numphi;i++) r->gpo[i]=mymalloc(r->numtheta*sizeof(Point));

   /* allocate and fill the arrays of sines and cosines of theta and phi */
   r->sin_gphi=mymalloc(r->numphi*sizeof(double));
   r->cos_gphi=mymalloc(r->numphi*sizeof(double));
   for (i=0;i<r->numphi;i++) {
      r->sin_gphi[i]=sin(r->gphi[i]);
      r->cos_gphi[i]=cos(r->gphi[i]);
   }
   r->sin_gtheta=mymalloc(r->numtheta*sizeof(double));
   r->cos_gtheta=mymalloc(r->numtheta*sizeof(double));
   for (i=0;i<r->numtheta;i++) {
      r->sin_gtheta[i]=sin(r->gtheta[i]);
      r->cos_gtheta[i]=cos(r->gtheta[i]);
   }

   /* finally, attach the set of radiation data just read to the *ne structure */
   r->next=NULL;
   if (!ne->rp) ne->rp=r;
   else {
      Radpattern *p;
      p=ne->rp;
      while (p->next) p=p->next;
      p->next=r;
   }
}



static int parse_radiation_pattern_line(char *s,double *theta,double *phi,float *db,float *axial,float *tilt,char *polsense,float *etheta,float *ephi)
{
   char sense[32]="";
   float etph=0.0f, epph=0.0f;

   *etheta=0.0f;
   *ephi=0.0f;
   *polsense=' ';

   /* Newer NEC output format with explicit E(theta)/E(phi) columns. */
   if (sscanf(s,"%lg%lg%*g%*g%g%g%g %31s %g%g %g%g", theta,phi,db,axial,tilt,sense,etheta,&etph,ephi,&epph) >= 11) {
      *polsense = sense[0] ? sense[0] : ' ';
      return 1;
   }
   if (sscanf(s,"%lg%lg%*g%*g%g%g%g %g%g %g%g", theta,phi,db,axial,tilt,etheta,&etph,ephi,&epph) >= 9) {
      *polsense = ' ';
      return 1;
   }

   /* Older/original gefans-compatible format without E(theta)/E(phi) columns.
      Keep backward compatibility: parse the classic fields and leave E-components at 0. */
   {
      char ps=' ';
      if (sscanf(s,"%lg%lg%*g%*g%g%g%g %c", theta,phi,db,axial,tilt,&ps) == 6) {
         *polsense = ps;
         return 1;
      }
      if (sscanf(s,"%lg%lg%*g%*g%g%g%g", theta,phi,db,axial,tilt) == 5) {
         *polsense = ' ';
         return 1;
      }
   }
   return 0;
}

Currents *read_nec_output_seg(FILE *f)           /* tries to read segmentation data from f; returns NULL if not succesful */
{
   char s[200];
   char *p;
   Currents *cu;

   /* skip some column labels etc., until we find a line that starts with a digit */
   do {
      fgets(s,200,f);
      p=s;
      while (*p==' ') p++;
   } while (!isdigit(*p) && !feof(f));
   if (feof(f)) return NULL;

   /* allocate memory */
   cu=mymalloc(sizeof(Currents));
   cu->numseg=0;
   cu->maxseg=1;
   cu->s=mymalloc(cu->maxseg*sizeof(*(cu->s)));

   cu->maxI=0;
   cu->maxQ=0;

   /* read the segmentation geometry */
   do {
      double x,y,z,l,alpha,beta;
      double dx,dy,dz;
      Segcur *se;
      if (sscanf(s,"%*d%lg%lg%lg%lg%lg%lg",&x,&y,&z,&l,&alpha,&beta)!=6) break;
      EXPAND_IF_NECESSARY(cu->numseg,cu->maxseg,cu->s)
      se=cu->s+cu->numseg;
      memset(se,0,sizeof(*se));
      alpha*=M_PI/180;
      beta*=M_PI/180;
      l/=2;
      dx=l*cos(alpha)*cos(beta);
      dy=l*cos(alpha)*sin(beta);
      dz=l*sin(alpha);
      se->c.x=x;
      se->c.y=y;
      se->c.z=z;
      se->p0.x=x-dx;
      se->p0.y=y-dy;
      se->p0.z=z-dz;
      se->p1.x=x+dx;
      se->p1.y=y+dy;
      se->p1.z=z+dz;
      updateextremes(&se->c);
      se->re[0]=dx/l;
      se->re[1]=dy/l;
      se->re[2]=dz/l;
      if (cos(alpha)==0) {
         se->q0[0]=1; se->q0[1]=0; se->q0[2]=0;
         se->q1[0]=0; se->q1[1]=1; se->q1[2]=0;
      } else {
         se->q0[0]=sin(alpha)*cos(beta); se->q0[1]=sin(alpha)*sin(beta); se->q0[2]=-cos(alpha);
         se->q1[0]=sin(beta); se->q1[1]=-cos(beta); se->q1[2]=0;
      }
      se->qre=0;
      se->qim=0;
      cu->numseg++;
      fgets(s,200,f);
      removecommas(s);
   } while (!feof(f));

   cu->numrealseg=cu->numseg;
   cu->numanimseg=cu->numseg;

   return cu;
}


void read_nec_output_patches(FILE *f,Currents *cu)           /* tries to read surface patch data from f */
{
   char s[200];
   char *p;

   /* skip some column labels etc., until we find a line that starts with a digit */
   do {
      fgets(s,200,f);
      p=s;
      while (*p==' ') p++;
   } while (!isdigit(*p) && !feof(f));
   if (feof(f)) return;

   /* read the surface patch geometry */
   do {
      double x,y,z,area;
      if (sscanf(s,"%*d%lg%lg%lg%*g%*g%*g%lg",&x,&y,&z,&area)!=4) break;
      EXPAND_IF_NECESSARY(cu->numseg,cu->maxseg,cu->s)
      memset(&cu->s[cu->numseg],0,sizeof(cu->s[cu->numseg]));
      cu->s[cu->numseg].c.x=x;
      cu->s[cu->numseg].c.y=y;
      cu->s[cu->numseg].c.z=z;
      updateextremes(&cu->s[cu->numseg].c);
      cu->s[cu->numseg].area=area;
      cu->numseg++;
      fgets(s,200,f);
      removecommas(s);
   } while (!feof(f));
   cu->numanimseg=cu->numseg;
}


Currents *read_nec_output_currents(FILE *f, Currents *cug)           /* tries to read segment currents from f */
{
   char s[200];
   char *p;
   Currents *cu;
   int i;
   int nec5fmt=0;

   /* skip column labels etc., until we find a line that starts with a digit */
   do {
      fgets(s,200,f);
      if (contains_nocase(s,"Real") && contains_nocase(s,"Imag")) nec5fmt=1;
      p=s;
      while (*p==' ') p++;
   } while (!isdigit(*p) && !feof(f));
   if (feof(f)) return NULL;

   /* allocate memory and copy the geometry info that we collected earlier: */
   cu=mymalloc(sizeof(Currents));
   memcpy(cu,cug,sizeof(Currents));
   cu->maxseg=cu->numseg;
   cu->s=mymalloc(cu->maxseg*sizeof(*(cu->s)));
   memcpy(cu->s,cug->s,cu->maxseg*sizeof(*(cu->s)));

   /* read the current for every wire segment.
    * NEC2 prints amplitude/phase, NEC5 prints real/imag/mag/phase.
    * In NEC5 the element number can be an absolute number in the full model,
    * so we read sequentially and do not require j==i+1.
    */
   i=0;
   do {
      int j;
      if (nec5fmt) {
         double re,im,a,phase;
         int k;
         if (sscanf(s,"%d%*d%*g%*g%*g%*g%lg%lg%lg%lg",&j,&re,&im,&a,&phase)!=5) break;
         if (j>0) cu->s[i].nec_elem=j;  /* NEC5 prints the real global element id; keep it authoritative for UI/current lookup. */
         for (k=0;k<3;k++) {
            double dir=cug->s[i].re[k];
            cu->s[i].re[k] = dir * re;
            cu->s[i].im[k] = dir * im;
         }
         cu->s[i].a=a;
         cu->s[i].phase=phase;
      } else {
         double a,phase;
         int k;
         if (sscanf(s,"%d%*d%*g%*g%*g%*g%*g%*g%lg%lg",&j,&a,&phase)!=3) break;
         cu->s[i].a=a;
         cu->s[i].phase=phase;
         for (k=0;k<3;k++) {
            double dir=cug->s[i].re[k];
            cu->s[i].re[k] = dir * a * cos(phase*M_PI/180);
            cu->s[i].im[k] = dir * a * sin(phase*M_PI/180);
         }
      }
      if (cu->s[i].a>cu->maxI) cu->maxI=cu->s[i].a;
      i++;
      fgets(s,200,f);
   } while (i<cu->numrealseg && !feof(f));
   if (i!=cu->numrealseg) {
      fprintf(stderr,"Segment currents data in output file incorrect or incomplete\n");
      free(cu->s);
      free(cu);
      return NULL;
   }

   return cu;
}


void read_nec_output_charges(FILE *f, Currents *cu)           /* tries to read segment charges from f */
{
   char s[200];
   char *p;
   int i;

   /* skip column labels etc., until we find a line that starts with a digit */
   do {
      fgets(s,200,f);
      p=s;
      while (*p==' ') p++;
   } while (!isdigit(*p) && !feof(f));
   if (feof(f)) return;

   /* read the amplitude and phase for every segment */
   i=0;
   do {
      int j;
      double a;
      double l;
      if (sscanf(s,"%d%*d%*g%*g%*g%*g%g%g%lg",&j,&cu->s[i].qre,&cu->s[i].qim,&a)!=4) break;
      if (i!=j-1) break;
      /* note: we read charge densities, so we need to multiply them by the segment length to obtain the charges themselves */
      l=0;
      l += (cu->s[i].p1.x-cu->s[i].p0.x)*(cu->s[i].p1.x-cu->s[i].p0.x);
      l += (cu->s[i].p1.y-cu->s[i].p0.y)*(cu->s[i].p1.y-cu->s[i].p0.y);
      l += (cu->s[i].p1.z-cu->s[i].p0.z)*(cu->s[i].p1.z-cu->s[i].p0.z);
      l=sqrt(l);
      cu->s[i].qre*=l;
      cu->s[i].qim*=l;
      a*=l;
      if (a>cu->maxQ) cu->maxQ=a;
      i++;
      fgets(s,200,f);
   } while (i<cu->numrealseg && !feof(f));
   if (i!=cu->numrealseg) { fprintf(stderr,"Segment charges data in output file incorrect or incomplete\n"); return; }

   return;
}



Currents *read_nec_output_patchcurrents(FILE *f, Currents *cu)           /* tries to read surface patch currents from f */
{
   char s[200];
   char *p;
   int i;
   int oldnumseg;
   int nec5fmt=0;
   int patch_current_density_units=0;

   /* skip some column labels etc., until we find a line that starts with a digit */
   do {
      fgets(s,200,f);
      if (contains_nocase(s,"MAG") && contains_nocase(s,"PHASE")) nec5fmt=1;
      if (contains_nocase(s,"AMPS/METER**2") || contains_nocase(s,"AMPS/METER^2")) patch_current_density_units=1;
      else if (contains_nocase(s,"AMPS/METER")) patch_current_density_units=0;
      p=s;
      while (*p==' ') p++;
   } while (!isdigit(*p) && !feof(f));
   if (feof(f)) return NULL;

   /* read the amplitude and phase for every patch. */
   i=cu->numrealseg;
   oldnumseg=cu->numseg;
   cu->patch_current_density_units = patch_current_density_units;
   EXPAND_IF_NECESSARY(2*cu->numseg-cu->numrealseg,cu->maxseg,cu->s)
   do {
      double xr,xi,yr,yi,zr,zi;  /* real and imaginary components of current density in X, Y and Z direction */
      double xr2,xi2,yr2,yi2,zr2,zi2;  /* and their squares */
      double totl;   /* length of the segment that we're going to use to represent the patch current */
      double dxr,dyr,dzr;
      double dxi,dyi,dzi;
      double h,hh;
      double ta,si,co,phi;
#if 0
      double dx,dy,dz;
      double l;
#endif
      int j;

      int tag;

      /* NEC-4 surface patch currents are printed in a two-line form:
       *   <patch-number>
       *   <center x y z> <tan1 mag phase> <tan2 mag phase>
       *       <Jx real imag> <Jy real imag> <Jz real imag>
       * Older code detected any MAG/PHASE label as a NEC-5-style one-line
       * table and then failed on the NEC-4 single-number patch line.  Try the
       * NEC-4 two-line form first; if it is not present, fall back to the
       * existing one-line NEC-5/legacy parsers. */
      tag=0;
      {
         char *pp=s;
         int n=0, only_int=0;
         while (*pp==' ' || *pp=='\t') pp++;
         if (sscanf(pp,"%d%n",&j,&n)==1) {
            pp += n;
            while (*pp==' ' || *pp=='\t' || *pp=='\r' || *pp=='\n') pp++;
            if (*pp=='\0') only_int=1;
         }
         if (only_int) {
            char s2[200];
            double cx,cy,cz,t1mag,t1ph,t2mag,t2ph;
            if (!fgets(s2,200,f)) break;
            if (sscanf(s2,"%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg",
                       &cx,&cy,&cz,&t1mag,&t1ph,&t2mag,&t2ph,
                       &xr,&xi,&yr,&yi,&zr,&zi)!=13) break;
         } else {
            double cx,cy,cz,t1mag,t1ph,t2mag,t2ph;
            double xmag,xphase,ymag,yphase,zmag,zphase;

            /* NEC-2/NEC-4 one-line patch-current table has no tag column:
             *   pch x y z tan1_mag tan1_phase tan2_mag tan2_phase
             *       Jx_re Jx_im Jy_re Jy_im Jz_re Jz_im
             * Its header also contains MAG/PHASE, so do not let the NEC-5
             * MAG/PHASE detector steal this format.  Try it before the
             * NEC-5 tag + magnitude/phase format. */
            if (sscanf(s,"%d%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg%lg",
                       &j,&cx,&cy,&cz,&t1mag,&t1ph,&t2mag,&t2ph,
                       &xr,&xi,&yr,&yi,&zr,&zi)==14) {
               tag=0;
            } else if (nec5fmt) {
               cu->patch_current_density_units = 1;
               if (sscanf(s,"%d%d%*g%*g%*g%*g%lg%lg%lg%lg%lg%lg",&j,&tag,&xmag,&xphase,&ymag,&yphase,&zmag,&zphase)!=8) break;
               xr = xmag*cos(xphase*M_PI/180); xi = xmag*sin(xphase*M_PI/180);
               yr = ymag*cos(yphase*M_PI/180); yi = ymag*sin(yphase*M_PI/180);
               zr = zmag*cos(zphase*M_PI/180); zi = zmag*sin(zphase*M_PI/180);
            } else {
               if (sscanf(s,"%d%d%*g%*g%*g%*g%*g%lg%lg%lg%lg%lg%lg",&j,&tag,&xr,&xi,&yr,&yi,&zr,&zi)!=8) break;
            }
         }
      }
      totl=sqrt(cu->s[i].area)/2;  /* in principle we can choose any length we wish, but this one gives a nice picture */

      cu->s[i].re[0]=xr;  cu->s[i].im[0]=xi;
      cu->s[i].re[1]=yr;  cu->s[i].im[1]=yi;
      cu->s[i].re[2]=zr;  cu->s[i].im[2]=zi;

#if 1
      xr2=xr*xr; xi2=xi*xi;
      yr2=yr*yr; yi2=yi*yi;
      zr2=zr*zr; zi2=zi*zi;

      cu->s[i].a=sqrt(xr2+yr2+zr2+xi2+yi2+zi2)*cu->s[i].area/totl;
      if (cu->s[i].a>cu->maxI) cu->maxI=cu->s[i].a;

      hh=xr2+yr2+zr2-xi2-yi2-zi2;
      if (hh==0) {
         co = sqrt(0.5);
         si = sqrt(0.5);
         phi = M_PI/4;
      } else {
         ta = 2*(xr*xi+yr*yi+zr*zi)/(xr2+yr2+zr2-xi2-yi2-zi2);
         co = sqrt(0.5+0.5*sqrt(1/(ta*ta+1)));
         si = sqrt(0.5-0.5*sqrt(1/(ta*ta+1)));
         if (ta<0) si=-si;
         phi = atan(ta)/2;
      }
      dxr =  xr*co + xi*si;  dyr =  yr*co + yi*si;  dzr =  zr*co + zi*si;
      dxi = -xr*si + xi*co;  dyi = -yr*si + yi*co;  dzi = -zr*si + zi*co;
      h = totl/sqrt(xr2+yr2+zr2+xi2+yi2+zi2)/2;

      cu->s[i].phase = phi*180/M_PI;
      cu->s[i].p0.x = cu->s[i].c.x-dxr*h;  cu->s[i].p0.y = cu->s[i].c.y-dyr*h;  cu->s[i].p0.z = cu->s[i].c.z-dzr*h;
      cu->s[i].p1.x = cu->s[i].c.x+dxr*h;  cu->s[i].p1.y = cu->s[i].c.y+dyr*h;  cu->s[i].p1.z = cu->s[i].c.z+dzr*h;

      memset(&cu->s[cu->numseg],0,sizeof(cu->s[cu->numseg]));
      cu->s[cu->numseg].a = cu->s[i].a;
      cu->s[cu->numseg].nec_elem = cu->s[i].nec_elem;
      cu->s[cu->numseg].c = cu->s[i].c;
      cu->s[cu->numseg].phase = phi*180/M_PI+90;
      cu->s[cu->numseg].p0.x = cu->s[cu->numseg].c.x-dxi*h;  cu->s[cu->numseg].p0.y = cu->s[cu->numseg].c.y-dyi*h;  cu->s[cu->numseg].p0.z = cu->s[cu->numseg].c.z-dzi*h;
      cu->s[cu->numseg].p1.x = cu->s[cu->numseg].c.x+dxi*h;  cu->s[cu->numseg].p1.y = cu->s[cu->numseg].c.y+dyi*h;  cu->s[cu->numseg].p1.z = cu->s[cu->numseg].c.z+dzi*h;

      cu->numseg++;
#endif

      i++;
      fgets(s,200,f);
   } while (i<oldnumseg && !feof(f));
   if (i!=oldnumseg) { fprintf(stderr,"Surface patch currents data in output file incorrect\n"); free(cu->s); free(cu); return NULL; }

   return cu;
}

void normalize_currents(Currents *cu)
{
   /* Keep the current magnitudes in their original units.
      Older gefans normalized them to 1.0 here, but the new colour-mapped
      current display and legend need the real amplitude range so that a floor
      of e.g. 20 dB truly means 0.1*Imax and 60 dB means 0.001*Imax. */
   (void)cu;
}



static void point_to_spherical(Point p,double sph[3])
{
   double r=sqrt(p.x*p.x+p.y*p.y+p.z*p.z);
   double th=0.0, ph=0.0;
   if (r>0.0) {
      double z=p.z/r;
      if (z>1.0) z=1.0;
      if (z<-1.0) z=-1.0;
      th=acos(z)*180.0/M_PI;
      ph=atan2(p.y,p.x)*180.0/M_PI;
      if (ph<0.0) ph+=360.0;
   }
   sph[0]=r;
   sph[1]=th;
   sph[2]=ph;
}


static Nearfield *nearfield_append_sample(NECoutput *ne,Point pnt,int spherical,int magnetic)
{
   Nearfield *nf,*np;
   nf=mymalloc(sizeof(Nearfield));
   memset(nf,0,sizeof(Nearfield));
   nf->coord=spherical?1:0;
   if (spherical) point_to_spherical(pnt,nf->sph);
   if (magnetic) nf->evalid=0; else nf->hvalid=0;
   nf->p=pnt;
   nf->next=NULL;
   if (!ne->nf) ne->nf=nf;
   else {
      for (np=ne->nf; np->next; np=np->next) ;
      np->next=nf;
   }
   return nf;
}

static Nearfield *nearfield_nth_spherical_sample(NECoutput *ne,int idx)
{
   Nearfield *nf;
   int i=0;
   for (nf=ne->nf; nf; nf=nf->next) {
      if (nf->coord!=1) continue;
      if (i==idx) return nf;
      i++;
   }
   return NULL;
}

void read_nec_output_nearfield(FILE *f, NECoutput *ne,int magnetic,int spherical)      /* tries to read near electric or magnetic field from f */
{
   char s[200];
   char *p;
   Nearfield *nf,*np;
   long line_pos=0;
   int spherical_seq=0;

   /* Skip column labels until the first numeric data line.  Keep the file
      positioned before the first non-data section header, so the outer
      frequency parser can see the next FREQUENCY block in multi-frequency
      NE/NH output. */
   do {
      line_pos=ftell(f);
      fgets(s,200,f);
      p=s;
      while (*p==' ' || *p=='-' || *p=='.') p++;
      if (!isdigit(*p) && !feof(f) && line_pos>=0) {
         if (strstr(s,"FREQUENCY") || strstr(s,"RADIATION PATTERNS") ||
             strstr(s,"CURRENTS AND LOCATION") || strstr(s,"Wire Currents") ||
             strstr(s,"Surface Patch Currents") || strstr(s,"ANTENNA INPUT PARAMETERS") ||
             strstr(s,"NEAR ELECTRIC FIELDS") || strstr(s,"NEAR MAGNETIC FIELDS")) {
            fseek(f,line_pos,SEEK_SET);
            return;
         }
      }
   } while (!isdigit(*p) && !feof(f));

   do {
      double mag[3], phase[3]; /* note: "mag" is an abbreviation for magnitude, not for magnetic... */
      Point pnt;
      int i;
      double l;

      double c0,c1,c2;
      if (sscanf(s,"%lg%lg%lg%lg%lg%lg%lg%lg%lg",
         &c0, &c1, &c2,
         &mag[0], &phase[0],
         &mag[1], &phase[1],
         &mag[2], &phase[2])!=9) {
         if (line_pos>=0) fseek(f,line_pos,SEEK_SET);
         break;
      }
      /* NEC spherical NE/NH output still prints Cartesian LOCATION X/Y/Z
         and Cartesian EX/EY/EZ or HX/HY/HZ components.  The spherical flag
         only identifies the sampling grid, not the printed component basis. */
      pnt.x=c0; pnt.y=c1; pnt.z=c2;

      if (spherical) {
         /* For NEC spherical NE/NH grids, different angular samples can have
            identical Cartesian LOCATION values (notably at theta=0/180 poles,
            and for signed-theta sectors).  Do not merge spherical samples by
            Cartesian coordinates: that destroys the near-field topology.

            Electric and magnetic sections normally contain the same sample
            order.  When reading the second section, attach it to the existing
            sample with the same sequential index; otherwise append a new
            sample. */
         nf = magnetic ? nearfield_nth_spherical_sample(ne,spherical_seq) : NULL;
         if (!nf) nf=nearfield_append_sample(ne,pnt,1,magnetic);
         else nf->p=pnt;
         point_to_spherical(pnt,nf->sph);
         spherical_seq++;
      } else {
         np=ne->nf;
         if (np==NULL) {
            nf=nearfield_append_sample(ne,pnt,0,magnetic);
         } else {
            do {
               if (np->coord==0 && np->p.x==pnt.x && np->p.y==pnt.y && np->p.z==pnt.z) {
                  nf=np;
                  break;
               }
               if (!np->next) {
                  nf=nearfield_append_sample(ne,pnt,0,magnetic);
                  break;
               }
               np=np->next;
            } while(1);
         }
      }
      if (magnetic) nf->hvalid=1; else nf->evalid=1;
      l=0;
      for (i=0;i<3;i++) {
         if (magnetic) {
            nf->hre[i] = mag[i]*cos(phase[i]*M_PI/180);  l += nf->hre[i]*nf->hre[i];
            nf->him[i] = mag[i]*sin(phase[i]*M_PI/180);  l += nf->him[i]*nf->him[i];
         } else {
            nf->ere[i] = mag[i]*cos(phase[i]*M_PI/180);  l += nf->ere[i]*nf->ere[i];
            nf->eim[i] = mag[i]*sin(phase[i]*M_PI/180);  l += nf->eim[i]*nf->eim[i];
         }
      }
      l=sqrt(l);
      if (magnetic) {
         if (l>ne->maxh) ne->maxh=l;
      } else {
         if (l>ne->maxe) ne->maxe=l;
      }

      line_pos=ftell(f);
      fgets(s,200,f);
   } while(!feof(f));
}






int read_nec_output(FILE *f)          /* tries to read NEC output data from f; returns 1 if not succesful */
{
   char s[200];
   char *p;
   double zr=0.0, zi=0.0;
   int new_rp_index=-1;
   int near_index=-1;
   int curr_index=-1;
   NECoutput *ne;
   double freq;
   int i;
   Currents *cu=NULL;
   int oldnumneco;
   int have_pending_frequency_line=0;
   char pending_frequency_line[200];
   int pending_near_e_spherical=0;
   int pending_near_h_spherical=0;

   pending_frequency_line[0]='\0';
   oldnumneco=numneco;
 
   /* skip all lines until a line containing "STRUCTURE SPECIFICATION": this
      effectively skips all comments (from CM cards) and text resulting from
      reading Numerical Green's Function parts. Of course, if a user writes
      "STRUCTURE SPECIFICATION" in his comment lines, this still fails...
   */
   do {
      fgets(s,200,f);
   } while (!feof(f) && !strstr(s,"STRUCTURE SPECIFICATION"));
   if (feof(f)) return 1;

   /* check whether segmentation and surface patch data is included, and if so, read it */
   do {
      fgets(s,200,f);
      /* NE/NH input-line echoes can appear before the first FREQUENCY block.
         Keep their I1 format flags so the subsequent NEAR ELECTRIC/MAGNETIC
         field sections are parsed as rectangular (0) or spherical (1) data. */
      if (strstr(s,"Format: NE 1") || strstr(s,"NE   1")) pending_near_e_spherical=1;
      if (strstr(s,"Format: NH 1") || strstr(s,"NH   1")) pending_near_h_spherical=1;
      if (strstr(s,"Format: NE 0") || strstr(s,"NE   0")) pending_near_e_spherical=0;
      if (strstr(s,"Format: NH 0") || strstr(s,"NH   0")) pending_near_h_spherical=0;
      if (strstr(s,"SEGMENTATION DATA")) cu=read_nec_output_seg(f);
      if (cu && strstr(s,"SURFACE PATCH DATA")) read_nec_output_patches(f,cu);
   } while (!feof(f) && !strstr(s,"FREQUENCY"));
   if (!cu && (numwires || numsurfaces)) cu=build_currents_from_input_geometry();

   printf("#  freq.       Zr       Zi      SWR     gain      f/b      phi    theta\n");
   while (!feof(f)) {

      EXPAND_IF_NECESSARY(numneco,maxfreqs,neco)
   
      /* search for the frequency and read it.  The per-frequency section scan
         below stops after it has already read the next FREQUENCY header; keep
         that line pending so multi-frequency near-field blocks are not skipped. */
      if (have_pending_frequency_line) {
         strncpy(s,pending_frequency_line,sizeof(s)-1);
         s[sizeof(s)-1]='\0';
         have_pending_frequency_line=0;
      } else {
         do fgets(s,200,f);  while (!feof(f) && !strstr(s,"FREQUENCY=") && !strstr(s,"FREQUENCY : "));
      }
      if (feof(f)) break;
      p = strchr(s,'=');
      if (!p) p = strchr(s,':');
      freq = atof(p+1);

      /* find the right place in memory, and prepare it if needed.
         v0.3: allow the same frequency to appear once per .out file, so a
         PA/SY sweep can be plotted as several curves. */
      if (numneco==0 || freq>neco[numneco-1].f ||
            (freq==neco[numneco-1].f && current_read_out_index>neco[numneco-1].out_index)) {
         ne=neco+numneco;
         numneco++;
         ne->f=0;
         ne->out_index=-999999;
      } else {
         for (i=0, ne=neco; i<numneco; i++, ne++)
            if (ne->f>freq || (ne->f==freq && ne->out_index>=current_read_out_index)) {
               if (ne->f==freq && ne->out_index==current_read_out_index) break;
               memmove(ne+1,ne,(neco+numneco-ne)*sizeof(NECoutput));
               numneco++;
               if (new_rp_index>=i) new_rp_index++;
               ne=neco+i;
               ne->f=0;
               ne->out_index=-999999;
               break;
            }
      }
      if (ne->f!=freq || ne->out_index!=current_read_out_index) {
         ne->f = freq;
         ne->out_index = current_read_out_index;
         ne->sweep_value = current_read_sweep_value;
         ne->has_sweep_value = current_read_has_sweep_value;
         strncpy(ne->sweep_var,current_read_sweep_var,sizeof(ne->sweep_var)-1);
         ne->sweep_var[sizeof(ne->sweep_var)-1]=0;
         strncpy(ne->sweep_label,current_read_sweep_label,sizeof(ne->sweep_label)-1);
         ne->sweep_label[sizeof(ne->sweep_label)-1]=0;
         ne->rpgpovalid = 0;
         ne->rp = NULL;
         ne->cu = NULL;
         ne->nf = NULL;
         ne->maxe = ne->maxh = 0;
         ne->d[neco_maxgain]=-DBL_MAX;
         ne->d[neco_realized_maxgain]=-DBL_MAX;
         ne->d[neco_mismatch_loss]=0;
         ne->d[neco_maxgain_hor]=-DBL_MAX;
         ne->d[neco_maxgain_vert]=-DBL_MAX;
         ne->d[neco_maxgain_lhcp]=-DBL_MAX;
         ne->d[neco_maxgain_rhcp]=-DBL_MAX;
         ne->d[neco_zr]=0;
         ne->d[neco_zi]=0;
         ne->d[neco_swr]=0;
         ne->d[neco_zphi]=0;
         ne->d[neco_zabs]=0;
         ne->num_vi_sources=0;
         memset(ne->vi_zr,0,sizeof(ne->vi_zr));
         memset(ne->vi_zi,0,sizeof(ne->vi_zi));
      }

      /* find and read the input impedance, and calculate the SWR */
#if 0
      do fgets(s,200,f);  while (!feof(f) && !strstr(s,"ANTENNA INPUT PARAMETERS"));
      if (feof(f)) break;
      do {  /* skip lines until a line starting with a digit is found */
         fgets(s,200,f);  
         p=s;
         while (*p==' ') p++;
      } while (!feof(f) && !isdigit(*p));
      if ((p=strchr(s,'*'))) *p=' ';
      if (sscanf(s,"%*i%*i%*g%*g%*g%*g%lg%lg",&zr,&zi)!=2) break;
      ne->d[neco_zr]=zr;
      ne->d[neco_zi]=zi;
      calcswr(ne);
      calcphiabs(ne);
#endif

      /* check whether radiation pattern data is included for this frequency, and if so, read it */
      /* check also whether input impedance data is included for this frequency, and if so, read it */
      /* check also whether currents and/or charge data is included for this frequency, and if so, read it */
      /* check also whether near field data is included for this frequency, and if so, read it */
      do {
         fgets(s,200,f);
         if (cu && (strstr(s,"CURRENTS AND LOCATION") || contains_nocase(s,"Wire Currents"))) {
            if (ne->cu) {
               fprintf(stderr,"File contains more than one set of currents at a frequency; ignoring earlier data\n");
               free(ne->cu->s);
               free(ne->cu);
            }
            ne->cu=read_nec_output_currents(f,cu);
            if (ne->cu && curr_index<0) curr_index=ne-neco;
         }
         if (ne->cu && contains_nocase(s,"Surface Patch Currents")) ne->cu=read_nec_output_patchcurrents(f,ne->cu);
         if (cu && strstr(s,"CHARGE DENSITIES")) {
            if (!ne->cu) fprintf(stderr,"Charge density information should come after currents information; ignoring it\n");
            else read_nec_output_charges(f,ne->cu);
         }
         if (strstr(s,"Format: NE 1") || strstr(s,"NE   1")) pending_near_e_spherical=1;
         if (strstr(s,"Format: NH 1") || strstr(s,"NH   1")) pending_near_h_spherical=1;
         if (strstr(s,"Format: NE 0") || strstr(s,"NE   0")) pending_near_e_spherical=0;
         if (strstr(s,"Format: NH 0") || strstr(s,"NH   0")) pending_near_h_spherical=0;
         if (strstr(s,"NEAR ELECTRIC FIELDS")) {
            read_nec_output_nearfield(f,ne,0,pending_near_e_spherical);
            if (near_index<0) near_index=ne-neco;
         }
         if (strstr(s,"NEAR MAGNETIC FIELDS")) {
            read_nec_output_nearfield(f,ne,1,pending_near_h_spherical);
            if (near_index<0) near_index=ne-neco;
         }
         if (strstr(s,"RADIATION PATTERNS")) {
            read_nec_output_rad(f,ne);
            if (ne->rp && new_rp_index<0) new_rp_index=ne-neco;
         }

         if (strstr(s,"ANTENNA INPUT PARAMETERS")) {
            int nsrc=0;
            do {  /* skip lines until a line starting with a digit is found */
               fgets(s,200,f);
               p=s;
               while (*p==' ') p++;
            } while (!feof(f) && !isdigit(*p));
            while (!feof(f) && isdigit(*p)) {
               if ((p=strchr(s,'*'))) *p=' ';
               if (parse_antenna_input_impedance_line(s,&zr,&zi)) {
                  if (nsrc<MAX_VI_SOURCES) {
                     ne->vi_zr[nsrc]=zr;
                     ne->vi_zi[nsrc]=zi;
                  }
                  nsrc++;
               }
               fgets(s,200,f);
               p=s;
               while (*p==' ') p++;
            }
            ne->num_vi_sources = (nsrc<MAX_VI_SOURCES)?nsrc:MAX_VI_SOURCES;
            set_vi_source_for_ne(ne);
         }

      } while (!feof(f) && !strstr(s,"FREQUENCY"));

      if (!feof(f) && (strstr(s,"FREQUENCY=") || strstr(s,"FREQUENCY : "))) {
         strncpy(pending_frequency_line,s,sizeof(pending_frequency_line)-1);
         pending_frequency_line[sizeof(pending_frequency_line)-1]='\0';
         have_pending_frequency_line=1;
      }

      if (ne->cu) normalize_currents(ne->cu);

      /* print the data */
      printf("%8g %8g %8g %8g ",ne->f,ne->d[neco_zr],ne->d[neco_zi],ne->d[neco_swr]);
      if (ne->rp)
         if (ne->d[neco_fb]>-DBL_MAX)
            printf("%8g %8g %8g %8g\n",ne->d[neco_maxgain],ne->d[neco_fb],ne->d[neco_phi],ne->d[neco_theta]);
         else
            printf("%8g        - %8g %8g\n",ne->d[neco_maxgain],ne->d[neco_phi],ne->d[neco_theta]);
      else
         printf("       -        -        -        -\n");
   }

   if (cu) { free(cu->s); free(cu); }

   if (rp_index<0 || rp_index>=numneco) {
      if (new_rp_index>=0) rp_index=new_rp_index;
      else if (near_index>=0) rp_index=near_index;
      else if (curr_index>=0) rp_index=curr_index;
   }
   /* v0.3d: do not dereference neco[rp_index] when the output file has no
      radiation/near-field/current data.  With multiple auto-loaded .out files
      this was the most common cause of a crash when opening the RP window. */
   if (rp_index>=0 && rp_index<numneco && neco[rp_index].rp==NULL && new_rp_index>=0)
      rp_index=new_rp_index;

   return (numneco==oldnumneco);
}


#define pow10(x) exp(M_LN10*(x))

void process_nec_output(NECoutput *ne)		/* transform gain distribution into an array of points in 3D space */
{
   int i,j;
   double r=0;
   Radpattern *rp;

   if (ne->rpgpovalid) return;
   rp=ne->rp;
   if (extr_str==0) extr=1;
   else extr=extr_str*GAINSIZE;
   while (rp) {
      for (i=0;i<rp->numtheta;i++)
         for (j=0;j<rp->numphi;j++) {
            double db;
            double f;
            Gain *g=&rp->gain[j][i];

            /* For E(theta)/E(phi), both colour and 3D radius must follow the
               selected field component itself, not the total-power pattern.
               Otherwise only the legend changes while the surface shape stays
               identical to TOTAL. */
            if (polarization==POLetheta || polarization==POLephi) {
               double qdb = displayed_gain_db(g);
               if (!isfinite(qdb) || qdb<=globalmaxdb-190) r=0;
               else {
                  db=qdb-globalmaxdb;
                  switch (gainscale) {
                     case GSlinpower: r=pow10(db/10); break;
                     case GSlinvolt:  r=pow10(db/20); break;
                     case GSarrl:     r=exp(0.116534*db/2); break;
                     case GSlog:      r=db; if (r<-40) r=0; else r=r/40+1; break;
                  }
                  r*=extr;
               }
            } else {
               f=calc_polfactor(polarization,g);
               if (f<1e-200) r=0;
               else {
                  db=g->total-globalmaxdb;
                  switch (gainscale) {
                     case GSlinpower: r=f*pow10(db/10); break;        /* linear in power */
                     case GSlinvolt: r=sqrt(f)*pow10(db/20); break;        /* linear in voltage */
                     case GSarrl: r=exp(0.116534*(db+10*log10(f))/2); break;  /* arrl */
                     case GSlog: r=db+10*log10(f); if (r<-40) r=0; else r=r/40+1; break;  /* log */
                  }
                  r*=extr;
               }
            }
            if (r<1e-6) r=1e-6;  /* prevent points from being just about exactly at the origin, since this confuses the edge hiding calculations */
            rp->gpo[j][i].x = rp->cos_gphi[j] * rp->sin_gtheta[i] * r;
            rp->gpo[j][i].y = rp->sin_gphi[j] * rp->sin_gtheta[i] * r;
            rp->gpo[j][i].z = rp->cos_gtheta[i] * r;
         }
      rp=rp->next;
   }
   ne->rpgpovalid=1;
}

void calc_vgain(void)     /* update the vgain records in accordance with the viewing direction */
{
   NECoutput *ne;
   int i,j,k;
   int i0=0,j0=0;
   Radpattern *rp,*rp0;
   double dif,d,d0;
   double ph,th;

   ph=fmod(phi,360.)*(M_PI/180.);
   ph+=5*M_PI;
   th=theta*(M_PI/180.);

   for (k=0, ne=neco; k<numneco; k++, ne++) {
      rp=ne->rp;
      ne->d[neco_vgain]=-DBL_MAX;
      ne->d[neco_vgain2]=-DBL_MAX;
      dif=DBL_MAX;
      rp0=NULL;
      while (rp) {
         d0=DBL_MAX;
         i0=0;
         for (i=0;i<rp->numtheta;i++) {
            d = fabs(rp->gtheta[i]-th);
            if (d<d0) { d0=d; i0=i; }
         }
         if (d0<dif) {
            j0=0;
            for (j=0;j<rp->numphi;j++) {
               d = d0 + fabs(fmod(ph-rp->gphi[j],2*M_PI)-M_PI);
               if (d<dif) { 
                  Gain *g;
                  dif=d; j0=j; rp0=rp;
                  g=&rp->gain[j0][i0];
                  ne->d[neco_vgain]=g->total;
                  if (polarization==POLetheta) {
                     ne->d[neco_vgain2]=(g->etheta>0) ? 20*log10(g->etheta) : -DBL_MAX;
                  } else if (polarization==POLephi) {
                     ne->d[neco_vgain2]=(g->ephi>0) ? 20*log10(g->ephi) : -DBL_MAX;
                  } else {
                     ne->d[neco_vgain2]=g->total+10*log10(calc_polfactor(polarization,g));
                  }
               }
            }
         }
         rp=rp->next;
      }
      if (rp0) {
         double ph0,th0;
         th0=rp0->gtheta[i0];
         ph0=rp0->gphi[j0];
         for (i=0;i<rp0->numtheta;i++) {
            double d;
            d = fmod(fabs(rp0->gtheta[i]+th0),2*M_PI);
            if (fabs(d-M_PI) < 0.00001) break;
         }
         for (j=0;j<rp0->numphi;j++) {
            double d;
            d = fmod(fabs(rp0->gphi[j]-ph0),2*M_PI);
            if (fabs(d-M_PI) < 0.00001) break;
         }
         if (i<rp0->numtheta && j<rp0->numphi) {
            Gain *g;
            g=&rp0->gain[j][i];
            if (polarization==POLetheta || polarization==POLephi) {
               ne->d[neco_vfb] = -DBL_MAX;
               ne->d[neco_vfb2] = -DBL_MAX;
            } else {
               ne->d[neco_vfb] = ne->d[neco_vgain2]-g->total+10*log10(calc_polfactor(polarization,g));
               ne->d[neco_vfb2] = ne->d[neco_vgain2]-g->total;
            }
         } else {
            ne->d[neco_vfb] = -DBL_MAX;
            ne->d[neco_vfb2] = -DBL_MAX;
         }
      }
   }
}


void mark_gpo_invalid(void)
{
   NECoutput *ne;
   int k;
   for (k=0, ne=neco; k<numneco; k++, ne++) ne->rpgpovalid=0;
}

