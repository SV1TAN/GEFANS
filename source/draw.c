/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  This module contains almost all 3D drawing related stuff, like coordinate
 *  transformation and drawing routines based on generic low-level graphics
 *  routines, as provided by the Outdev-struct pointed to by *out.
 *  The only 3D drawing code not included here, is the code for drawing the
 *  the gain pattern as an opaque surface, i.e., with hidden-line removal;
 *  that code is in draw_opaque.c, because of its size and complexity.
 *
 *  Note: the code for drawing the 2D plots of several quantities versus
 *  frequency is in 'freqplot.c'.
 *  
 */

#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <float.h>
#include <gdk/gdk.h>

#include "gefans.h"

static int draw_wire_nec_element_number(Wire *wi,int local_elem)
{
   int ns;
   if (!wi) return local_elem;
   ns=(wi->ns>0)?wi->ns:1;
   if (wi->nec_elem>0 && local_elem>=wi->abs && local_elem<wi->abs+ns)
      return wi->nec_elem + (local_elem - wi->abs);
   return local_elem;
}

static int draw_surface_nec_element_number(Surface *su)
{
   if (!su) return 0;
   if (su->nec_elem>0) return su->nec_elem;
   return (su->dispnr>0)?su->dispnr:su->itg;
}

extern void getcolor(char *name,GdkColor *xc);

/* ------------------------- coordinate conversion and related arithmetic -------------------------------------------------- */

                               /* these define the projection: */
double phi=ini_phi,theta=ini_theta,roll=0.0; /* angles defining direction of eye plus screen roll */
double zoom=ini_zoom;                  /* zoom factor */
double trx=ini_trx,try=ini_try;        /* 2D-translation, as a fraction of winsize */
int winsizex,winsizey;                 /* size of window in pixels */

                               /* and these are calculated from them: */
double Xx,Xy,Xz,Yx,Yy,Yz;         /* projection matrix */
double Xtr,Ytr;                   /* 2D-translation */
int winsize;                      /* min(winsizex,winsizey) */
Point eyevec;                     /* tip of arrow pointing toward observer */
double Zx,Zy,Zz;                  /* weighting factors for calculating distance to observer (possibly in "locked" direction) */

static int depth_clip_valid=0;
static double depth_clip_min=0.0, depth_clip_max=0.0;

void proj(Point *p,double *c);

/* Legend helper prototypes: current, radiation-pattern and near-field legends
   share these helpers, and the current legend is defined earlier in this file
   than the helper implementations. */
static int legend_font_unit(void);
static void DrawLegendString(double x,double y,char *str,double d,double e);
static void DrawLegendStringLL(double x,double y,char *str);

void reset_depth_clip_cache(void)
{
   depth_clip_valid=0;
   depth_clip_min=0.0;
   depth_clip_max=0.0;
}


#ifdef _WIN32
static int win_large_model_element_count(void)
{
   return numwires + numsurfaces;
}

static int win_large_model_fast_active(void)
{
   return quick && large_model_fast_threshold > 0 && win_large_model_element_count() >= large_model_fast_threshold;
}

static int preview_surface_step_for_mode(void)
{
   int step = 4;
   int target;

   /* Surface/patch preview still needs enough filled polygons to show the
      object shape.  Wire-grid preview of a patch mesh is different: drawing
      every sampled patch edge is very expensive because each patch contributes
      3/4 line segments, often duplicating shared edges.  Keep the interactive
      wire preview deliberately sparse and redraw the full edge grid only after
      the mouse action stops. */
   target = (surfacemode==SMwire) ? 650 : 7000;
   while (numsurfaces/step > target && step < 512) step *= 2;
   return step;
}

static void preview_project_surface(Surface *su, Point2D poly[4], int *npts)
{
   double c0[2], c1[2], c2[2], c3[2], cc[2];

   proj(&su->pc, cc);
   proj(&su->p0, c0);
   proj(&su->p1, c1);
   switch (su->type) {
      case SU_rect:
      case SU_arb:
         c2[0]=2*cc[0]-c0[0]; c2[1]=2*cc[1]-c0[1];
         c3[0]=2*cc[0]-c1[0]; c3[1]=2*cc[1]-c1[1];
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         poly[3].x=c3[0]; poly[3].y=c3[1];
         *npts=4;
         break;
      case SU_quad:
         proj(&su->p2,c2); proj(&su->p3,c3);
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         poly[3].x=c3[0]; poly[3].y=c3[1];
         *npts=4;
         break;
      case SU_tri:
      default:
         proj(&su->p2,c2);
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         *npts=3;
         break;
   }
}

static void draw_large_model_decimated_preview(void)
{
   int i, k, npts, step, drawn=0;
   Point2D poly[4];
   char msg[192];

   step=preview_surface_step_for_mode();

   /* In Surface-Mesh/patch mode, keep the filled sampled-patch preview.
      In Wire-grid mode for a surface mesh, do NOT fill sampled patches: that
      made the supposedly wire-only preview cost almost the same as patches.
      Draw only a sparse edge preview while the mouse is moving, then redraw
      the complete wire-grid after release. */
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   if (surfacemode!=SMwire) {
      SetForeground(&c_surf);
      for (i=0; i<numsurfaces; i+=step) {
         preview_project_surface(surfaces+i, poly, &npts);
         FillPolygon(poly,npts);
         drawn++;
      }
   }

   SetForeground(&c_wire);
   for (i=0; i<numsurfaces; i+=step) {
      preview_project_surface(surfaces+i, poly, &npts);
      for (k=0;k<npts;k++)
         DrawLine(poly[k].x, poly[k].y, poly[(k+1)%npts].x, poly[(k+1)%npts].y);
      drawn++;
   }

   SetForeground(&c_axis);
   if (surfacemode==SMwire)
      snprintf(msg,sizeof(msg),"Fast rotate preview: sparse wire-grid edges %d/%d patches (step %d, threshold %d)",
               drawn, numsurfaces, step, large_model_fast_threshold);
   else
      snprintf(msg,sizeof(msg),"Fast rotate preview: %d/%d patches (step %d, threshold %d)",
               drawn/2, numsurfaces, step, large_model_fast_threshold);
   DrawString(12,24,msg,0,0);
}
#endif



void calcproj(void)     /* calculate the projection matrix etc. */
{
   double ph,th;
   double scale;

   if (winsizey<winsizex) winsize=winsizey;
   else winsize=winsizex;
   scale=winsize*zoom/(3.0*extr);
   ph=phi*(M_PI/180.);
   th=theta*(M_PI/180.);
   {
      double rr=roll*(M_PI/180.);
      double r0x=-sin(ph), r0y=cos(ph), r0z=0.0;
      double u0x=cos(ph)*cos(th), u0y=sin(ph)*cos(th), u0z=-sin(th);
      double cr=cos(rr), sr=sin(rr);
      double rx=r0x*cr + u0x*sr;
      double ry=r0y*cr + u0y*sr;
      double rz=r0z*cr + u0z*sr;
      double ux=-r0x*sr + u0x*cr;
      double uy=-r0y*sr + u0y*cr;
      double uz=-r0z*sr + u0z*cr;
      Xx = scale*rx;
      Xy = scale*ry;
      Xz = scale*rz;
      Yx = scale*ux;
      Yy = scale*uy;
      Yz = scale*uz;
   }
   Xtr = 0.5 + trx*zoom*winsize + 0.5*winsizex;
   Ytr = 0.5 + try*zoom*winsize + 0.5*winsizey;
   eyevec.x = sin(th)*cos(ph);
   eyevec.y = sin(th)*sin(ph);
   eyevec.z = cos(th);
   if (phasedirlock) {
      ph=phasephi*(M_PI/180.);
      th=phasetheta*(M_PI/180.);
   }
   Zz = cos(th);
   Zx = sin(th)*cos(ph);
   Zy = sin(th)*sin(ph);
   reset_depth_clip_cache();
}


void proj(Point *p,double *c)      /* perform the projection: *p defines a point in 3D-space, *c defines a point in the window */
{
   c[0] = Xtr + Xx*p->x + Xy*p->y + Xz*p->z;
   c[1] = Ytr + Yx*p->x + Yy*p->y + Yz*p->z;
}



static void fit_accum_point(Point *p,double *minx,double *maxx,double *miny,double *maxy,int *first)
{
   double c[2];
   if (!p) return;
   proj(p,c);
   if (*first) {
      *minx=*maxx=c[0];
      *miny=*maxy=c[1];
      *first=0;
   } else {
      if (c[0]<*minx) *minx=c[0];
      if (c[0]>*maxx) *maxx=c[0];
      if (c[1]<*miny) *miny=c[1];
      if (c[1]>*maxy) *maxy=c[1];
   }
}

int fit_structure_to_window(double frac)
{
   int i, first=1;
   double old_zoom=zoom, old_trx=trx, old_try=try;
   double minx=0,maxx=0,miny=0,maxy=0,spanx,spany,zx,zy,z;
   double cx,cy,win_cx,win_cy;

   if (winsizex<50 || winsizey<50 || extr<=0.0) return 0;
   if (frac<=0.0 || frac>0.98) frac=0.86;

   zoom=1.0;
   trx=0.0;
   try=0.0;
   calcproj();

   for (i=0;i<numwires;i++) {
      fit_accum_point(&wires[i].p0,&minx,&maxx,&miny,&maxy,&first);
      fit_accum_point(&wires[i].p1,&minx,&maxx,&miny,&maxy,&first);
   }
   for (i=0;i<numsurfaces;i++) {
      Point nodes[4];
      int n=0,k;
      Surface *su=surfaces+i;
      nodes[0]=su->p0;
      nodes[1]=su->p1;
      switch (su->type) {
         case SU_tri:
            nodes[2]=su->p2; n=3; break;
         case SU_quad:
            nodes[2]=su->p2; nodes[3]=su->p3; n=4; break;
         case SU_rect:
         case SU_arb:
         default:
            nodes[2].x=2*su->pc.x-su->p0.x;
            nodes[2].y=2*su->pc.y-su->p0.y;
            nodes[2].z=2*su->pc.z-su->p0.z;
            nodes[3].x=2*su->pc.x-su->p1.x;
            nodes[3].y=2*su->pc.y-su->p1.y;
            nodes[3].z=2*su->pc.z-su->p1.z;
            n=4;
            break;
      }
      for (k=0;k<n;k++) fit_accum_point(&nodes[k],&minx,&maxx,&miny,&maxy,&first);
   }

   if (first) {
      zoom=old_zoom; trx=old_trx; try=old_try; calcproj();
      return 0;
   }

   spanx=maxx-minx;
   spany=maxy-miny;
   if (spanx<1e-6) spanx=1.0;
   if (spany<1e-6) spany=1.0;

   zx=frac*(double)winsizex/spanx;
   zy=frac*(double)winsizey/spany;
   z=(zx<zy)?zx:zy;
   if (z<0.05) z=0.05;
   if (z>500.0) z=500.0;

   cx=(minx+maxx)/2.0;
   cy=(miny+maxy)/2.0;
   win_cx=0.5+(double)winsizex/2.0;
   win_cy=0.5+(double)winsizey/2.0;

   zoom=z;
   trx=-(cx-win_cx)/(double)winsize;
   try=-(cy-win_cy)/(double)winsize;
   calcproj();
   return 1;
}


void interpolate(double *p,double f,double *a,double *b)   /* interpolate linearly between two points in the window (f=0..1 -> *p=*a..*b) */
{
   p[0]=(1-f)*a[0]+f*b[0];
   p[1]=(1-f)*a[1]+f*b[1];
}



/* test whether a line through two points is "ascending" ( / ) as opposed to "descending" ( \ ) */
#define ascending(c1,c2) (((c2)[0]-(c1)[0])*((c2)[1]-(c1)[1])<0)

/* ------------------------- antenna structure drawing ------------------------------------------------------------------- */

static GdkColor c_text_black, c_text_white;
static int c_text_color_init=0;

static GdkColor *label_text_color(void)
{
   if (!c_text_color_init) {
      getcolor((char*)"black", &c_text_black);
      getcolor((char*)"white", &c_text_white);
      c_text_color_init=1;
   }
   return darkbg ? &c_text_white : &c_text_black;
}


/* Forward declaration: used by source/load clipping before surface routines. */
static double surface_depth(Surface *su);
static int point_hidden_by_opaque_surfaces(Point *pnt);
static int geometry_wire_hidden_by_opaque_surfaces(Wire *wi);

static int collect_wire_gap_positions(Wire *wi,double *fpos,int maxf)
{
   (void)wi;
   (void)fpos;
   (void)maxf;

   /* v1.89: do not cut geometry wires at LD markers.  The opaque-surface
      clipper already decides which wire sub-segments are visible, and the
      green LD square is drawn afterwards as a control-card annotation on top
      of the visible wire.  Cutting a generic marker gap here made the wire
      look disconnected at the load after the v1.88 sub-segment clipping fix. */
   return 0;
}

static int cmpdouble(const void *a,const void *b)
{
   double d = *(const double*)a - *(const double*)b;
   if (d<0.0) return -1;
   if (d>0.0) return 1;
   return 0;
}


static Point wire_point_at(Wire *wi,double f)
{
   Point p;
   if (f<0.0) f=0.0;
   if (f>1.0) f=1.0;
   p.x = wi->p0.x + f*(wi->p1.x-wi->p0.x);
   p.y = wi->p0.y + f*(wi->p1.y-wi->p0.y);
   p.z = wi->p0.z + f*(wi->p1.z-wi->p0.z);
   return p;
}

static int wire_point_hidden_by_opaque_surfaces(Wire *wi,double f)
{
   Point p;
   if (!wi || numsurfaces<=0 || surfaces==NULL || surfacemode==SMwire) return 0;
   p = wire_point_at(wi,f);
   return point_hidden_by_opaque_surfaces(&p);
}

static double wire_hidden_boundary(Wire *wi,double a,double b,int ha)
{
   int i,hm;
   double m;
   for (i=0;i<18;i++) {
      m = 0.5*(a+b);
      hm = wire_point_hidden_by_opaque_surfaces(wi,m);
      if (hm==ha) a=m; else b=m;
   }
   return 0.5*(a+b);
}

static int collect_wire_hidden_intervals(Wire *wi,double (*occ)[2],int maxocc)
{
   const int samples = 160;
   int n=0,k,h,prev_h;
   double t,prev_t,start=0.0,bound;

   if (!wi || numsurfaces<=0 || surfaces==NULL || surfacemode==SMwire || maxocc<=0) return 0;

   prev_t = 0.0;
   prev_h = wire_point_hidden_by_opaque_surfaces(wi,0.0);
   if (prev_h) start = 0.0;

   for (k=1;k<=samples;k++) {
      t = (double)k/(double)samples;
      h = wire_point_hidden_by_opaque_surfaces(wi,t);
      if (h!=prev_h) {
         bound = wire_hidden_boundary(wi,prev_t,t,prev_h);
         if (prev_h) {
            if (n<maxocc && bound>start+1.0e-6) {
               occ[n][0]=start;
               occ[n][1]=bound;
               n++;
            }
         } else {
            start = bound;
         }
         prev_h = h;
      }
      prev_t = t;
   }

   if (prev_h && n<maxocc && 1.0>start+1.0e-6) {
      occ[n][0]=start;
      occ[n][1]=1.0;
      n++;
   }
   return n;
}

static int subtract_wire_interval(double (*vis)[2],int nvis,int maxvis,double a,double b)
{
   double out[192][2];
   int i,n=0;

   if (a<0.0) a=0.0;
   if (b>1.0) b=1.0;
   if (b<=a+1.0e-7) return nvis;

   for (i=0;i<nvis;i++) {
      double v0=vis[i][0], v1=vis[i][1];
      if (b<=v0 || a>=v1) {
         if (n<maxvis) { out[n][0]=v0; out[n][1]=v1; n++; }
      } else {
         if (a>v0+1.0e-7 && n<maxvis) { out[n][0]=v0; out[n][1]=a; n++; }
         if (b<v1-1.0e-7 && n<maxvis) { out[n][0]=b; out[n][1]=v1; n++; }
      }
   }

   for (i=0;i<n;i++) {
      vis[i][0]=out[i][0];
      vis[i][1]=out[i][1];
   }
   return n;
}

static void draw_wire_with_marker_gaps_and_occlusion(Wire *wi,double c0[2],double c1[2],double *fpos,int npos)
{
   double vis[192][2], occ[128][2];
   double len,gapf,a[2],b[2];
   int nvis=1,nocc=0,i;

   len = sqrt((c1[0]-c0[0])*(c1[0]-c0[0]) + (c1[1]-c0[1])*(c1[1]-c0[1]));
   if (len<1e-6) return;

   vis[0][0]=0.0;
   vis[0][1]=1.0;

   nocc = collect_wire_hidden_intervals(wi,occ,128);
   for (i=0;i<nocc;i++)
      nvis = subtract_wire_interval(vis,nvis,192,occ[i][0],occ[i][1]);

   if (npos>0) {
      qsort(fpos,npos,sizeof(double),cmpdouble);
      gapf = 12.0/len;
      if (gapf<0.018) gapf=0.018;
      if (gapf>0.12) gapf=0.12;
      for (i=0;i<npos;i++)
         nvis = subtract_wire_interval(vis,nvis,192,fpos[i]-gapf,fpos[i]+gapf);
   }

   for (i=0;i<nvis;i++) {
      if (vis[i][1]<=vis[i][0]+1.0e-7) continue;
      interpolate(a,vis[i][0],c0,c1);
      interpolate(b,vis[i][1],c0,c1);
      DrawLine(a[0],a[1],b[0],b[1]);
   }
}

static void draw_ground_plane(void)
{
   Point p[4];
   double c[4][2], cc0[2], cc1[2];
   double hs;
   int i;

   if (!has_ground_plane) return;

   hs = extr_str * 1.20;
   if (hs<=0.0) hs = 1.0;

   p[0].x=-hs; p[0].y=-hs; p[0].z=0.0;
   p[1].x= hs; p[1].y=-hs; p[1].z=0.0;
   p[2].x= hs; p[2].y= hs; p[2].z=0.0;
   p[3].x=-hs; p[3].y= hs; p[3].z=0.0;
   for (i=0;i<4;i++) proj(&p[i],c[i]);

   SetForeground(&c_inactive);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<4;i++)
      DrawLine(c[i][0], c[i][1], c[(i+1)%4][0], c[(i+1)%4][1]);

   proj(&p[0],cc0); proj(&p[2],cc1); DrawLine(cc0[0], cc0[1], cc1[0], cc1[1]);
   proj(&p[1],cc0); proj(&p[3],cc1); DrawLine(cc0[0], cc0[1], cc1[0], cc1[1]);
}

typedef struct {
   Wire *wi;
   double depth;
} WireVis;

static double wire_depth(Wire *wi)
{
   Point pc;
   pc.x=0.5*(wi->p0.x+wi->p1.x);
   pc.y=0.5*(wi->p0.y+wi->p1.y);
   pc.z=0.5*(wi->p0.z+wi->p1.z);
   return Zx*pc.x + Zy*pc.y + Zz*pc.z;
}

/* v58: automatic front peeling for closed/solid surface structures.
   gefans is orthographic, so zooming does not literally move a camera.
   To mimic moving into a closed body, when zoom gets high enough we advance
   a view-normal clip plane from the front of the model toward the back and
   skip objects in front of it.  This lets outer filled surfaces disappear and
   reveal inner structures during deep zoom-in. */
double peel_zoom_start=8.3;   /* front-peel start zoom; slider range 0.5..80 */
int peel_zoom_enabled=0;     /* default disabled; enable from File -> Settings */


static double point_depth(Point *p)
{
   return Zx*p->x + Zy*p->y + Zz*p->z;
}

static void update_depth_clip_range(void)
{
   int first=1;
   Wire *wi;
   Surface *su;
   double d;
   Point pc;

   depth_clip_min=0.0;
   depth_clip_max=0.0;

   for (wi=wires; wi<wires+numwires; wi++) {
      pc.x=0.5*(wi->p0.x+wi->p1.x);
      pc.y=0.5*(wi->p0.y+wi->p1.y);
      pc.z=0.5*(wi->p0.z+wi->p1.z);
      d=point_depth(&pc);
      if (first) { depth_clip_min=depth_clip_max=d; first=0; }
      else {
         if (d<depth_clip_min) depth_clip_min=d;
         if (d>depth_clip_max) depth_clip_max=d;
      }
   }

   for (su=surfaces; su<surfaces+numsurfaces; su++) {
      d=point_depth(&su->pc);
      if (first) { depth_clip_min=depth_clip_max=d; first=0; }
      else {
         if (d<depth_clip_min) depth_clip_min=d;
         if (d>depth_clip_max) depth_clip_max=d;
      }
   }

   depth_clip_valid=1;
}

static int front_clip_enabled(void)
{
   /* Only apply to filled surface modes; wire-only views should remain a
      faithful transparent geometry view. */
   return (peel_zoom_enabled && numsurfaces>0 && surfacemode!=SMwire && zoom>peel_zoom_start);
}

static double front_clip_plane(void)
{
   double t, denom;
   if (!depth_clip_valid) update_depth_clip_range();
   if (depth_clip_max-depth_clip_min < 1e-12) return depth_clip_max + 1.0;

   /* v58n: make the 2..40 slider range meaningful in the clipping logic too.
      The slider sets the zoom where peeling starts; the progression then uses
      a zoom span derived from the full slider range instead of any old 20-ish
      implicit limit.  If the start value is very high, still keep a finite
      progression span. */
   {
      double peel_zoom_full = 80.0;
      if (peel_zoom_full < peel_zoom_start*1.75) peel_zoom_full = peel_zoom_start*1.75;
      denom=log(peel_zoom_full/peel_zoom_start);
   }
   t=log(zoom/peel_zoom_start)/denom;
   if (t<0.0) t=0.0;
   if (t>0.92) t=0.92;

   /* Larger depth is closer to the eye; as t grows, move the plane inward. */
   return depth_clip_max - t*(depth_clip_max-depth_clip_min);
}

static int depth_front_clipped(double d)
{
   if (!front_clip_enabled()) return 0;
   return d > front_clip_plane();
}

static int cmp_wire_vis(const void *a, const void *b)
{
   const WireVis *wa=(const WireVis *)a;
   const WireVis *wb=(const WireVis *)b;
   if (wa->depth < wb->depth) return -1;
   if (wa->depth > wb->depth) return 1;
   return 0;
}

static void project_surface(Surface *su, Point2D poly[4], int *npts);

static void draw_highlighted_wire_segment(Wire *wi,int elem,int lw)
{
   int ns,k;
   Point p0,p1;
   double c0[2],c1[2];
   if (!wi || elem<=0) return;
   ns=(wi->ns>0)?wi->ns:1;
   if (elem<wi->abs || elem>=wi->abs+ns) return;
   k=elem-wi->abs;
   p0.x=wi->p0.x + ((double)k/(double)ns)*(wi->p1.x-wi->p0.x);
   p0.y=wi->p0.y + ((double)k/(double)ns)*(wi->p1.y-wi->p0.y);
   p0.z=wi->p0.z + ((double)k/(double)ns)*(wi->p1.z-wi->p0.z);
   p1.x=wi->p0.x + ((double)(k+1)/(double)ns)*(wi->p1.x-wi->p0.x);
   p1.y=wi->p0.y + ((double)(k+1)/(double)ns)*(wi->p1.y-wi->p0.y);
   p1.z=wi->p0.z + ((double)(k+1)/(double)ns)*(wi->p1.z-wi->p0.z);
   proj(&p0,c0); proj(&p1,c1);
   SetForeground(&c_gain);
   SetLineAttributes(lw+3, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(c0[0],c0[1],c1[0],c1[1]);
}

static int surface_is_highlighted(Surface *su)
{
   int label;
   if (!su) return 0;
   label=draw_surface_nec_element_number(su);
   return (label>0 && ((show_edge_elem>0 && label==show_edge_elem) ||
                       (current_info_surface_elem>0 && label==current_info_surface_elem)));
}

static void draw_highlighted_surface_outline(Surface *su)
{
   Point2D poly[4];
   int npts,i;
   if (!surface_is_highlighted(su)) return;
   project_surface(su, poly, &npts);
   SetForeground(&c_gain);
   SetLineAttributes(3, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<npts;i++)
      DrawLine(poly[i].x, poly[i].y, poly[(i+1)%npts].x, poly[(i+1)%npts].y);
}

static int projected_point_in_triangle_depth(double x,double y,
                                             Point2D *a,Point2D *b,Point2D *c,
                                             double za,double zb,double zc,
                                             double *zout)
{
   double den,wa,wb,wc;
   den = (b->y-c->y)*(a->x-c->x) + (c->x-b->x)*(a->y-c->y);
   if (fabs(den)<1.0e-9) return 0;
   wa = ((b->y-c->y)*(x-c->x) + (c->x-b->x)*(y-c->y)) / den;
   wb = ((c->y-a->y)*(x-c->x) + (a->x-c->x)*(y-c->y)) / den;
   wc = 1.0 - wa - wb;
   if (wa < -1.0e-7 || wb < -1.0e-7 || wc < -1.0e-7) return 0;
   if (zout) *zout = wa*za + wb*zb + wc*zc;
   return 1;
}

static int surface_occludes_projected_point(Surface *su,double x,double y,double zpoint)
{
   Point2D poly[4];
   Point nodes[4];
   double z[4], zsurf=0.0, tol;
   int npts, i;

   if (!su) return 0;
   project_surface(su, poly, &npts);
   if (npts<3) return 0;

   nodes[0]=su->p0;
   nodes[1]=su->p1;
   if (su->type==SU_tri) {
      nodes[2]=su->p2;
   } else if (su->type==SU_quad) {
      nodes[2]=su->p2;
      nodes[3]=su->p3;
   } else {
      nodes[2].x=2*su->pc.x-su->p0.x;
      nodes[2].y=2*su->pc.y-su->p0.y;
      nodes[2].z=2*su->pc.z-su->p0.z;
      nodes[3].x=2*su->pc.x-su->p1.x;
      nodes[3].y=2*su->pc.y-su->p1.y;
      nodes[3].z=2*su->pc.z-su->p1.z;
   }
   for (i=0;i<npts;i++)
      z[i]=Zx*nodes[i].x + Zy*nodes[i].y + Zz*nodes[i].z;

   tol=(extr_str>0.0 ? extr_str : (extr>0.0 ? extr : 1.0))*1.0e-5;
   if (tol<1.0e-8) tol=1.0e-8;

   if (projected_point_in_triangle_depth(x,y,&poly[0],&poly[1],&poly[2],z[0],z[1],z[2],&zsurf) &&
       zsurf > zpoint + tol)
      return 1;
   if (npts==4 &&
       projected_point_in_triangle_depth(x,y,&poly[0],&poly[2],&poly[3],z[0],z[2],z[3],&zsurf) &&
       zsurf > zpoint + tol)
      return 1;
   return 0;
}

static int point_hidden_by_opaque_surfaces(Point *pnt)
{
   double c[2], zpoint;
   int i;

   if (!pnt || numsurfaces<=0 || surfaces==NULL || surfacemode==SMwire) return 0;
   proj(pnt,c);
   zpoint = Zx*pnt->x + Zy*pnt->y + Zz*pnt->z;
   for (i=0;i<numsurfaces;i++) {
      double d=surface_depth(surfaces+i);
      if (depth_front_clipped(d)) continue;
      if (surface_occludes_projected_point(surfaces+i,c[0],c[1],zpoint))
         return 1;
   }
   return 0;
}

static int geometry_wire_hidden_by_opaque_surfaces(Wire *wi)
{
   Point pm;

   if (!wi || numsurfaces<=0 || surfaces==NULL || surfacemode==SMwire) return 0;
   pm.x=0.5*(wi->p0.x+wi->p1.x);
   pm.y=0.5*(wi->p0.y+wi->p1.y);
   pm.z=0.5*(wi->p0.z+wi->p1.z);

   /* Suppress geometry wires only when the complete representative wire
      sample is hidden behind opaque patches.  EX/LD markers are still drawn
      later because they are control-card annotations, not geometry-card
      conductors. */
   return point_hidden_by_opaque_surfaces(&wi->p0) &&
          point_hidden_by_opaque_surfaces(&pm) &&
          point_hidden_by_opaque_surfaces(&wi->p1);
}

static void draw_wire_basic(Wire *wi)
{
   double c0[2],c1[2];
   char s[20];
   double pix_per_len;
   int lw=2;

   if (!wi) return;
   if (depth_front_clipped(wire_depth(wi))) return;
   if (geometry_wire_hidden_by_opaque_surfaces(wi)) return;

   SetForeground(&c_wire);
   pix_per_len=((winsizey<winsizex)?winsizey:winsizex)*zoom/(3.0*extr);
   proj(&wi->p0,c0);
   proj(&wi->p1,c1);
   if (wi->rad>0.0) {
      lw=(int)(0.25*wi->rad*pix_per_len + 0.5);
      if (lw<2) lw=2;
      if (lw>7) lw=7;
   }
   SetLineAttributes(lw, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   {
      double fpos[16];
      int npos;
      npos = collect_wire_gap_positions(wi,fpos,16);
      draw_wire_with_marker_gaps_and_occlusion(wi,c0,c1,fpos,npos);
   }
   if (!quick) {
      if (mesh_info_wire_elem>0) draw_highlighted_wire_segment(wi,mesh_info_wire_elem,lw);
      if (current_info_wire_elem>0) draw_highlighted_wire_segment(wi,current_info_wire_elem,lw);
      SetLineAttributes(lw, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   }
   if (structplot==SPwireelem && !quick) {
      int k, ns=(wi->ns>0)?wi->ns:1;
      double dx=c1[0]-c0[0], dy=c1[1]-c0[1];
      double len=sqrt(dx*dx+dy*dy);
      double nx=10.0, ny=0.0;
      double off;
      if (len>1.0e-9) { nx=-dy/len; ny=dx/len; }
      /* Keep labels off the wire.  At strong zoom-in they can sit a little
         farther from the conductor; at zoom-out keep the offset small so the
         labels do not drift across the screen. */
      off = 6.0 + 0.012*pix_per_len;
      if (off<6.0) off=6.0;
      if (off>18.0) off=18.0;
      SetForeground(label_text_color());
      for (k=0;k<ns;k++) {
         double t=((double)k+0.5)/(double)ns;
         double x=c0[0]+t*(c1[0]-c0[0]) + nx*off;
         double y=c0[1]+t*(c1[1]-c0[1]) + ny*off;
         sprintf(s,"%i",draw_wire_nec_element_number(wi,wi->abs+k));
         X_DrawStringSmallBold(x,y,s,0.5,0.5);
      }
   }
   if (structplot==SPtags && !quick && wi->itg>0 && wi->dispnr) {
      sprintf(s,"%i",wi->itg);
      SetForeground(label_text_color());
      if (ascending(c0,c1))
         X_DrawStringBold((c0[0]+c1[0])/2+2,(c0[1]+c1[1])/2,s,0,0);
      else
         X_DrawStringBold((c0[0]+c1[0])/2+2,(c0[1]+c1[1])/2,s,0,1);
   }
   if (!quick && mesh_info_wire_elem>0) {
      int ns=(wi->ns>0)?wi->ns:1;
      if (mesh_info_wire_elem>=wi->abs && mesh_info_wire_elem<wi->abs+ns) {
         int k=mesh_info_wire_elem-wi->abs;
         double t=((double)k+0.5)/(double)ns;
         double x=c0[0]+t*(c1[0]-c0[0]);
         double y=c0[1]+t*(c1[1]-c0[1]);
         double vx=c1[0]-c0[0], vy=c1[1]-c0[1];
         double len=sqrt(vx*vx+vy*vy);
         double nx=0.0, ny=-1.0, tx=1.0, ty=0.0;
         double off=26.0;
         if (len>1e-9) {
            tx=vx/len; ty=vy/len;
            nx=-ty; ny=tx;
         }
         /* Keep the selected wire labels away from the wire and from each
            other.  Put element and tag on separate rows and offset them far
            enough from dense wire-grid lines to remain readable. */
         off=42.0;
         SetForeground(label_text_color());
         sprintf(s,"E%d",draw_wire_nec_element_number(wi,mesh_info_wire_elem));
         X_DrawStringMedBold(x+nx*off - tx*24.0, y+ny*off - ty*24.0 - 14.0, s, 0.5, 1.0);
         sprintf(s,"S%d",mesh_info_wire_seg);
         X_DrawStringMedBold(x+nx*off, y+ny*off, s, 0.5, 0.5);
         sprintf(s,"T%d",mesh_info_wire_tag);
         X_DrawStringMedBold(x+nx*off + tx*24.0, y+ny*off + ty*24.0 + 14.0, s, 0.5, 0.0);
      }
   }
}

void draw_wires(void)                /* draw the wires of the antenna */
{
   Wire *wi;

   if (numwires==0) return;
   for (wi=wires;wi<wires+numwires;wi++)
      draw_wire_basic(wi);
   SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
}


static void draw_load_cube_marker(double x0,double y0,double x1,double y1,int draw_wire_stubs)
{
   static int colors_init=0;
   static GdkColor c_ld_fill, c_ld_outline;
   Point2D p[4];
   double dx,dy,segpix,cx,cy,sz,ux,uy,t,bx0,by0,bx1,by1;

   if (!colors_init) {
      getcolor((char*)"#00c000", &c_ld_fill);
      getcolor((char*)"#003800", &c_ld_outline);
      colors_init=1;
   }

   dx=x1-x0; dy=y1-y0;
   segpix=sqrt(dx*dx+dy*dy);
   if (segpix<1e-9) return;
   cx=0.5*(x0+x1); cy=0.5*(y0+y1);

   /* Small green square with visible outline.  Keep the LD marker on
      the same projected-scale rule as the wire EX marker base, but with
      a smaller clamp so a coincident source marker is not hidden when the
      whole structure is fitted in the window. */
   sz = 0.30 * segpix;
   if (sz < 3.0) sz = 3.0;
   if (sz > 8.0) sz = 8.0;

   p[0].x=cx-0.5*sz; p[0].y=cy-0.5*sz;
   p[1].x=cx+0.5*sz; p[1].y=cy-0.5*sz;
   p[2].x=cx+0.5*sz; p[2].y=cy+0.5*sz;
   p[3].x=cx-0.5*sz; p[3].y=cy+0.5*sz;

   /* Find where the projected wire intersects the square boundary so the
      wire visibly reaches the marker on both sides. */
   ux=dx/segpix; uy=dy/segpix;
   t = 0.5*sz / ((fabs(ux)>fabs(uy)) ? fabs(ux) : fabs(uy));
   bx0 = cx - t*ux; by0 = cy - t*uy;
   bx1 = cx + t*ux; by1 = cy + t*uy;

   SetForeground(&c_ld_fill);
   FillPolygon(p,4);

   if (draw_wire_stubs) {
      SetForeground(&c_wire);
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      DrawLine(x0,y0,bx0,by0);
      DrawLine(bx1,by1,x1,y1);
   }

   SetForeground(&c_ld_outline);
   DrawLine(p[0].x,p[0].y,p[1].x,p[1].y);
   DrawLine(p[1].x,p[1].y,p[2].x,p[2].y);
   DrawLine(p[2].x,p[2].y,p[3].x,p[3].y);
   DrawLine(p[3].x,p[3].y,p[0].x,p[0].y);
}

void draw_loads(void)                 /* (re)draw loaded wires */
{
   Load *lo;
   double c0[2],c1[2],c2[2],c3[2];

   if (numloads==0) return;
   for (lo=loads;lo<loads+numloads;lo++) {
      if (lo->wire && depth_front_clipped(wire_depth(lo->wire))) continue;
      proj(&lo->wire->p0,c0);
      proj(&lo->wire->p1,c1);
      if (lo->wire->ns>0) {
         interpolate(c2,(double)(lo->firstseg-1)/(lo->wire->ns),c0,c1);
         interpolate(c3,(double)lo->lastseg/(lo->wire->ns),c0,c1);
      } else {
         c2[0]=c0[0]; c2[1]=c0[1];
         c3[0]=c1[0]; c3[1]=c1[1];
      }
      draw_load_cube_marker(c2[0], c2[1], c3[0], c3[1], 0);
   }
}

void proj_segment(Wire *wire,int seg,double *c0,double *c1)
{
   if (wire->ns>0) {
      double d0[2],d1[2];
      proj(&wire->p0,d0);
      proj(&wire->p1,d1);
      interpolate(c0,(double)(seg-1)/(wire->ns),d0,d1);
      interpolate(c1,(double)seg/(wire->ns),d0,d1);
   } else {
      proj(&wire->p0,c0);
      proj(&wire->p1,c1);
   }
}

static void project_surface(Surface *su, Point2D poly[4], int *npts);

static void draw_surface_exci_arrow(Surface *su,int edge)
{
   Point2D poly[4], tri[3];
   double cc[2], mx, my, ex0, ey0, ex1, ey1, tx, ty, nx, ny;
   double edgelen, nlen, base_len, head_len;
   int npts, i;

   if (!su) return;
   project_surface(su, poly, &npts);
   if (edge<1 || edge>npts) return;

   /* NEC5GI edge-number convention used by show-edges:
      visual edge 0 is NEC edge npts, visual edge 1 is NEC edge 1, etc. */
   i = edge % npts;
   ex0 = poly[i].x;
   ey0 = poly[i].y;
   ex1 = poly[(i+1)%npts].x;
   ey1 = poly[(i+1)%npts].y;
   mx = 0.5*(ex0 + ex1);
   my = 0.5*(ey0 + ey1);
   proj(&su->pc, cc);

   tx = ex1 - ex0;
   ty = ey1 - ey0;
   edgelen = sqrt(tx*tx + ty*ty);
   if (edgelen < 1e-6) return;
   tx /= edgelen;
   ty /= edgelen;

   /* Inward direction from edge midpoint toward the element centre. */
   nx = cc[0] - mx;
   ny = cc[1] - my;
   nlen = sqrt(nx*nx + ny*ny);
   if (nlen < 1e-6) {
      nx = -ty;
      ny =  tx;
      nlen = 1.0;
   }
   nx /= nlen;
   ny /= nlen;

   /* Patch-edge EX marker: triangular marker with one full side exactly on
      the selected patch edge.  It scales with the projected edge length and
      uses a soft minimum so it does not dominate at strong zoom-out. */
   base_len = 0.90 * edgelen;
   if (base_len < 6.0) base_len = (edgelen < 6.0) ? edgelen : 6.0;
   if (base_len > 51.0) base_len = 51.0;
   head_len = 0.55 * base_len;
   if (head_len < 4.0) head_len = 4.0;
   if (head_len > 27.0) head_len = 27.0;

   tri[0].x = mx - 0.5*base_len*tx;
   tri[0].y = my - 0.5*base_len*ty;
   tri[1].x = mx + 0.5*base_len*tx;
   tri[1].y = my + 0.5*base_len*ty;
   tri[2].x = mx + head_len*nx;
   tri[2].y = my + head_len*ny;

   SetForeground(&c_gain);
   FillPolygon(tri,3);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(tri[0].x,tri[0].y,tri[1].x,tri[1].y);
   DrawLine(tri[1].x,tri[1].y,tri[2].x,tri[2].y);
   DrawLine(tri[2].x,tri[2].y,tri[0].x,tri[0].y);
}

static void draw_wire_exci_cone(Wire *wire,int seg,int endflag)
{
   double c0[2], c1[2], locx, locy, tipx, tipy, basex, basey, tx, ty, len, nx, ny;
   double cone_h, cone_w, bx, by;
   Point2D tri[3];

   if (!wire) return;
   proj_segment(wire, seg, c0, c1);

   /* EX I4 placement:
      0 (or missing): NEC-2/3/4 style source at the centre of the segment.
      1: NEC-5 source at segment start.
      2: NEC-5 source at segment end. */
   if (endflag==1) {
      locx = c0[0]; locy = c0[1];
   } else if (endflag==2) {
      locx = c1[0]; locy = c1[1];
   } else {
      locx = 0.5*(c0[0]+c1[0]);
      locy = 0.5*(c0[1]+c1[1]);
   }

   /* Wire EX source direction is now defined strictly by the wire geometry:
      from the first endpoint that defines the wire (p0) toward the second
      endpoint (p1).  Do not flip by dominant coordinate sign; that made some
      wires point opposite to the user's NEC geometry definition. */
   tx = c1[0]-c0[0];
   ty = c1[1]-c0[1];
   len = sqrt(tx*tx + ty*ty);
   if (len < 1e-6) return;
   tx /= len; ty /= len;
   nx = -ty; ny = tx;

   cone_h = 0.42 * len;
   if (cone_h < 4.0) cone_h = 4.0;
   if (cone_h > 32.0) cone_h = 32.0;
   cone_w = 0.72 * cone_h;
   if (cone_w < 3.0) cone_w = 3.0;
   if (cone_w > 22.0) cone_w = 22.0;

   /* Place the base centre exactly at the EX location and point the cone tip
      in the projected p0->p1 direction. */
   basex = locx;
   basey = locy;
   tipx = basex + cone_h*tx;
   tipy = basey + cone_h*ty;
   bx = 0.5 * cone_w * nx;
   by = 0.5 * cone_w * ny;

   tri[0].x = tipx;        tri[0].y = tipy;
   tri[1].x = basex + bx;  tri[1].y = basey + by;
   tri[2].x = basex - bx;  tri[2].y = basey - by;

   SetForeground(&c_gain);
   FillPolygon(tri,3);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(tri[0].x,tri[0].y,tri[1].x,tri[1].y);
   DrawLine(tri[1].x,tri[1].y,tri[2].x,tri[2].y);
   DrawLine(tri[2].x,tri[2].y,tri[0].x,tri[0].y);
}

void draw_excis(void)                 /* (re)draw sources/excitations */
{
   Exci *ex;

   if (numexcis==0) return;
   for (ex=excis;ex<excis+numexcis;ex++) {
      if (ex->is_surface) {
         if (ex->surf && depth_front_clipped(surface_depth(ex->surf))) continue;
         draw_surface_exci_arrow(ex->surf, ex->edge);
      } else if (ex->wire) {
         if (depth_front_clipped(wire_depth(ex->wire))) continue;
         draw_wire_exci_cone(ex->wire, ex->seg, ex->edge);
      }
   }
}

void draw_netws(void)                 /* (re)draw networks and transmission lines */
{
   Netw *ne;
   double c10[2],c11[2],c20[2],c21[2];  /* endpoints of relevant wires */

   if (numnetws==0) return;
   SetForeground(&c_netw);
   for (ne=netws;ne<netws+numnetws;ne++) {
      if ((ne->wire1 && depth_front_clipped(wire_depth(ne->wire1))) ||
          (ne->wire2 && depth_front_clipped(wire_depth(ne->wire2)))) continue;
      proj_segment(ne->wire1, ne->seg1, c10, c11);
      proj_segment(ne->wire2, ne->seg2, c20, c21);
      if (ne->type==1) {
         SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         DrawLine(c10[0], c10[1], c20[0], c20[1]);
         DrawLine(c11[0], c11[1], c21[0], c21[1]);
      } else if (ne->type==-1) {
         SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         DrawLine(c10[0], c10[1], c21[0], c21[1]);
         DrawLine(c11[0], c11[1], c20[0], c20[1]);
      } else {
         double d1[2],d2[2];
         interpolate(d1,0.5,c10,c11);
         interpolate(d2,0.5,c20,c21);
         SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
         DrawLine(d1[0], d1[1], d2[0], d2[1]);
      }
   }
}


typedef struct {
   Surface *su;
   double depth;
} SurfaceVis;

static void project_surface(Surface *su, Point2D poly[4], int *npts)
{
   double c0[2],c1[2],c2[2],c3[2],cc[2];

   proj(&su->pc,cc);
   proj(&su->p0,c0);
   proj(&su->p1,c1);
   switch (su->type) {
      case SU_rect:
      case SU_arb:
         c2[0]=2*cc[0]-c0[0]; c2[1]=2*cc[1]-c0[1];
         c3[0]=2*cc[0]-c1[0]; c3[1]=2*cc[1]-c1[1];
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         poly[3].x=c3[0]; poly[3].y=c3[1];
         *npts=4;
         break;
      case SU_quad:
         proj(&su->p3,c3);
         proj(&su->p2,c2);
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         poly[3].x=c3[0]; poly[3].y=c3[1];
         *npts=4;
         break;
      case SU_tri:
      default:
         proj(&su->p2,c2);
         poly[0].x=c0[0]; poly[0].y=c0[1];
         poly[1].x=c1[0]; poly[1].y=c1[1];
         poly[2].x=c2[0]; poly[2].y=c2[1];
         *npts=3;
         break;
   }
}

static int surface_nodes(Surface *su, Point nodes[4])
{
   if (!su) return 0;
   nodes[0]=su->p0;
   nodes[1]=su->p1;
   switch (su->type) {
      case SU_tri:
         nodes[2]=su->p2;
         return 3;
      case SU_quad:
         nodes[2]=su->p2;
         nodes[3]=su->p3;
         return 4;
      case SU_rect:
      case SU_arb:
      default:
         nodes[2].x=2*su->pc.x-su->p0.x;
         nodes[2].y=2*su->pc.y-su->p0.y;
         nodes[2].z=2*su->pc.z-su->p0.z;
         nodes[3].x=2*su->pc.x-su->p1.x;
         nodes[3].y=2*su->pc.y-su->p1.y;
         nodes[3].z=2*su->pc.z-su->p1.z;
         return 4;
   }
}

static double surface_depth(Surface *su)
{
   return Zx*su->pc.x + Zy*su->pc.y + Zz*su->pc.z;
}

static void draw_surface_tag(Surface *su)
{
   double cc[2];
   char s[32];

   int label;

   if (quick) return;
   label = draw_surface_nec_element_number(su);
   if (label<=0) return;
   proj(&su->pc,cc);
   snprintf(s,sizeof(s),"%i",label);
   SetForeground(label_text_color());
   X_DrawStringMedBold(cc[0],cc[1],s,0.5,0.5);
}

static void draw_surface_edge_numbers(Surface *su)
{
   Point2D poly[4];
   int npts, i, label, edgenr;
   char s[32];

   if (quick || show_edge_elem<=0) return;
   label = draw_surface_nec_element_number(su);
   if (label != show_edge_elem) return;

   project_surface(su, poly, &npts);
   SetForeground(label_text_color());
   for (i=0;i<npts;i++) {
      double mx = 0.5*(poly[i].x + poly[(i+1)%npts].x);
      double my = 0.5*(poly[i].y + poly[(i+1)%npts].y);
      /* NEC5GI numbers surface edges starting with the closing edge and then
         continuing around the element. For projected polygon order p0,p1,...
         this means: p0-p1 -> n, p1-p2 -> 1, p2-p3 -> 2, ... */
      edgenr = ((i + npts - 1) % npts) + 1;
      snprintf(s, sizeof(s), "%i", edgenr);
      X_DrawStringMedBold(mx, my, s, 0.5, 0.5);
   }
}

static void draw_surface_node_numbers(Surface *su)
{
   Point nodes[4];
   double c[2];
   int npts, i, label;
   char s[16];

   if (quick || show_node_elem<=0) return;
   label = draw_surface_nec_element_number(su);
   if (label != show_node_elem) return;

   npts = surface_nodes(su, nodes);
   SetForeground(label_text_color());
   for (i=0;i<npts;i++) {
      proj(&nodes[i], c);
      snprintf(s, sizeof(s), "%d", i+1);
      X_DrawStringMedBold(c[0], c[1], s, 0.5, 0.5);
   }
}

static void draw_mesh_info_surface_elem_number(Surface *su)
{
   double c[2];
   int label;
   char s[32];

   if (quick || show_edge_elem<=0 || show_node_elem<=0) return;
   label = draw_surface_nec_element_number(su);
   if (label != show_edge_elem) return;

   proj(&su->pc, c);
   SetForeground(label_text_color());
   snprintf(s, sizeof(s), "E%d", label);
   X_DrawStringMedBold(c[0], c[1]-10.0, s, 0.5, 0.5);
   snprintf(s, sizeof(s), "T%d", su->itg);
   X_DrawStringMedBold(c[0], c[1]+10.0, s, 0.5, 0.5);
}

static int cmp_surface_vis(const void *a, const void *b)
{
   const SurfaceVis *sa=(const SurfaceVis *)a;
   const SurfaceVis *sb=(const SurfaceVis *)b;
   if (sa->depth < sb->depth) return -1;
   if (sa->depth > sb->depth) return 1;
   return 0;
}

static void draw_surface_edges_only(Surface *su)
{
   Point2D poly[4];
   int npts, i;

   project_surface(su, poly, &npts);
   SetForeground(&c_wire);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<npts;i++)
      DrawLine(poly[i].x, poly[i].y, poly[(i+1)%npts].x, poly[(i+1)%npts].y);
   if (!quick) draw_highlighted_surface_outline(su);
}


typedef struct {
   Point a,b;
} CachedSurfaceEdge;

static CachedSurfaceEdge *surface_edge_cache=NULL;
static int surface_edge_cache_n=0;
static int surface_edge_cache_cap=0;
static Surface *surface_edge_cache_surfaces=NULL;
static int surface_edge_cache_numsurfaces=-1;
static Point surface_edge_cache_first_p0={0,0,0};
static Point surface_edge_cache_last_pc={0,0,0};

static int point_compare_lex(Point *a, Point *b)
{
   if (a->x < b->x) return -1;
   if (a->x > b->x) return 1;
   if (a->y < b->y) return -1;
   if (a->y > b->y) return 1;
   if (a->z < b->z) return -1;
   if (a->z > b->z) return 1;
   return 0;
}

static int cached_edge_compare(const void *va,const void *vb)
{
   const CachedSurfaceEdge *a=(const CachedSurfaceEdge *)va;
   const CachedSurfaceEdge *b=(const CachedSurfaceEdge *)vb;
   int c=point_compare_lex((Point *)&a->a,(Point *)&b->a);
   if (c) return c;
   return point_compare_lex((Point *)&a->b,(Point *)&b->b);
}

static int point_close(Point *a,Point *b,double tol)
{
   return fabs(a->x-b->x)<=tol && fabs(a->y-b->y)<=tol && fabs(a->z-b->z)<=tol;
}

static int cached_edges_same(CachedSurfaceEdge *a,CachedSurfaceEdge *b,double tol)
{
   return point_close(&a->a,&b->a,tol) && point_close(&a->b,&b->b,tol);
}

static void canonicalize_edge(CachedSurfaceEdge *e)
{
   if (point_compare_lex(&e->b,&e->a)<0) {
      Point t=e->a;
      e->a=e->b;
      e->b=t;
   }
}

static int rebuild_surface_edge_cache(void)
{
   CachedSurfaceEdge *tmp;
   int maxedges,i,k,ntmp=0,nuniq=0;
   double tol;

   surface_edge_cache_n=0;
   surface_edge_cache_surfaces=surfaces;
   surface_edge_cache_numsurfaces=numsurfaces;
   if (numsurfaces>0 && surfaces) {
      surface_edge_cache_first_p0=surfaces[0].p0;
      surface_edge_cache_last_pc=surfaces[numsurfaces-1].pc;
   }

   if (numsurfaces<=0 || !surfaces) return 1;
   maxedges=4*numsurfaces;
   tmp=(CachedSurfaceEdge *)malloc((size_t)maxedges*sizeof(CachedSurfaceEdge));
   if (!tmp) return 0;

   for (i=0;i<numsurfaces;i++) {
      Point nodes[4];
      int n=surface_nodes(surfaces+i,nodes);
      if (n<2) continue;
      for (k=0;k<n;k++) {
         tmp[ntmp].a=nodes[k];
         tmp[ntmp].b=nodes[(k+1)%n];
         canonicalize_edge(&tmp[ntmp]);
         ntmp++;
      }
   }

   if (ntmp<=0) { free(tmp); return 1; }
   qsort(tmp,ntmp,sizeof(CachedSurfaceEdge),cached_edge_compare);

   tol=(extr_str>0.0 ? extr_str : (extr>0.0 ? extr : 1.0))*1.0e-8;
   if (tol<1.0e-10) tol=1.0e-10;

   for (i=0;i<ntmp;i++) {
      if (nuniq==0 || !cached_edges_same(&tmp[i],&tmp[nuniq-1],tol))
         tmp[nuniq++]=tmp[i];
   }

   if (surface_edge_cache_cap<nuniq) {
      CachedSurfaceEdge *newcache=(CachedSurfaceEdge *)realloc(surface_edge_cache,(size_t)nuniq*sizeof(CachedSurfaceEdge));
      if (!newcache) { free(tmp); return 0; }
      surface_edge_cache=newcache;
      surface_edge_cache_cap=nuniq;
   }
   memcpy(surface_edge_cache,tmp,(size_t)nuniq*sizeof(CachedSurfaceEdge));
   surface_edge_cache_n=nuniq;
   free(tmp);
   return 1;
}

static int ensure_surface_edge_cache(void)
{
   double tol;
   if (surface_edge_cache_surfaces!=surfaces || surface_edge_cache_numsurfaces!=numsurfaces)
      return rebuild_surface_edge_cache();
   if (numsurfaces<=0 || !surfaces) return 1;
   tol=(extr_str>0.0 ? extr_str : (extr>0.0 ? extr : 1.0))*1.0e-8;
   if (tol<1.0e-10) tol=1.0e-10;
   if (!point_close(&surface_edge_cache_first_p0,&surfaces[0].p0,tol) ||
       !point_close(&surface_edge_cache_last_pc,&surfaces[numsurfaces-1].pc,tol))
      return rebuild_surface_edge_cache();
   return 1;
}

static void draw_cached_surface_wire_edges(void)
{
   int i;
   double c0[2],c1[2];

   if (!ensure_surface_edge_cache() || surface_edge_cache_n<=0) {
      Surface *su;
      for (su=surfaces;su<surfaces+numsurfaces;su++) {
         if (depth_front_clipped(surface_depth(su))) continue;
         draw_surface_edges_only(su);
      }
      return;
   }

   SetForeground(&c_wire);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<surface_edge_cache_n;i++) {
      Point mid;
      mid.x=0.5*(surface_edge_cache[i].a.x+surface_edge_cache[i].b.x);
      mid.y=0.5*(surface_edge_cache[i].a.y+surface_edge_cache[i].b.y);
      mid.z=0.5*(surface_edge_cache[i].a.z+surface_edge_cache[i].b.z);
      if (depth_front_clipped(Zx*mid.x + Zy*mid.y + Zz*mid.z)) continue;
      proj(&surface_edge_cache[i].a,c0);
      proj(&surface_edge_cache[i].b,c1);
      DrawLine(c0[0],c0[1],c1[0],c1[1]);
   }
}

static double clamp01(double x)
{
   if (x<0.0) return 0.0;
   if (x>1.0) return 1.0;
   return x;
}

static void surface_fill_color(Surface *su, GdkColor *dst)
{
   Point a,b,n;
   double nx,ny,nz,nlen, dot, shade;
   /* A slightly off-axis light source gives subtle 3D depth cues even when
      patch grid lines are hidden (View->Surface).  This helps curved meshes,
      such as reflectors or dishes, read as 3D surfaces instead of flat disks. */
   const double lx=-0.35, ly=0.30, lz=0.88;

   a.x=su->p1.x-su->p0.x; a.y=su->p1.y-su->p0.y; a.z=su->p1.z-su->p0.z;
   if (su->type==SU_tri || su->type==SU_quad) {
      b.x=su->p2.x-su->p0.x; b.y=su->p2.y-su->p0.y; b.z=su->p2.z-su->p0.z;
   } else {
      b.x=su->pa.x-su->pc.x; b.y=su->pa.y-su->pc.y; b.z=su->pa.z-su->pc.z;
   }

   n.x = a.y*b.z - a.z*b.y;
   n.y = a.z*b.x - a.x*b.z;
   n.z = a.x*b.y - a.y*b.x;
   nlen = sqrt(n.x*n.x + n.y*n.y + n.z*n.z);
   if (nlen<1e-12) {
      *dst = c_surf;
      return;
   }
   nx=n.x/nlen; ny=n.y/nlen; nz=n.z/nlen;
   dot = nx*lx + ny*ly + nz*lz;
   /* Use absolute lighting so front/back-facing patches remain readable.
      Keep the range subtle to preserve the existing surface colour. */
   shade = 0.72 + 0.36*fabs(dot);
   *dst = c_surf;
   dst->red   = (guint16)(clamp01((c_surf.red  /65535.0)*shade) * 65535.0);
   dst->green = (guint16)(clamp01((c_surf.green/65535.0)*shade) * 65535.0);
   dst->blue  = (guint16)(clamp01((c_surf.blue /65535.0)*shade) * 65535.0);
}

static void draw_surface_filled(Surface *su, int draw_edges)
{
   Point2D poly[4];
   int npts, i;
   GdkColor fill;

   project_surface(su, poly, &npts);
   surface_fill_color(su, &fill);
   SetForeground(&fill);
   FillPolygon(poly,npts);
   if (draw_edges) {
      SetForeground(&c_wire);
      SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      for (i=0;i<npts;i++)
         DrawLine(poly[i].x, poly[i].y, poly[(i+1)%npts].x, poly[(i+1)%npts].y);
   }
   if (!quick) draw_highlighted_surface_outline(su);
}

void draw_surfaces(void)
{
   Surface *su;
   SurfaceVis *sv;
   int i;

   if (numsurfaces==0) return;

   if (surfacemode==SMwire) {
      if (structplot!=SPpatchtags && show_edge_elem<=0 && show_node_elem<=0 && current_info_surface_elem<=0) {
         draw_cached_surface_wire_edges();
      } else {
         for (su=surfaces;su<surfaces+numsurfaces;su++) {
            if (depth_front_clipped(surface_depth(su))) continue;
            draw_surface_edges_only(su);
            if (structplot==SPpatchtags) draw_surface_tag(su);
            draw_surface_edge_numbers(su);
            draw_surface_node_numbers(su);
            draw_mesh_info_surface_elem_number(su);
         }
      }
      return;
   }

   sv=(SurfaceVis *)malloc(numsurfaces*sizeof(SurfaceVis));
   if (!sv) return;
   {
      int nsv=0;
      for (i=0;i<numsurfaces;i++) {
         double d=surface_depth(surfaces+i);
         if (depth_front_clipped(d)) continue;
         sv[nsv].su=surfaces+i;
         sv[nsv].depth=d;
         nsv++;
      }
      qsort(sv,nsv,sizeof(SurfaceVis),cmp_surface_vis);

      for (i=0;i<nsv;i++)
         draw_surface_filled(sv[i].su, (structplot!=SPsurface));

      if (structplot==SPpatchtags)
         for (i=0;i<nsv;i++)
            draw_surface_tag(sv[i].su);

      for (i=0;i<nsv;i++)
         draw_surface_edge_numbers(sv[i].su);

      for (i=0;i<nsv;i++)
         draw_surface_node_numbers(sv[i].su);
      for (i=0;i<nsv;i++)
         draw_mesh_info_surface_elem_number(sv[i].su);
   }

   free(sv);
}



static void draw_filled_scene_depth_sorted(void)
{
   SurfaceVis *sv=NULL;
   WireVis *wv=NULL;
   int ns=0,nw=0,is=0,iw=0;
   int visible_surfaces=0;
   int visible_wires=0;

   if (numsurfaces>0) {
      sv=(SurfaceVis *)malloc(numsurfaces*sizeof(SurfaceVis));
      if (!sv) return;
      for (ns=0; ns<numsurfaces; ns++) {
         double d=surface_depth(surfaces+ns);
         if (depth_front_clipped(d)) continue;
         sv[visible_surfaces].su=surfaces+ns;
         sv[visible_surfaces].depth=d;
         visible_surfaces++;
      }
      qsort(sv,visible_surfaces,sizeof(SurfaceVis),cmp_surface_vis);
   }
   if (numwires>0) {
      wv=(WireVis *)malloc(numwires*sizeof(WireVis));
      if (!wv) {
         if (sv) free(sv);
         return;
      }
      for (nw=0; nw<numwires; nw++) {
         double d=wire_depth(wires+nw);
         if (depth_front_clipped(d)) continue;
         wv[visible_wires].wi=wires+nw;
         wv[visible_wires].depth=d;
         visible_wires++;
      }
      qsort(wv,visible_wires,sizeof(WireVis),cmp_wire_vis);
   }

   /* Back-to-front painter pass.  This gives filled surfaces real occlusion
      against GW wires in filled-surface modes, so feed wires behind a
      reflector/dish no longer always draw on top. */
   while (iw<visible_wires || is<visible_surfaces) {
      if (is>=visible_surfaces) {
         draw_wire_basic(wv[iw++].wi);
      } else if (iw>=visible_wires) {
         draw_surface_filled(sv[is++].su, (structplot!=SPsurface));
      } else if (wv[iw].depth <= sv[is].depth) {
         draw_wire_basic(wv[iw++].wi);
      } else {
         draw_surface_filled(sv[is++].su, (structplot!=SPsurface));
      }
   }

   if (structplot==SPpatchtags)
      for (is=0; is<visible_surfaces; is++)
         draw_surface_tag(sv[is].su);

   for (is=0; is<visible_surfaces; is++)
      draw_surface_edge_numbers(sv[is].su);

   for (is=0; is<visible_surfaces; is++)
      draw_surface_node_numbers(sv[is].su);
   for (is=0; is<visible_surfaces; is++)
      draw_mesh_info_surface_elem_number(sv[is].su);

   if (sv) free(sv);
   if (wv) free(wv);
   SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
}

void draw_antenna(int ie)              /* draw the entire antenna */
{
   if (surfacemode==SMwire) {
      draw_wires();
      draw_loads();
      draw_excis();
      draw_netws();
      if (Pending() && ie) return;
      draw_surfaces();
   } else {
      /* Filled-surface modes are now drawn as an actually opaque 3D scene:
         wires and filled patches are depth-sorted together, so geometry behind
         a reflector/dish no longer shows through the surface. */
      draw_filled_scene_depth_sorted();
      if (Pending() && ie) return;
      draw_loads();
      draw_excis();
      draw_netws();
   }
}



/* ------------------------- currents/charges drawing -------------------------------------------------------------------- */

int cmpsegdist(const Segcur **s1, const Segcur **s2)
{
   double d;
   d= (*s1)->dist - (*s2)->dist;
   if (d<0) return -1;
   if (d>0) return 1;
   return 0;
}


void addvector(Point *pe,float a[3],double q)
{
   pe->x+=q*a[0];
   pe->y+=q*a[1];
   pe->z+=q*a[2];
}

void draw_currents_anim(int ie,Currents *cu)      /* draw the currents and charge distribution as vectors and circles with animation */
{
   Segcur *se;
   double si,co;
   double sc;
   double l;

   if (cu==NULL || cu->numseg==0) return;
   l=0;
   l+=(cu->s[0].p1.x-cu->s[0].p0.x)*(cu->s[0].p1.x-cu->s[0].p0.x);
   l+=(cu->s[0].p1.y-cu->s[0].p0.y)*(cu->s[0].p1.y-cu->s[0].p0.y);
   l+=(cu->s[0].p1.z-cu->s[0].p0.z)*(cu->s[0].p1.z-cu->s[0].p0.z);
   l=sqrt(l);

   si = sin(-animphase);
   co = cos(-animphase);
   sc = iscale * 0.8 * l / cu->maxI;

   for (se=cu->s;se<cu->s+cu->numanimseg;se++) {
      double c0[2],c1[2];
      double q;
      Point pe;
      double ev[3];
      int i;

      for (i=0;i<3;i++) ev[i] = se->re[i]*co + se->im[i]*si;
      q = qscale * l * 0.5 * (se->qre*co + se->qim*si) / cu->maxQ;

      pe.x = se->c.x + sc*ev[0]; pe.y = se->c.y + sc*ev[1]; pe.z = se->c.z + sc*ev[2];
      proj(&se->c,c0);
      proj(&pe,c1);
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      SetForeground(&c_wire);
      DrawLine(c0[0], c0[1], c1[0], c1[1]);

      SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      if (q<0) SetForeground(&c_qneg); else SetForeground(&c_qpos);
      q=fabs(q);
      pe=se->c;
      addvector(&pe,se->q0,q);  proj(&pe,c0);
      addvector(&pe,se->q0,-q); addvector(&pe,se->q1,q);  proj(&pe,c1); DrawLine(c0[0], c0[1], c1[0], c1[1]);
      addvector(&pe,se->q0,-q); addvector(&pe,se->q1,-q); proj(&pe,c0); DrawLine(c0[0], c0[1], c1[0], c1[1]);
      addvector(&pe,se->q0,q);  addvector(&pe,se->q1,-q); proj(&pe,c1); DrawLine(c0[0], c0[1], c1[0], c1[1]);
      addvector(&pe,se->q0,q);  addvector(&pe,se->q1,q);  proj(&pe,c0); DrawLine(c0[0], c0[1], c1[0], c1[1]);
   }
}


static GdkColor *current_amp_color(Currents *cu, double a);

static double current_anim_instant_amplitude(Segcur *se, double extra_phase_deg)
{
   double ph, co, si, vx, vy, vz;
   double inst_vec, phasor_vec, scale;

   if (!se) return 0.0;

   /* Animate the instantaneous current while keeping exactly the same physical
      scale used by Print Currents.  For wire segments, se->a is the magnitude
      of the complex current vector and the scale below is 1.  For NEC surface
      patches, however, re[]/im[] are current-density vector components, while
      se->a is the equivalent patch-current magnitude used by Print Currents
      (density multiplied by the patch-to-segment conversion factor).  Without
      applying this ratio, Animate Currents can incorrectly colour large ground
      patches as if their current were comparable with the strip currents. */
   ph = animphase + extra_phase_deg * M_PI / 180.0;
   co = cos(-ph);
   si = sin(-ph);
   vx = se->re[0]*co + se->im[0]*si;
   vy = se->re[1]*co + se->im[1]*si;
   vz = se->re[2]*co + se->im[2]*si;
   inst_vec = sqrt(vx*vx + vy*vy + vz*vz);

   phasor_vec = sqrt(se->re[0]*se->re[0] + se->re[1]*se->re[1] + se->re[2]*se->re[2]
                   + se->im[0]*se->im[0] + se->im[1]*se->im[1] + se->im[2]*se->im[2]);
   if (phasor_vec <= 0.0) return 0.0;
   scale = se->a / phasor_vec;
   if (scale < 0.0) scale = -scale;
   return inst_vec * scale;
}

static void draw_anim_current_surface(Surface *su, GdkColor *fill)
{
   Point2D poly[4];
   int npts, i;

   project_surface(su, poly, &npts);
   if (fill) {
      SetForeground(fill);
      FillPolygon(poly,npts);
   }
   SetForeground(&c_wire);
   SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<npts;i++)
      DrawLine(poly[i].x, poly[i].y, poly[(i+1)%npts].x, poly[(i+1)%npts].y);
}

static void draw_currents_anim_colored(int ie,Currents *cu)      /* animate instantaneous current amplitude using the Print Currents colour scale */
{
   Segcur *se;
   Segcur **sse;
   SurfaceVis *sv;
   int i;
   double c0[2],c1[2];

   (void)ie;
   if (cu==NULL || cu->numseg==0) return;

   /* First recolour the surface patches, if available, so their fill animates too.
      Surface-only NEC5/NL models can have no real wire segments; do not return
      just because numrealseg is zero, otherwise Print Currents animation stops
      after switching from a wire design to an NL/surface design. */
   if (numsurfaces>0) {
      sv=(SurfaceVis *)malloc(numsurfaces*sizeof(SurfaceVis));
      if (sv!=NULL) {
         int nsv=0;
         for (i=0;i<numsurfaces;i++) {
            double d=surface_depth(surfaces+i);
            if (depth_front_clipped(d)) continue;
            sv[nsv].su=surfaces+i;
            sv[nsv].depth=d;
            nsv++;
         }
         qsort(sv,nsv,sizeof(SurfaceVis),cmp_surface_vis);

         for (i=0;i<nsv;i++) {
            Surface *su=sv[i].su;
            int sidx=(int)(su-surfaces);
            GdkColor *cc=&c_surf;
            if (cu->numrealseg+sidx < cu->numseg) {
               double extra_phase = phaseoffset;
               se=&cu->s[cu->numrealseg+sidx];
               if (distcor) extra_phase += 360/(299.8/neco[rp_index].f) * se->dist;
               cc=current_amp_color(cu,current_anim_instant_amplitude(se,extra_phase));
            }
            draw_anim_current_surface(su, cc);
         }
         free(sv);
      }
   }

   /* Then draw animated colours on the wire currents, if this model has wire
      current segments.  Surface-only NL decks legitimately have numrealseg==0. */
   if (cu->numrealseg>0) {
      sse=malloc(cu->numrealseg*sizeof(Segcur*));
      if (sse==NULL) return;

      se=cu->s;
      for (i=0;i<cu->numrealseg;i++) {
         se->dist=Zx*se->c.x+Zy*se->c.y+Zz*se->c.z;
         sse[i]=se;
         se++;
      }
      qsort(sse, cu->numrealseg, sizeof(Segcur*),
         (int (*)(const void *, const void *))cmpsegdist);

      for (i=0;i<cu->numrealseg;i++) {
         se=sse[i];
         if (depth_front_clipped(se->dist)) continue;
         proj(&se->p0,c0);
         proj(&se->p1,c1);
         {
            double extra_phase = phaseoffset;
            if (distcor) extra_phase += 360/(299.8/neco[rp_index].f) * se->dist;
            SetLineAttributes(3, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
            SetForeground(current_amp_color(cu,current_anim_instant_amplitude(se,extra_phase)));
            DrawLine(c0[0], c0[1], c1[0], c1[1]);
         }
      }

      free(sse);
   }
}

static double current_display_amplitude(Segcur *se, double dx, double dy)
{
   double l,a;

   if (quick) return se->a;
   l=sqrt(dx*dx+dy*dy);
   if (l==0) return 0;

   switch (polarization) {
      case POLnone:
      case POLcolour:
         a=se->a;
         break;
      case POLhor:
         a=se->a*dx/l;
         break;
      case POLvert:
         a=se->a*dy/l;
         break;
      case POLlhcp:
      case POLrhcp:
      default:
         a=se->a;
         break;
   }
   if (a<0) a=-a;
   return a;
}

static GdkColor *current_amp_color(Currents *cu, double a)
{
   double db,t;
   int idx;

   if (!cu || cu->maxI<=0 || a<=0) return c_gaingrad;

   db=20*log10(a/cu->maxI);
   if (db<-current_dbfloor) db=-current_dbfloor;
   if (db>0) db=0;
   t=(db+current_dbfloor)/current_dbfloor;
   if (t<0) t=0;
   if (t>1) t=1;
   t=pow(t, current_gamma);
   idx=(int)(t*(NC_gain-1)+0.5);
   if (idx<0) idx=0;
   if (idx>=NC_gain) idx=NC_gain-1;
   return c_gaingrad+idx;
}

static void draw_currentlegend(Currents *cu)
{
   int x0,y0,w,h,i,k,lfh,nticks;
   char s[64];
   double dbv, frac, aval;

   if (!cu || cu->maxI<=0) return;

   /* Use the same long/narrow colour-bar geometry as the RP/NF legends.
      Keep the current legend on the left side of the structure window, but
      make the bar tall and narrow with more tick labels. */
   lfh = legend_font_unit();
   w = 2*lfh;
   h = 40*lfh;
   if (h>winsizey-7*lfh) h=winsizey-7*lfh;
   if (h<6*lfh) h=6*lfh;
   x0 = 2*lfh;
   y0 = 3*lfh;
   if (x0<10) x0=10;
   if (y0<10) y0=10;

   for (i=0;i<h;i++) {
      double t = (double)(h-1-i)/(double)(h>1 ? h-1 : 1);
      dbv = -current_dbfloor + t*current_dbfloor;
      SetForeground(current_amp_color(cu, cu->maxI * pow(10.0, dbv/20.0)));
      DrawLine(x0,y0+i,x0+w,y0+i);
   }

   SetForeground(&c_axis);
   DrawLine(x0,y0,x0+w,y0);
   DrawLine(x0+w,y0,x0+w,y0+h);
   DrawLine(x0+w,y0+h,x0,y0+h);
   DrawLine(x0,y0+h,x0,y0);

   nticks = (h >= 32*lfh) ? 8 : 4;
   for (k=0;k<=nticks;k++) {
      frac = 1.0 - ((double)k/(double)nticks);
      dbv = -current_dbfloor + frac*current_dbfloor;
      aval = cu->maxI * pow(10.0, dbv/20.0);
      {
         int yy = y0 + (int)((1.0-frac)*h + 0.5);
         DrawLine(x0+w,yy,x0+w+lfh/2,yy);
         if (aval>=1.0)
            snprintf(s,sizeof(s),"%.3g A",aval);
         else
            snprintf(s,sizeof(s),"%.2e A",aval);
         DrawLegendStringLL(x0+w+lfh,yy,s);
      }
   }
   DrawLegendString(x0+w/2.0,y0-1.2*lfh,"|I|",0.5,1);
}

static void draw_current_surface(Surface *su, GdkColor *fill, int draw_edges)
{
   Point2D poly[4];
   int npts, i;

   project_surface(su, poly, &npts);
   if (fill) {
      SetForeground(fill);
      FillPolygon(poly,npts);
   }
   if (draw_edges) {
      SetForeground(&c_wire);
      SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      for (i=0;i<npts;i++)
         DrawLine(poly[i].x, poly[i].y, poly[(i+1)%npts].x, poly[(i+1)%npts].y);
   }
   if (!quick) draw_highlighted_surface_outline(su);
}

void draw_currents_noanim(int ie,Currents *cu)      /* draw current magnitude directly on the geometry */
{
   Segcur *se;
   Segcur **sse;
   int i,j;
   double c0[2],c1[2],dx,dy;
   SurfaceVis *sv;

   if (cu==NULL || cu->numseg==0) return;

   (void)ie;

   sse=malloc(cu->numrealseg*sizeof(Segcur*));
   if (sse==NULL) return;

   /* prepare the wire list, sorted by depth, so wires can be drawn on top of
      patch currents and remain visible together with the current display */
   se=cu->s;
   for (i=0;i<cu->numrealseg;i++) {
      se->dist=Zx*se->c.x+Zy*se->c.y+Zz*se->c.z;
      sse[i]=se;
      se++;
   }

   qsort(sse, cu->numrealseg, sizeof(Segcur*),
      (int (*)(const void *, const void *))cmpsegdist);

   /* draw surface patches first */
   if (numsurfaces>0) {
      sv=(SurfaceVis *)malloc(numsurfaces*sizeof(SurfaceVis));
      if (!sv) return;
      int nsv=0;
      for (i=0;i<numsurfaces;i++) {
         double d=surface_depth(surfaces+i);
         if (depth_front_clipped(d)) continue;
         sv[nsv].su=surfaces+i;
         sv[nsv].depth=d;
         nsv++;
      }
      qsort(sv,nsv,sizeof(SurfaceVis),cmp_surface_vis);

      for (i=0;i<nsv;i++) {
         Surface *su=sv[i].su;
         int idx=(int)(su-surfaces);
         GdkColor *cc=&c_surf;
         if (cu->numrealseg+idx < cu->numanimseg) {
            se=&cu->s[cu->numrealseg+idx];
            cc=current_amp_color(cu, se->a);
         }
         if (surfacemode==SMwire) {
            Point2D poly[4];
            int npts;
            project_surface(su, poly, &npts);
            SetForeground(cc);
            SetLineAttributes(1, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
            for (j=0;j<npts;j++)
               DrawLine(poly[j].x, poly[j].y, poly[(j+1)%npts].x, poly[(j+1)%npts].y);
         } else {
            draw_current_surface(su, cc, 1);
         }
      }
      free(sv);
   }

   /* draw wire segments last, color-coded by current magnitude, so feed/source
      wires stay visible on top of the patch-current display */
   for (i=0;i<cu->numrealseg;i++) {
      double a;
      se=sse[i];
      if (depth_front_clipped(se->dist)) continue;
      proj(&se->p0,c0);
      proj(&se->p1,c1);
      dx=c1[0]-c0[0];
      dy=c1[1]-c0[1];
      a=current_display_amplitude(se,dx,dy);
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      SetForeground(current_amp_color(cu,a));
      DrawLine(c0[0], c0[1], c1[0], c1[1]);
   }
   if (current_info_wire_elem>0) {
      Wire *hwi;
      for (hwi=wires; hwi<wires+numwires; hwi++)
         draw_highlighted_wire_segment(hwi,current_info_wire_elem,3);
   }
   free(sse);
}

void draw_phasecircle(void)
{
   int xc,yc;  /* coordinates of center */
   int r;      /* radius */
   int i,j,x,y;
   double phase;
   double rc,rs;
   double sintab[NC_phase/4];
   double costab[NC_phase/4];

   r=winsize/10;
   xc=yc=r+r/2+1;
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   for (i=0;i<NC_phase/4;i++) {
      phase=((i*360.0/NC_phase)-phaseoffset)*M_PI/180.0;
      sintab[i]=sin(phase);
      costab[i]=cos(phase);
   }

   j=3*(int)(2*M_PI*r/NC_phase+2);
   do {
      j/=3;
      SetLineAttributes(j, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      for (i=0;i<NC_phase/4;i++) {
         rs=r*sintab[i];
         rc=r*costab[i];
         x=xc+rc;
         y=yc+rs;
         SetForeground(c_currents+i);
         DrawLine(xc,yc,x,y);
         x=xc-rs;
         y=yc+rc;
         SetForeground(c_currents+i+NC_phase/4);
         DrawLine(xc,yc,x,y);
         x=xc-rc;
         y=yc-rs;
         SetForeground(c_currents+i+NC_phase/2);
         DrawLine(xc,yc,x,y);
         x=xc+rs;
         y=yc-rc;
         SetForeground(c_currents+i+3*NC_phase/4);
         DrawLine(xc,yc,x,y);
      }
   } while (j>0);
}


/* ------------------------- near field drawing -------------------------------------------------------------------------- */

static double nf_vec_mag_total(const float re[3], const float im[3])
{
   int i;
   double m=0.0;
   for (i=0;i<3;i++) m += (double)re[i]*(double)re[i] + (double)im[i]*(double)im[i];
   return sqrt(m);
}

static double nf_vec_mag_component(const float re[3], const float im[3], int comp)
{
   if (comp>=1 && comp<=3) {
      int i=comp-1;
      return sqrt((double)re[i]*(double)re[i] + (double)im[i]*(double)im[i]);
   }
   return nf_vec_mag_total(re,im);
}

static void nf_heat_colour(double mag,double maxmag)
{
   int idx;
   double db,t,floor_db;
   floor_db=nearfield_floor_db;
   if (!isfinite(floor_db)) floor_db=-40.0;
   if (floor_db>-5.0) floor_db=-5.0;
   if (floor_db<-80.0) floor_db=-80.0;
   if (maxmag<=0.0 || mag<=0.0) db=-120.0;
   else db=20.0*log10(mag/maxmag);
   if (db<floor_db) db=floor_db;
   if (db>0.0) db=0.0;
   t=(db-floor_db)/(0.0-floor_db);
   idx=(int)(t*(NC_gain-1)+0.5);
   if (idx<0) idx=0;
   if (idx>=NC_gain) idx=NC_gain-1;
   SetForeground(c_gaingrad+idx);
}

static void nf_project_cell(Point *p,int ax1,int ax2,double s1,double s2,Point2D poly[4])
{
   Point q;
   double c[2];
   int k;
   static const double sg[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
   for (k=0;k<4;k++) {
      q=*p;
      if (ax1==0) q.x += sg[k][0]*s1; else if (ax1==1) q.y += sg[k][0]*s1; else q.z += sg[k][0]*s1;
      if (ax2==0) q.x += sg[k][1]*s2; else if (ax2==1) q.y += sg[k][1]*s2; else q.z += sg[k][1]*s2;
      proj(&q,c);
      poly[k].x=c[0]; poly[k].y=c[1];
   }
}


typedef struct {
   Point p;
   double mag;
   int have;
} NFGridSample;

/* Marker selected by clicking on a NE/NH near-field sample in the Radiation
   Pattern window.  Keep the sample ordinal rather than a raw Nearfield pointer
   so the marker remains safe if output data are reloaded. */
static int nearfield_marker_active=0;
static int nearfield_marker_rp_index=-1;
static int nearfield_marker_ordinal=-1;

/* Radiation-pattern markers: one marker, left click to set and right click to
   clear, matching the current near-field marker behaviour.  Keep indices
   instead of raw pointers so the marker survives redraws/reloads safely. */
static int radpat_marker_active=0;
static int radpat_marker_rp_index=-1;
static int radpat_marker_pattern_index=-1;
static int radpat_marker_phi_index=-1;
static int radpat_marker_theta_index=-1;
static int radpat_marker_plot_mode=-1;

void nearfield_marker_clear(void)
{
   nearfield_marker_active=0;
   nearfield_marker_rp_index=-1;
   nearfield_marker_ordinal=-1;
}

void radpat_marker_clear(void)
{
   radpat_marker_active=0;
   radpat_marker_rp_index=-1;
   radpat_marker_pattern_index=-1;
   radpat_marker_phi_index=-1;
   radpat_marker_theta_index=-1;
   radpat_marker_plot_mode=-1;
}

static double nf_axis_value(Point *p,int axis)
{
   if (axis==0) return p->x;
   if (axis==1) return p->y;
   return p->z;
}

static int nf_double_compare(const void *a,const void *b)
{
   double da=*(const double *)a;
   double db=*(const double *)b;
   return (da>db) - (da<db);
}

static int nf_unique_sorted(double *v,int n,double tol)
{
   int i,m=0;
   if (n<=0) return 0;
   qsort(v,n,sizeof(double),nf_double_compare);
   for (i=0;i<n;i++) {
      if (m==0 || fabs(v[i]-v[m-1])>tol) v[m++]=v[i];
   }
   return m;
}

static int nf_find_coord(double *v,int n,double x,double tol)
{
   int i,best=-1;
   double bestd=0.0;
   for (i=0;i<n;i++) {
      double d=fabs(v[i]-x);
      if (best<0 || d<bestd) { best=i; bestd=d; }
   }
   return (best>=0 && bestd<=tol) ? best : -1;
}

static Point nf_interp_point(Point *p00,Point *p10,Point *p11,Point *p01,double fu,double fv)
{
   Point q;
   double w00=(1.0-fu)*(1.0-fv);
   double w10=fu*(1.0-fv);
   double w11=fu*fv;
   double w01=(1.0-fu)*fv;
   q.x=w00*p00->x + w10*p10->x + w11*p11->x + w01*p01->x;
   q.y=w00*p00->y + w10*p10->y + w11*p11->y + w01*p01->y;
   q.z=w00*p00->z + w10*p10->z + w11*p11->z + w01*p01->z;
   return q;
}

static double nf_interp_mag(double m00,double m10,double m11,double m01,double fu,double fv)
{
   return (1.0-fu)*(1.0-fv)*m00 + fu*(1.0-fv)*m10 + fu*fv*m11 + (1.0-fu)*fv*m01;
}

static void nf_project_quad(Point *p0,Point *p1,Point *p2,Point *p3,Point2D poly[4])
{
   double c[2];
   proj(p0,c); poly[0].x=c[0]; poly[0].y=c[1];
   proj(p1,c); poly[1].x=c[0]; poly[1].y=c[1];
   proj(p2,c); poly[2].x=c[0]; poly[2].y=c[1];
   proj(p3,c); poly[3].x=c[0]; poly[3].y=c[1];
}

static void DrawLegendString(double x,double y,char *s,double d,double e);
static void DrawLegendStringLL(double x,double y,char *s);

static char nf_axis_name(int axis)
{
   return (axis==0)?'X':((axis==1)?'Y':'Z');
}

static void nf_set_point_axis(Point *p,int axis,double val)
{
   if (axis==0) p->x=val;
   else if (axis==1) p->y=val;
   else p->z=val;
}

static double nf_nice_step(double span,int nticks)
{
   double raw,pow10,frac,step;
   if (span<=0.0) return 1.0;
   if (nticks<2) nticks=2;
   raw=span/(double)(nticks-1);
   pow10=pow(10.0,floor(log10(raw)));
   frac=raw/pow10;
   if (frac<=1.0) step=1.0;
   else if (frac<=2.0) step=2.0;
   else if (frac<=5.0) step=5.0;
   else step=10.0;
   return step*pow10;
}

static void nf_format_tick(char *buf,size_t n,double v)
{
   double av=fabs(v);
   if (av<1.0e-12) v=0.0;
   if ((av>=1000.0) || (av>0.0 && av<0.001)) snprintf(buf,n,"%.3g",v);
   else snprintf(buf,n,"%.4g",v);
}

static void nf_make_plane_point(Point *p,int ax1,int ax2,int ax3,double u,double v,double w)
{
   p->x=p->y=p->z=0.0;
   nf_set_point_axis(p,ax1,u);
   nf_set_point_axis(p,ax2,v);
   nf_set_point_axis(p,ax3,w);
}

static void nf_draw_axis_ticks(int axis,int other_axis,int fixed_axis,double fixedv,
                               double amin,double amax,double other_const,
                               int outward_sign)
{
   double span=fabs(amax-amin),step,first,val;
   Point p0,p1,pt,pc;
   double c0[2],c1[2],ct[2],cc[2],cmx,cmy;
   double ex,ey,elen,nx,ny,dot;
   char label[64];
   int count=0;

   (void)outward_sign;  /* v1.71: choose the outside direction automatically. */
   if (span<=0.0) return;

   /* Draw the selected plane side as a small Cartesian-looking axis.  The tick
      labels are the actual coordinate values on that side of the rectangular
      near-field plane.  Place labels outside the selected surface by comparing
      the candidate screen normal with the projected plane centre. */
   nf_make_plane_point(&p0,axis,other_axis,fixed_axis,amin,other_const,fixedv);
   nf_make_plane_point(&p1,axis,other_axis,fixed_axis,amax,other_const,fixedv);
   nf_make_plane_point(&pc,axis,other_axis,fixed_axis,0.5*(amin+amax),0.0,fixedv);
   proj(&p0,c0); proj(&p1,c1); proj(&pc,cc);
   SetForeground(&c_axis);
   DrawLine(c0[0],c0[1],c1[0],c1[1]);

   ex=c1[0]-c0[0]; ey=c1[1]-c0[1];
   elen=sqrt(ex*ex+ey*ey);
   if (elen<1.0) return;
   ex/=elen; ey/=elen;
   nx=-ey;
   ny= ex;

   cmx=0.5*(c0[0]+c1[0]);
   cmy=0.5*(c0[1]+c1[1]);
   dot=nx*(cc[0]-cmx)+ny*(cc[1]-cmy);
   if (dot>0.0) { nx=-nx; ny=-ny; }

   /* More scale values than v1.70, but still limited to avoid label clutter. */
   step=nf_nice_step(span,9);
   first=ceil(amin/step)*step;
   for (val=first; val<=amax+0.25*step; val+=step) {
      double t;
      if (val<amin-1.0e-10 || val>amax+1.0e-10) continue;
      t=(val-amin)/(amax-amin);
      if (t<-1.0e-9 || t>1.0+1.0e-9) continue;
      nf_make_plane_point(&pt,axis,other_axis,fixed_axis,val,other_const,fixedv);
      proj(&pt,ct);
      DrawLine(ct[0],ct[1],ct[0]+8.0*nx,ct[1]+8.0*ny);
      nf_format_tick(label,sizeof(label),val);
      DrawLegendString(ct[0]+22.0*nx,ct[1]+22.0*ny,label,0.5,0.5);
      count++;
      if (count>18) break;
   }

   /* Axis name near the positive end, outside the plot. */
   snprintf(label,sizeof(label),"%c",nf_axis_name(axis));
   DrawLegendString(c1[0]+32.0*nx,c1[1]+32.0*ny,label,0.5,0.5);
}

static void nf_draw_slice_dims(int ax1,int ax2,int ax3,double fixedv,
                               double umin,double umax,double vmin,double vmax)
{
   if (fabs(umax-umin)<=0.0 || fabs(vmax-vmin)<=0.0) return;

   /* Cartesian-style scale marks on two adjacent sides of the selected plane.
      This gives actual coordinate values such as -0.3, -0.2, ... instead of
      only total X/Y span labels. */
   nf_draw_axis_ticks(ax1,ax2,ax3,fixedv,umin,umax,vmin,-1);
   nf_draw_axis_ticks(ax2,ax1,ax3,fixedv,vmin,vmax,umin,-1);
}

static int nf_draw_smooth_surface(NECoutput *ne,int ax1,int ax2,int ax3,int prefer_e,double maxmag,int count,int selected_slice)
{
   Nearfield *nf;
   double *wvals,*uvals,*vvals,wmin,wmax,wtol;
   int i,iw,nw,drawn=0;
   const int subdiv=3;

   if (count<4 || maxmag<=0.0) return 0;

   wvals=(double *)malloc(sizeof(double)*count);
   uvals=(double *)malloc(sizeof(double)*count);
   vvals=(double *)malloc(sizeof(double)*count);
   if (!wvals || !uvals || !vvals) {
      if (wvals) free(wvals);
      if (uvals) free(uvals);
      if (vvals) free(vvals);
      return 0;
   }

   i=0;
   for (nf=ne->nf; nf; nf=nf->next) {
      if (nf->coord!=0) continue;
      wvals[i++]=nf_axis_value(&nf->p,ax3);
   }
   count=i;
   if (count<4) { free(wvals); free(uvals); free(vvals); return 0; }
   wmin=wmax=wvals[0];
   for (i=1;i<count;i++) {
      if (wvals[i]<wmin) wmin=wvals[i];
      if (wvals[i]>wmax) wmax=wvals[i];
   }
   wtol=fabs(wmax-wmin)*1.0e-7; if (wtol<1.0e-10) wtol=1.0e-10;
   nw=nf_unique_sorted(wvals,count,wtol);
   if (nw<1) { free(wvals); free(uvals); free(vvals); return 0; }

   for (iw=0;iw<nw;iw++) {
      double wslice=wvals[iw];
      if (selected_slice>=0 && iw!=selected_slice) continue;
      double umin,umax,vmin,vmax,utol,vtol;
      NFGridSample *grid;
      int nslice=0,nu,nv,j,iu,iv;

      for (nf=ne->nf; nf; nf=nf->next) {
         if (nf->coord!=0) continue;
         if (fabs(nf_axis_value(&nf->p,ax3)-wslice)<=wtol) {
            uvals[nslice]=nf_axis_value(&nf->p,ax1);
            vvals[nslice]=nf_axis_value(&nf->p,ax2);
            nslice++;
         }
      }
      if (nslice<4) continue;

      umin=umax=uvals[0]; vmin=vmax=vvals[0];
      for (i=1;i<nslice;i++) {
         if (uvals[i]<umin) umin=uvals[i];
         if (uvals[i]>umax) umax=uvals[i];
         if (vvals[i]<vmin) vmin=vvals[i];
         if (vvals[i]>vmax) vmax=vvals[i];
      }
      utol=fabs(umax-umin)*1.0e-7; if (utol<1.0e-10) utol=1.0e-10;
      vtol=fabs(vmax-vmin)*1.0e-7; if (vtol<1.0e-10) vtol=1.0e-10;
      nu=nf_unique_sorted(uvals,nslice,utol);
      nv=nf_unique_sorted(vvals,nslice,vtol);
      if (nu<2 || nv<2 || (long)nu*(long)nv>200000L) continue;

      grid=(NFGridSample *)calloc((size_t)nu*(size_t)nv,sizeof(NFGridSample));
      if (!grid) continue;

      for (nf=ne->nf; nf; nf=nf->next) {
         double mag;
         if (nf->coord!=0) continue;
         if (fabs(nf_axis_value(&nf->p,ax3)-wslice)>wtol) continue;
         iu=nf_find_coord(uvals,nu,nf_axis_value(&nf->p,ax1),utol);
         iv=nf_find_coord(vvals,nv,nf_axis_value(&nf->p,ax2),vtol);
         if (iu<0 || iv<0) continue;
         if (prefer_e==1 && nf->evalid) mag=nf_vec_mag_component(nf->ere,nf->eim,nearfield_comp_mode);
         else if (nf->hvalid) mag=nf_vec_mag_component(nf->hre,nf->him,nearfield_comp_mode);
         else continue;
         grid[iv*nu+iu].p=nf->p;
         grid[iv*nu+iu].mag=mag;
         grid[iv*nu+iu].have=1;
      }

      for (j=0;j<nv-1;j++) for (i=0;i<nu-1;i++) {
         NFGridSample *g00=&grid[j*nu+i];
         NFGridSample *g10=&grid[j*nu+i+1];
         NFGridSample *g01=&grid[(j+1)*nu+i];
         NFGridSample *g11=&grid[(j+1)*nu+i+1];
         int su,sv;
         if (!g00->have || !g10->have || !g01->have || !g11->have) continue;
         for (sv=0;sv<subdiv;sv++) for (su=0;su<subdiv;su++) {
            double fu0=(double)su/(double)subdiv;
            double fu1=(double)(su+1)/(double)subdiv;
            double fv0=(double)sv/(double)subdiv;
            double fv1=(double)(sv+1)/(double)subdiv;
            double fuc=0.5*(fu0+fu1);
            double fvc=0.5*(fv0+fv1);
            Point q0=nf_interp_point(&g00->p,&g10->p,&g11->p,&g01->p,fu0,fv0);
            Point q1=nf_interp_point(&g00->p,&g10->p,&g11->p,&g01->p,fu1,fv0);
            Point q2=nf_interp_point(&g00->p,&g10->p,&g11->p,&g01->p,fu1,fv1);
            Point q3=nf_interp_point(&g00->p,&g10->p,&g11->p,&g01->p,fu0,fv1);
            Point2D poly[4];
            double mag=nf_interp_mag(g00->mag,g10->mag,g11->mag,g01->mag,fuc,fvc);
            nf_heat_colour(mag,maxmag);
            nf_project_quad(&q0,&q1,&q2,&q3,poly);
            FillPolygon(poly,4);
            drawn++;
         }
      }

      if (nearfield_style_mode!=3)
         nf_draw_slice_dims(ax1,ax2,ax3,wslice,umin,umax,vmin,vmax);
      free(grid);
   }

   free(wvals); free(uvals); free(vvals);
   return drawn>0;
}

static void nf_draw_arrow_screen(double x0,double y0,double x1,double y1)
{
   double dx=x1-x0, dy=y1-y0;
   double len=sqrt(dx*dx + dy*dy);

   DrawLine(x0,y0,x1,y1);
   if (len>=6.0) {
      double ux=dx/len, uy=dy/len;
      double ah=fmin(8.0,0.30*len);
      double aw=0.45*ah;
      double bx=x1-ah*ux, by=y1-ah*uy;
      DrawLine(x1,y1,bx+aw*uy,by-aw*ux);
      DrawLine(x1,y1,bx-aw*uy,by+aw*ux);
   }
}


/* Windows GTK2 sometimes reports a much larger bitmap font for drawing-area
   annotations than Linux.  Keep radiation-pattern / near-field legend geometry
   compact and use the already available small font on Windows only. */
static int legend_font_unit(void)
{
#ifdef _WIN32
   if (fontheight>12) return 12;
   if (fontheight<8) return 8;
#endif
   return fontheight;
}

static void DrawLegendString(double x,double y,char *s,double d,double e)
{
#ifdef _WIN32
   X_DrawStringSmall(x,y,s,d,e);
#else
   DrawString(x,y,s,d,e);
#endif
}

static void DrawLegendStringLL(double x,double y,char *s)
{
#ifdef _WIN32
   X_DrawStringSmall(x,y,s,0,0);
#else
   DrawStringLL(x,y,s);
#endif
}

static double nearfield_leg_min=0.0;
static double nearfield_leg_max=0.0;
static int nearfield_leg_active=0;
static char nearfield_leg_label[64]="";

static void nf_fill_screen_rect(double x0,double y0,double x1,double y1)
{
   Point2D poly[4];
   poly[0].x=x0; poly[0].y=y0;
   poly[1].x=x1; poly[1].y=y0;
   poly[2].x=x1; poly[2].y=y1;
   poly[3].x=x0; poly[3].y=y1;
   FillPolygon(poly,4);
}

static void draw_nearfieldlegend(void)
{
   int x0,y0,w,h,i,k,lfh,nticks;
   char s[64];

   if (!nearfield_leg_active) return;
   if (nearfield_leg_max<=0.0 || nearfield_leg_max<nearfield_leg_min) return;

   lfh = legend_font_unit();
   w = 2*lfh;
   h = 40*lfh;
   if (h>winsizey-7*lfh) h=winsizey-7*lfh;
   if (h<6*lfh) h=6*lfh;
   x0 = winsizex - 13*lfh;
#ifdef _WIN32
   x0 += 2*lfh;
#endif
   y0 = 3*lfh;
   if (x0<10) x0=10;
   if (y0<10) y0=10;

   /* Fill the NF colour bar as one continuous strip.  Drawing it as many
      horizontal lines can leave visible separated vertical traces on some
      Windows/GTK2 backends when the GC state changes after 3-D surface draws. */
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_NOT_LAST, GDK_JOIN_MITER);
   for (i=0;i<h;i++) {
      double t = (double)(h-1-i)/(double)(h>1 ? h-1 : 1);
      int idx=(int)(t*(NC_gain-1)+0.5);
      if (idx<0) idx=0;
      if (idx>=NC_gain) idx=NC_gain-1;
      SetForeground(c_gaingrad+idx);
      nf_fill_screen_rect((double)x0,(double)(y0+i),(double)(x0+w+1),(double)(y0+i+1));
   }

   SetForeground(&c_axis);
   DrawLine(x0,y0,x0+w,y0);
   DrawLine(x0+w,y0,x0+w,y0+h);
   DrawLine(x0+w,y0+h,x0,y0+h);
   DrawLine(x0,y0+h,x0,y0);

   DrawLegendString(x0+w/2.0,y0-1.2*lfh,nearfield_leg_label,0.5,1);
   nticks = (h >= 32*lfh) ? 8 : 4;
   for (k=0;k<=nticks;k++) {
      double frac=(double)k/(double)nticks;
      double y=y0 + frac*h;
      double v=nearfield_leg_max + frac*(nearfield_leg_min-nearfield_leg_max);
      DrawLine(x0+w,y,x0+w+lfh/3,y);
      if (fabs(v)>=1000.0 || (fabs(v)>0.0 && fabs(v)<0.1)) snprintf(s,sizeof(s),"%.2e",v);
      else snprintf(s,sizeof(s),"%.3g",v);
      DrawLegendString(x0+w+lfh/2,y,s,0,1);
   }
}


static void nf_cart_to_sph(Point p,double *r,double *thdeg,double *phdeg)
{
   double rr=sqrt(p.x*p.x + p.y*p.y + p.z*p.z);
   double th=0.0, ph=0.0;
   if (rr>0.0) {
      double z=p.z/rr;
      if (z>1.0) z=1.0;
      if (z<-1.0) z=-1.0;
      th=acos(z)*180.0/M_PI;
      ph=atan2(p.y,p.x)*180.0/M_PI;
      if (ph<0.0) ph+=360.0;
   }
   *r=rr;
   *thdeg=th;
   *phdeg=ph;
}

static void nf_get_sph_coords(const Nearfield *nf,double *r,double *thdeg,double *phdeg)
{
   if (nf->coord==1) {
      *r=nf->sph[0];
      *thdeg=nf->sph[1];
      *phdeg=nf->sph[2];
   } else nf_cart_to_sph(nf->p,r,thdeg,phdeg);
}

static void nf_sph_basis(double thdeg,double phdeg,double er[3],double et[3],double ep[3])
{
   double th=thdeg*M_PI/180.0, ph=phdeg*M_PI/180.0;
   double st=sin(th), ct=cos(th), sp=sin(ph), cp=cos(ph);
   er[0]=st*cp; er[1]=st*sp; er[2]=ct;
   et[0]=ct*cp; et[1]=ct*sp; et[2]=-st;
   ep[0]=-sp;   ep[1]=cp;    ep[2]=0.0;
}

static double nf_sph_mag_component(const Nearfield *nf,int prefer_e,int comp)
{
   const float *re,*im;
   int i;
   double m=0.0;

   /* NEC outputs spherical sampling points as Cartesian LOCATION plus
      Cartesian field components in the .out file.  If the parser ever sees a
      true spherical-component output it stores esre/hsre, but for normal NEC
      output compute r/theta/phi components by projecting the Cartesian complex
      vector onto the spherical basis at the sample point. */
   if (comp>=1 && comp<=3 && nf->coord==1) {
      if (prefer_e==1) { re=nf->esre; im=nf->esim; }
      else { re=nf->hsre; im=nf->hsim; }
      i=comp-1;
      if (re[0]!=0.0f || re[1]!=0.0f || re[2]!=0.0f || im[0]!=0.0f || im[1]!=0.0f || im[2]!=0.0f)
         return sqrt((double)re[i]*(double)re[i] + (double)im[i]*(double)im[i]);
   }

   if (prefer_e==1) { re=nf->ere; im=nf->eim; }
   else { re=nf->hre; im=nf->him; }

   if (comp>=1 && comp<=3) {
      double r,th,ph,er[3],et[3],ep[3],*b,vr=0.0,vi=0.0;
      nf_get_sph_coords(nf,&r,&th,&ph);
      (void)r;
      nf_sph_basis(th,ph,er,et,ep);
      b=(comp==1)?er:((comp==2)?et:ep);
      for (i=0;i<3;i++) { vr += re[i]*b[i]; vi += im[i]*b[i]; }
      return sqrt(vr*vr + vi*vi);
   }

   for (i=0;i<3;i++) m += (double)re[i]*(double)re[i] + (double)im[i]*(double)im[i];
   return sqrt(m);
}


static double nf_sph_radius_tol(double r)
{
   /* NEC spherical NE/NH output still prints Cartesian LOCATION values with
      limited precision.  Recomputing r=sqrt(x*x+y*y+z*z) therefore produces
      many tiny numerical radius differences for what is physically one
      spherical shell.  Use a relative shell tolerance instead of exact
      floating-point equality. */
   double a=fabs(r);
   if (a<1.0) a=1.0;
   return a*1.0e-4;
}

static int nf_sph_same_radius(double a,double b)
{
   double tol=nf_sph_radius_tol(fmax(fabs(a),fabs(b)));
   return fabs(a-b)<=tol;
}

static int nf_sph_radius_values(NECoutput *ne,double *rvals,int maxr,double tol_unused)
{
   Nearfield *nf;
   int nr=0,i;
   (void)tol_unused;
   for (nf=ne->nf; nf; nf=nf->next) {
      int found=0;
      double r,th,ph;
      nf_get_sph_coords(nf,&r,&th,&ph);
      (void)th; (void)ph;
      for (i=0;i<nr;i++) if (nf_sph_same_radius(rvals[i],r)) { found=1; break; }
      if (!found && nr<maxr) rvals[nr++]=r;
   }
   if (nr>1) qsort(rvals,nr,sizeof(double),nf_double_compare);
   return nr;
}


static int nf_choose_display_field(const Nearfield *nf,int *prefer_e)
{
   if (!nf) return 0;
   if (nearfield_field_mode==1) {
      if (!nf->evalid) return 0;
      if (prefer_e) *prefer_e=1;
      return 1;
   }
   if (nearfield_field_mode==2) {
      if (!nf->hvalid) return 0;
      if (prefer_e) *prefer_e=0;
      return 1;
   }
   if (nf->evalid) {
      if (prefer_e) *prefer_e=1;
      return 1;
   }
   if (nf->hvalid) {
      if (prefer_e) *prefer_e=0;
      return 1;
   }
   return 0;
}

static double nf_display_mag_for_sample(const Nearfield *nf,int *prefer_e_out)
{
   int prefer_e=1;
   if (!nf_choose_display_field(nf,&prefer_e)) return -1.0;
   if (prefer_e_out) *prefer_e_out=prefer_e;
   if (nf->coord==1) return nf_sph_mag_component(nf,prefer_e,nearfield_comp_mode);
   if (prefer_e) return nf_vec_mag_component(nf->ere,nf->eim,nearfield_comp_mode);
   return nf_vec_mag_component(nf->hre,nf->him,nearfield_comp_mode);
}

static const char *nf_component_label_for_sample(const Nearfield *nf)
{
   if (!nf) return "total";
   if (nf->coord==1) {
      if (nearfield_comp_mode==1) return "r";
      if (nearfield_comp_mode==2) return "theta";
      if (nearfield_comp_mode==3) return "phi";
   } else {
      if (nearfield_comp_mode==1) return "x";
      if (nearfield_comp_mode==2) return "y";
      if (nearfield_comp_mode==3) return "z";
   }
   return "total";
}

static int nf_count_total_samples(NECoutput *ne)
{
   int n=0;
   Nearfield *nf;
   if (!ne) return 0;
   for (nf=ne->nf; nf; nf=nf->next) n++;
   return n;
}

static Nearfield *nf_by_ordinal(NECoutput *ne,int ord)
{
   int i=0;
   Nearfield *nf;
   if (!ne || ord<0) return NULL;
   for (nf=ne->nf; nf; nf=nf->next,i++) if (i==ord) return nf;
   return NULL;
}

static int nf_has_rect_samples(NECoutput *ne)
{
   Nearfield *nf;
   if (!ne) return 0;
   for (nf=ne->nf; nf; nf=nf->next) if (nf->coord==0) return 1;
   return 0;
}

static int nf_rect_selected_slice(NECoutput *ne,int *ax3p,double *wp,double *wtolp,int *is1dp)
{
   Nearfield *nf,*prev=NULL;
   double minv[3]={0,0,0},maxv[3]={0,0,0},rng[3],stepv[3]={1.0e30,1.0e30,1.0e30};
   int first=1,count=0,ax1=0,ax2=1,ax3=2;
   int selected_slice,nw=0,ii;
   double *wvals,wmin,wmax,wtol,selected_w;

   if (!ne || !ne->nf) return 0;
   for (nf=ne->nf; nf; nf=nf->next) {
      double v[3];
      if (nf->coord!=0) continue;
      v[0]=nf->p.x; v[1]=nf->p.y; v[2]=nf->p.z;
      if (first) {
         int i;
         for (i=0;i<3;i++) minv[i]=maxv[i]=v[i];
         first=0;
      } else {
         int i;
         for (i=0;i<3;i++) { if (v[i]<minv[i]) minv[i]=v[i]; if (v[i]>maxv[i]) maxv[i]=v[i]; }
      }
      if (prev) {
         double pv[3]; int i;
         pv[0]=prev->p.x; pv[1]=prev->p.y; pv[2]=prev->p.z;
         for (i=0;i<3;i++) {
            double d=fabs(v[i]-pv[i]);
            if (d>1.0e-12 && d<stepv[i]) stepv[i]=d;
         }
      }
      prev=nf;
      count++;
   }
   if (count<=0) return 0;
   rng[0]=maxv[0]-minv[0]; rng[1]=maxv[1]-minv[1]; rng[2]=maxv[2]-minv[2];
   if (rng[ax2]>rng[ax1]) { int t=ax1; ax1=ax2; ax2=t; }
   if (rng[ax3]>rng[ax1]) { int t=ax1; ax1=ax3; ax3=t; }
   if (rng[ax3]>rng[ax2]) { int t=ax2; ax2=ax3; ax3=t; }
   if (is1dp) *is1dp=((rng[ax2]<=fmax(1.0e-10,rng[ax1]*1.0e-7))?1:0);
   wvals=(double *)malloc(sizeof(double)*count);
   if (!wvals) return 0;
   for (nf=ne->nf; nf; nf=nf->next) if (nf->coord==0) wvals[nw++]=nf_axis_value(&nf->p,ax3);
   if (nw<=0) { free(wvals); return 0; }
   wmin=wmax=wvals[0];
   for (ii=1;ii<nw;ii++) { if (wvals[ii]<wmin) wmin=wvals[ii]; if (wvals[ii]>wmax) wmax=wvals[ii]; }
   wtol=fabs(wmax-wmin)*1.0e-7; if (wtol<1.0e-10) wtol=1.0e-10;
   nw=nf_unique_sorted(wvals,nw,wtol);
   selected_slice=nearfield_sph_radius_index;
   if (selected_slice<0) selected_slice=0;
   if (selected_slice>=nw) selected_slice=nw-1;
   selected_w=wvals[selected_slice];
   free(wvals);
   if (ax3p) *ax3p=ax3;
   if (wp) *wp=selected_w;
   if (wtolp) *wtolp=wtol;
   return 1;
}

static int nf_sample_is_displayed(NECoutput *ne,Nearfield *nf)
{
   if (!ne || !nf) return 0;
   if (gainplot==GPnearfieldSph) {
      double r,th,ph,rvals[256];
      int nr,ri;
      if (nf->coord!=1) return 0;
      nr=nf_sph_radius_values(ne,rvals,256,0.0);
      if (nr<=0) return 1;
      ri=nearfield_sph_radius_index;
      if (ri<0) ri=0;
      if (ri>=nr) ri=nr-1;
      nf_get_sph_coords(nf,&r,&th,&ph);
      return nf_sph_same_radius(r,rvals[ri]);
   }
   if (gainplot==GPnearfield) {
      if (nf_has_rect_samples(ne)) {
         int ax3,is1d=0;
         double w,wtol;
         if (nf->coord!=0) return 0;
         if (!nf_rect_selected_slice(ne,&ax3,&w,&wtol,&is1d)) return 1;
         if (is1d) return 1;
         return fabs(nf_axis_value(&nf->p,ax3)-w)<=wtol;
      }
      return nf->coord==1;
   }
   return 0;
}

int nearfield_marker_select_at_screen(double sx,double sy)
{
   NECoutput *ne;
   Nearfield *nf;
   int ord=0,bestord=-1;
   double bestd2=1.0e99;

   if (rp_index<0 || rp_index>=numneco) return 0;
   if (gainplot!=GPnearfield && gainplot!=GPnearfieldSph) return 0;
   ne=neco+rp_index;
   if (!ne->nf) return 0;

   for (nf=ne->nf; nf; nf=nf->next,ord++) {
      Point p0;
      double c[2],dx,dy,d2,mag;
      if (!nf_sample_is_displayed(ne,nf)) continue;
      mag=nf_display_mag_for_sample(nf,NULL);
      if (mag<0.0) continue;
      p0=nf->p;
      proj(&p0,c);
      dx=c[0]-sx; dy=c[1]-sy; d2=dx*dx+dy*dy;
      if (d2<bestd2) { bestd2=d2; bestord=ord; }
   }
   if (bestord<0) return 0;
   /* Use a finite picking radius so an accidental click in an empty area does
      not jump to a far-away sample. */
   if (bestd2>28.0*28.0) return 0;
   nearfield_marker_active=1;
   nearfield_marker_rp_index=rp_index;
   nearfield_marker_ordinal=bestord;
   return 1;
}

static void draw_nearfield_marker(void)
{
   NECoutput *ne;
   Nearfield *nf;
   Point p0;
   double c[2],mag,r=0.0,th=0.0,ph=0.0;
   int prefer_e=1;
   char s[256];
   const char *unit,*comp,*field;

   if (!nearfield_marker_active) return;
   if (rp_index<0 || rp_index>=numneco) return;
   if (nearfield_marker_rp_index!=rp_index) return;
   ne=neco+rp_index;
   if (nearfield_marker_ordinal<0 || nearfield_marker_ordinal>=nf_count_total_samples(ne)) return;
   nf=nf_by_ordinal(ne,nearfield_marker_ordinal);
   if (!nf || !nf_sample_is_displayed(ne,nf)) return;
   mag=nf_display_mag_for_sample(nf,&prefer_e);
   if (mag<0.0) return;
   p0=nf->p;
   proj(&p0,c);

   SetForeground(&c_exci);
   SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(c[0]-8,c[1],c[0]+8,c[1]);
   DrawLine(c[0],c[1]-8,c[0],c[1]+8);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   field=prefer_e?"E":"H";
   unit=prefer_e?"V/m":"A/m";
   comp=nf_component_label_for_sample(nf);
   if (nf->coord==1) {
      nf_get_sph_coords(nf,&r,&th,&ph);
      snprintf(s,sizeof(s),"NF marker: %s %s = %.4g %s   r=%.4g  theta=%.3g  phi=%.3g   x=%.4g y=%.4g z=%.4g",
               field,comp,mag,unit,r,th,ph,nf->p.x,nf->p.y,nf->p.z);
   } else {
      snprintf(s,sizeof(s),"NF marker: %s %s = %.4g %s   x=%.4g y=%.4g z=%.4g",
               field,comp,mag,unit,nf->p.x,nf->p.y,nf->p.z);
   }
   SetForeground(&c_exci);
   DrawString(12,winsizey-2*fontheight,s,0,0);
}



typedef struct {
   NFGridSample *s;
   int ns;
   int nth;
   int nph;
   int full_phi;
} NFSphTopo;

typedef struct {
   Point p[4];
   double mag;
   double depth;
} NFSphQuad;

static double nf_point_dist(Point *a,Point *b)
{
   double dx=a->x-b->x, dy=a->y-b->y, dz=a->z-b->z;
   return sqrt(dx*dx+dy*dy+dz*dz);
}

static double nf_unwrap_deg_to(double a,double ref)
{
   while (a-ref>180.0) a-=360.0;
   while (a-ref<-180.0) a+=360.0;
   return a;
}

static double nf_xy_phi_deg(Point *p)
{
   double ph=atan2(p->y,p->x)*180.0/M_PI;
   if (ph<0.0) ph+=360.0;
   return ph;
}

static int nf_sph_build_ordered_topology(NECoutput *ne,double rsel,int prefer_e,double maxmag,NFSphTopo *topo)
{
   Nearfield *nf;
   int ns=0,i,k,nth=0,nph=1,first_jump=-1;
   double minstep=1.0e99;
   double jump_thr;
   double *dist=NULL;

   memset(topo,0,sizeof(*topo));
   if (!ne || !ne->nf || maxmag<=0.0) return 0;

   for (nf=ne->nf; nf; nf=nf->next) {
      double r,th,ph;
      if (nf->coord!=1) continue;
      nf_get_sph_coords(nf,&r,&th,&ph);
      if (!nf_sph_same_radius(r,rsel)) continue;
      if (prefer_e==1 && !nf->evalid) continue;
      if (prefer_e!=1 && !nf->hvalid) continue;
      ns++;
   }
   if (ns<=0) return 0;

   topo->s=(NFGridSample *)calloc((size_t)ns,sizeof(NFGridSample));
   dist=(double *)calloc((size_t)((ns>1)?(ns-1):1),sizeof(double));
   if (!topo->s || !dist) {
      if (topo->s) free(topo->s);
      if (dist) free(dist);
      memset(topo,0,sizeof(*topo));
      return 0;
   }

   i=0;
   for (nf=ne->nf; nf; nf=nf->next) {
      double r,th,ph,mag;
      if (nf->coord!=1) continue;
      nf_get_sph_coords(nf,&r,&th,&ph);
      if (!nf_sph_same_radius(r,rsel)) continue;
      if (prefer_e==1 && nf->evalid) mag=nf_sph_mag_component(nf,1,nearfield_comp_mode);
      else if (prefer_e!=1 && nf->hvalid) mag=nf_sph_mag_component(nf,0,nearfield_comp_mode);
      else continue;
      topo->s[i].p=nf->p;
      topo->s[i].mag=mag;
      topo->s[i].have=1;
      i++;
   }
   topo->ns=ns;

   for (i=1;i<ns;i++) {
      double d=nf_point_dist(&topo->s[i-1].p,&topo->s[i].p);
      dist[i-1]=d;
      if (d>1.0e-10 && d<minstep) minstep=d;
   }
   if (minstep>=1.0e98) minstep=0.0;
   jump_thr=fmax(0.10*fmax(fabs(rsel),1.0),10.0*minstep);
   for (i=1;i<ns;i++) {
      if (dist[i-1]>jump_thr) { first_jump=i; break; }
   }
   free(dist);

   if (first_jump>1 && ns%first_jump==0) {
      nth=first_jump;
      nph=ns/nth;
   } else {
      /* No row-to-row jump: this is a 1-D angular/radial cut on this shell.
         Decide whether it is a theta-like curve or a phi-like curve from the
         change in XY azimuth. */
      double ph0=0.0,ph1=0.0,span=0.0,prev=0.0;
      int haveph=0;
      for (i=0;i<ns;i++) {
         double rho=hypot(topo->s[i].p.x,topo->s[i].p.y);
         if (rho<1.0e-8*fmax(fabs(rsel),1.0)) continue;
         if (!haveph) { ph0=prev=nf_xy_phi_deg(&topo->s[i].p); haveph=1; }
         else { ph1=nf_unwrap_deg_to(nf_xy_phi_deg(&topo->s[i].p),prev); span+=fabs(ph1-prev); prev=ph1; }
      }
      (void)ph0;
      if (haveph && span>5.0) { nth=1; nph=ns; }
      else { nth=ns; nph=1; }
   }

   if (nth<1) nth=ns;
   if (nph<1) nph=1;
   topo->nth=nth;
   topo->nph=nph;

   if (nph>1) {
      double first=0.0,last=0.0,prev=0.0,dph=0.0,span;
      double best_rho=-1.0;
      int rows=0, phi_ith=0;

      /* Use a non-pole sample to estimate the phi span.  At theta poles
         x=y=0, so atan2() cannot reveal the actual NEC phi column. */
      for (i=0;i<nth;i++) {
         double rho=hypot(topo->s[i].p.x,topo->s[i].p.y);
         if (rho>best_rho) { best_rho=rho; phi_ith=i; }
      }
      for (k=0;k<nph;k++) {
         int idx=k*nth+phi_ith;
         double ph=nf_xy_phi_deg(&topo->s[idx].p);
         if (k==0) { first=last=prev=ph; }
         else { ph=nf_unwrap_deg_to(ph,prev); dph=fabs(ph-prev); last=ph; prev=ph; }
         rows++;
      }
      span=fabs(last-first);
      if (rows>2 && dph>0.0 && (span>=359.0 || fabs((span+dph)-360.0)<=1.5*fmax(dph,1.0))) topo->full_phi=1;
   }
   return ns;
}

static void nf_sph_free_topology(NFSphTopo *topo)
{
   if (topo && topo->s) free(topo->s);
   if (topo) memset(topo,0,sizeof(*topo));
}

static int nf_sphquad_depth_cmp(const void *a,const void *b)
{
   const NFSphQuad *qa=(const NFSphQuad *)a;
   const NFSphQuad *qb=(const NFSphQuad *)b;
   if (qa->depth<qb->depth) return -1;
   if (qa->depth>qb->depth) return 1;
   return 0;
}

static void nf_sphquad_set(NFSphQuad *q,NFGridSample *g00,NFGridSample *g10,NFGridSample *g11,NFGridSample *g01)
{
   Point pc;
   q->p[0]=g00->p;
   q->p[1]=g10->p;
   q->p[2]=g11->p;
   q->p[3]=g01->p;
   q->mag=0.25*(g00->mag+g01->mag+g10->mag+g11->mag);
   pc.x=0.25*(q->p[0].x+q->p[1].x+q->p[2].x+q->p[3].x);
   pc.y=0.25*(q->p[0].y+q->p[1].y+q->p[2].y+q->p[3].y);
   pc.z=0.25*(q->p[0].z+q->p[1].z+q->p[2].z+q->p[3].z);
   q->depth=point_depth(&pc);
}

static int nf_draw_spherical_ordered_curve(NFSphTopo *topo,double maxmag)
{
   int i,drawn=0;
   if (!topo || !topo->s || topo->ns<2 || maxmag<=0.0) return 0;
   SetLineAttributes(3, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<topo->ns-1;i++) {
      double c0[2],c1[2],mag;
      if (!topo->s[i].have || !topo->s[i+1].have) continue;
      mag=0.5*(topo->s[i].mag+topo->s[i+1].mag);
      nf_heat_colour(mag,maxmag);
      proj(&topo->s[i].p,c0);
      proj(&topo->s[i+1].p,c1);
      DrawLine(c0[0],c0[1],c1[0],c1[1]);
      drawn++;
   }
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   return drawn;
}

static int nf_draw_spherical_surface_grid(NECoutput *ne,double rsel,int prefer_e,double maxmag,int count)
{
   NFSphTopo topo;
   NFSphQuad *qv=NULL;
   int i,j,drawn=0,nq=0,maxq=0;
   (void)count;

   if (!nf_sph_build_ordered_topology(ne,rsel,prefer_e,maxmag,&topo)) return 0;

   if (topo.nth<2 || topo.nph<2) {
      drawn=nf_draw_spherical_ordered_curve(&topo,maxmag);
      nf_sph_free_topology(&topo);
      return drawn;
   }

   maxq=(topo.nth-1)*(topo.nph-1) + (topo.full_phi ? (topo.nth-1) : 0);
   if (maxq<1) {
      nf_sph_free_topology(&topo);
      return 0;
   }
   qv=(NFSphQuad *)malloc((size_t)maxq*sizeof(NFSphQuad));
   if (!qv) {
      nf_sph_free_topology(&topo);
      return 0;
   }

   for (j=0;j<topo.nph-1;j++) {
      for (i=0;i<topo.nth-1;i++) {
         NFGridSample *g00=&topo.s[j*topo.nth+i];
         NFGridSample *g10=&topo.s[j*topo.nth+i+1];
         NFGridSample *g01=&topo.s[(j+1)*topo.nth+i];
         NFGridSample *g11=&topo.s[(j+1)*topo.nth+i+1];
         if (!g00->have || !g01->have || !g10->have || !g11->have) continue;
         nf_sphquad_set(&qv[nq++],g00,g10,g11,g01);
      }
   }

   /* Full 360-degree spherical grids that do not repeat the first phi column
      need one genuine periodic seam.  Partial sectors deliberately remain
      open: no artificial wrap, side wall, or cap is generated. */
   if (topo.full_phi) {
      double seamdist=nf_point_dist(&topo.s[0].p,&topo.s[(topo.nph-1)*topo.nth].p);
      if (seamdist>1.0e-6*fmax(fabs(rsel),1.0)) {
         j=topo.nph-1;
         for (i=0;i<topo.nth-1;i++) {
            NFGridSample *g00=&topo.s[j*topo.nth+i];
            NFGridSample *g10=&topo.s[j*topo.nth+i+1];
            NFGridSample *g01=&topo.s[i];
            NFGridSample *g11=&topo.s[i+1];
            if (!g00->have || !g01->have || !g10->have || !g11->have) continue;
            nf_sphquad_set(&qv[nq++],g00,g10,g11,g01);
         }
      }
   }

   if (nq>1) qsort(qv,nq,sizeof(NFSphQuad),nf_sphquad_depth_cmp);
   for (i=0;i<nq;i++) {
      Point2D poly[4];
      nf_heat_colour(qv[i].mag,maxmag);
      nf_project_quad(&qv[i].p[0],&qv[i].p[1],&qv[i].p[2],&qv[i].p[3],poly);
      FillPolygon(poly,4);
      drawn++;
   }

   free(qv);
   nf_sph_free_topology(&topo);
   return drawn;
}

static void draw_nearfield_spherical(int ie,NECoutput *ne)
{
   Nearfield *nf;
   double rvals[256], rsel=0.0;
   double thmin=0,thmax=0,phmin=0,phmax=0,dth=1e30,dph=1e30;
   double maxmag=0.0,maxvecmag=0.0,floor_db,legend_min;
   int nr,ri,first=1,count=0,use_e=0,use_h=0,prefer_e=0;
   char msg[256], legcomp[16], unit[8];
   double si,co;

   (void)ie;
   if (!ne || !ne->nf) return;
   nr=nf_sph_radius_values(ne,rvals,256,0.0);
   if (nr<=0) return;
   ri=nearfield_sph_radius_index;
   if (ri<0) ri=0;
   if (ri>=nr) ri=nr-1;
   rsel=rvals[ri];

   if (nearfield_field_mode==1) prefer_e=1;
   else if (nearfield_field_mode==2) prefer_e=0;
   else prefer_e=-1;

   for (nf=ne->nf; nf; nf=nf->next) {
      double mag=0.0,vmag=0.0,r,th,ph;
      nf_get_sph_coords(nf,&r,&th,&ph);
      if (!nf_sph_same_radius(r,rsel)) continue;
      if (first) { thmin=thmax=th; phmin=phmax=ph; first=0; }
      else {
         if (th<thmin) thmin=th;
         if (th>thmax) thmax=th;
         if (ph<phmin) phmin=ph;
         if (ph>phmax) phmax=ph;
      }
      if (nf->evalid) use_e=1;
      if (nf->hvalid) use_h=1;
      if ((prefer_e==1 && nf->evalid) || (prefer_e<0 && nf->evalid)) {
         mag=nf_sph_mag_component(nf,1,nearfield_comp_mode);
         vmag=nf_vec_mag_total(nf->ere,nf->eim);
      } else if (nf->hvalid) {
         mag=nf_sph_mag_component(nf,0,nearfield_comp_mode);
         vmag=nf_vec_mag_total(nf->hre,nf->him);
      }
      if (mag>maxmag) maxmag=mag;
      if (vmag>maxvecmag) maxvecmag=vmag;
      count++;
   }
   if (count<=0 || maxmag<=0.0) return;
   if (nearfield_field_mode==1 && !use_e) return;
   if (nearfield_field_mode==2 && !use_h) return;
   if (nearfield_field_mode==0) prefer_e=use_e?1:0;

   /* Estimate angular cell size from nearest neighbours. */
   {
      double prevth=1e99, prevph=1e99;
      for (nf=ne->nf; nf; nf=nf->next) {
         double r,th,ph;
         nf_get_sph_coords(nf,&r,&th,&ph);
         if (!nf_sph_same_radius(r,rsel)) continue;
         if (prevth<1e98) { double d=fabs(th-prevth); if (d>1e-9 && d<dth) dth=d; }
         if (prevph<1e98) { double d=fabs(ph-prevph); if (d>1e-9 && d<dph) dph=d; }
         prevth=th; prevph=ph;
      }
      if (dth>=1e29) dth=(thmax>thmin)?(thmax-thmin)/sqrt((double)count):5.0;
      if (dph>=1e29) dph=(phmax>phmin)?(phmax-phmin)/sqrt((double)count):5.0;
      if (dth<=0) dth=5.0;
      if (dph<=0) dph=5.0;
   }

   floor_db=nearfield_floor_db;
   if (!isfinite(floor_db)) floor_db=-40.0;
   if (floor_db>-5.0) floor_db=-5.0;
   if (floor_db<-80.0) floor_db=-80.0;
   legend_min=maxmag*pow(10.0,floor_db/20.0);
   if (!isfinite(legend_min) || legend_min<0.0) legend_min=0.0;
   nearfield_leg_min=legend_min;
   nearfield_leg_max=maxmag;
   nearfield_leg_active=(nearfield_style_mode!=3);
   if (nearfield_comp_mode==1) strcpy(legcomp,"r");
   else if (nearfield_comp_mode==2) strcpy(legcomp,"theta");
   else if (nearfield_comp_mode==3) strcpy(legcomp,"phi");
   else legcomp[0]='\0';
   strcpy(unit,(prefer_e==1)?"V/m":"A/m");
   snprintf(nearfield_leg_label,sizeof(nearfield_leg_label),"|%c%s| [%s]",(prefer_e==1)?'E':'H',legcomp,unit);

   if (nearfield_style_mode!=3) {
      (void)nf_draw_spherical_surface_grid(ne,rsel,prefer_e,maxmag,count);
   }

   si=sin(-animphase); co=cos(-animphase);
   if (nearfield_style_mode!=2) {
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      for (nf=ne->nf; nf; nf=nf->next) {
         Point pe;
         double v[3],c0[2],c1[2],scale,mag,r,th,ph;
         nf_get_sph_coords(nf,&r,&th,&ph);
         if (!nf_sph_same_radius(r,rsel)) continue;
         int i;
         if (prefer_e==1 && nf->evalid) {
            for (i=0;i<3;i++) v[i]=nf->ere[i]*co + nf->eim[i]*si;
            mag=nf_vec_mag_total(nf->ere,nf->eim);
            SetForeground(&c_efield);
         } else if (nf->hvalid) {
            for (i=0;i<3;i++) v[i]=nf->hre[i]*co + nf->him[i]*si;
            mag=nf_vec_mag_total(nf->hre,nf->him);
            SetForeground(&c_hfield);
         } else continue;
         if (mag<=0.0 || maxvecmag<=0.0) continue;
         scale=0.06*nearfield_vec_scale*((rsel>0.0)?rsel:1.0)/maxvecmag;
         pe.x=nf->p.x + scale*v[0];
         pe.y=nf->p.y + scale*v[1];
         pe.z=nf->p.z + scale*v[2];
         proj(&nf->p,c0); proj(&pe,c1);
         nf_draw_arrow_screen(c0[0],c0[1],c1[0],c1[1]);
      }
      SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   }

   if (nearfield_leg_active) draw_nearfieldlegend();
   draw_nearfield_marker();
   SetForeground(&c_axis);
   {
      const char *comp=(nearfield_comp_mode==1)?"r":(nearfield_comp_mode==2)?"theta":(nearfield_comp_mode==3)?"phi":"total";
      const char *style=(nearfield_style_mode==1)?"cells+vectors":(nearfield_style_mode==2)?"surface":(nearfield_style_mode==3)?"vectors only":"surface+vectors";
      snprintf(msg,sizeof(msg),"Near %s field spherical: %s, %s, r %.4g (%d/%d), floor %.0f dB, vec x%.2g, %d samples, max %.3g %s",
               prefer_e==1?"electric":"magnetic",comp,style,rsel,ri+1,nr,nearfield_floor_db,nearfield_vec_scale,count,maxmag,unit);
   }
   DrawString(12,24,msg,0,0);
}

void draw_nearfield(int ie,NECoutput *ne)      /* draw the E and H field and Poynting vectors */
{
   Nearfield *nf,*prev;
   double minv[3],maxv[3],rng[3],stepv[3];
   double maxmag=0.0, maxvecmag=0.0;
   int first=1,count=0,use_e=0,use_h=0,prefer_e=0;
   int ax1=0,ax2=1,ax3=2;
   double s1,s2;
   int stride,idx;
   int selected_slice=-1;
   double selected_w=0.0, selected_wtol=0.0;
   double si,co;
   double floor_db,legend_min;
   char msg[256], legcomp[8], unit[8];

   (void)ie;
   if (gainplot==GPnearfieldSph) { draw_nearfield_spherical(ie,ne); return; }
   if (gainplot==GPnearfield) {
      int have_rect=0, have_sph=0;
      Nearfield *tnf;
      for (tnf=ne->nf; tnf; tnf=tnf->next) {
         if (tnf->coord==0) have_rect=1;
         if (tnf->coord==1) have_sph=1;
      }
      if (!have_rect && have_sph) { draw_nearfield_spherical(ie,ne); return; }
   }
   nf = ne->nf;
   if (nf==NULL) return;

   /* rectangular Near Field must display only rectangular NEC near-field data.
      NEC spherical NE/NH output is stored as Cartesian LOCATION samples too,
      so without this guard it appears as scattered points/vectors in the
      rectangular renderer.  Leave the view blank and let spherical Near Field handle
      those samples. */
   {
      int have_rect=0;
      Nearfield *tnf;
      for (tnf=ne->nf; tnf; tnf=tnf->next) {
         if (tnf->coord==0) { have_rect=1; break; }
      }
      if (!have_rect) return;
   }

   if (nearfield_field_mode==1) prefer_e=1;
   else if (nearfield_field_mode==2) prefer_e=0;
   else prefer_e=-1;

   minv[0]=minv[1]=minv[2]=0.0;
   maxv[0]=maxv[1]=maxv[2]=0.0;
   stepv[0]=stepv[1]=stepv[2]=1.0e30;
   prev=NULL;

   /* First pass: decide whether we show E or H, find plane/range, and get
      an approximate NEC sampling step.  NEC NE/NH grids are rectangular and
      axis-aligned, so the two largest coordinate ranges are the plotting plane. */
   for (nf=ne->nf; nf; nf=nf->next) {
      double v[3];
      double mag=0.0;
      if (nf->coord!=0) continue;
      v[0]=nf->p.x; v[1]=nf->p.y; v[2]=nf->p.z;
      if (first) {
         int i;
         for (i=0;i<3;i++) minv[i]=maxv[i]=v[i];
         first=0;
      } else {
         int i;
         for (i=0;i<3;i++) {
            if (v[i]<minv[i]) minv[i]=v[i];
            if (v[i]>maxv[i]) maxv[i]=v[i];
         }
      }
      if (prev) {
         double pv[3]; int i;
         pv[0]=prev->p.x; pv[1]=prev->p.y; pv[2]=prev->p.z;
         for (i=0;i<3;i++) {
            double d=fabs(v[i]-pv[i]);
            if (d>1.0e-12 && d<stepv[i]) stepv[i]=d;
         }
      }
      if (nf->evalid) use_e=1;
      if (nf->hvalid) use_h=1;
      if ((prefer_e==1 && nf->evalid) || (prefer_e<0 && nf->evalid)) {
         mag=nf_vec_mag_component(nf->ere,nf->eim,nearfield_comp_mode);
         {
            double vmag=nf_vec_mag_total(nf->ere,nf->eim);
            if (vmag>maxvecmag) maxvecmag=vmag;
         }
      } else if (nf->hvalid) {
         mag=nf_vec_mag_component(nf->hre,nf->him,nearfield_comp_mode);
         {
            double vmag=nf_vec_mag_total(nf->hre,nf->him);
            if (vmag>maxvecmag) maxvecmag=vmag;
         }
      }
      if (mag>maxmag) maxmag=mag;
      prev=nf;
      count++;
   }
   if (count<=0 || maxmag<=0.0) return;
   if (!use_e && !use_h) return;
   if (nearfield_field_mode==1 && !use_e) return;
   if (nearfield_field_mode==2 && !use_h) return;
   if (nearfield_field_mode==0) prefer_e=use_e?1:0;

   floor_db=nearfield_floor_db;
   if (!isfinite(floor_db)) floor_db=-40.0;
   if (floor_db>-5.0) floor_db=-5.0;
   if (floor_db<-80.0) floor_db=-80.0;
   legend_min=maxmag*pow(10.0,floor_db/20.0);
   if (!isfinite(legend_min) || legend_min<0.0) legend_min=0.0;
   nearfield_leg_min=legend_min;
   nearfield_leg_max=maxmag;
   nearfield_leg_active=(nearfield_style_mode!=3);
   if (nearfield_comp_mode==1) strcpy(legcomp,"x");
   else if (nearfield_comp_mode==2) strcpy(legcomp,"y");
   else if (nearfield_comp_mode==3) strcpy(legcomp,"z");
   else legcomp[0]='\0';
   strcpy(unit,(prefer_e==1)?"V/m":"A/m");
   snprintf(nearfield_leg_label,sizeof(nearfield_leg_label),"|%c%s| [%s]",
            (prefer_e==1)?'E':'H', legcomp, unit);

   rng[0]=maxv[0]-minv[0]; rng[1]=maxv[1]-minv[1]; rng[2]=maxv[2]-minv[2];
   /* sort axes by range, descending */
   if (rng[ax2]>rng[ax1]) { int t=ax1; ax1=ax2; ax2=t; }
   if (rng[ax3]>rng[ax1]) { int t=ax1; ax1=ax3; ax3=t; }
   if (rng[ax3]>rng[ax2]) { int t=ax2; ax2=ax3; ax3=t; }

   if (stepv[ax1]>=1.0e29) stepv[ax1]=(rng[ax1]>0.0)?rng[ax1]/sqrt((double)count):1.0;
   if (stepv[ax2]>=1.0e29) stepv[ax2]=(rng[ax2]>0.0)?rng[ax2]/sqrt((double)count):stepv[ax1];

   {
      double *wvals=(double *)malloc(sizeof(double)*count);
      int nw=0,ii;
      double wmin,wmax;
      if (wvals) {
         for (nf=ne->nf; nf; nf=nf->next) if (nf->coord==0) wvals[nw++]=nf_axis_value(&nf->p,ax3);
         if (nw>0) {
            wmin=wmax=wvals[0];
            for (ii=1;ii<nw;ii++) { if (wvals[ii]<wmin) wmin=wvals[ii]; if (wvals[ii]>wmax) wmax=wvals[ii]; }
            selected_wtol=fabs(wmax-wmin)*1.0e-7; if (selected_wtol<1.0e-10) selected_wtol=1.0e-10;
            nw=nf_unique_sorted(wvals,nw,selected_wtol);
            if (nw>0) {
               selected_slice=nearfield_sph_radius_index;
               if (selected_slice<0) selected_slice=0;
               if (selected_slice>=nw) selected_slice=nw-1;
               selected_w=wvals[selected_slice];
            }
         }
         free(wvals);
      }
   }
   if (nearfield_style_mode==1) {
      /* cells mode: leave small gaps so individual NEC samples are visible */
      s1=0.47*stepv[ax1];
      s2=0.47*stepv[ax2];
   } else {
      /* smooth mode: slightly overlap cells, removing the distracting grid */
      s1=0.56*stepv[ax1];
      s2=0.56*stepv[ax2];
   }
   if (s1<=0.0) s1=0.005*((rng[ax1]>0.0)?rng[ax1]:1.0);
   if (s2<=0.0) s2=0.005*((rng[ax2]>0.0)?rng[ax2]:1.0);

   /* Draw a normalized dB surface map.  In smooth/heatmap mode, draw a true
      surface made from the NEC near-field grid and subdivide each quad for a
      softer color transition.  The explicit cell renderer is kept for the
      cells+vectors mode and as a fallback for irregular/incomplete grids. */
   if (nearfield_style_mode!=3) {
      int drew_surface=0;
      if (nearfield_style_mode!=1)
         drew_surface=nf_draw_smooth_surface(ne,ax1,ax2,ax3,prefer_e,maxmag,count,selected_slice);
      if (!drew_surface) for (nf=ne->nf; nf; nf=nf->next) {
         Point2D poly[4];
         double mag;
         if (nf->coord!=0) continue;
         if (selected_slice>=0 && fabs(nf_axis_value(&nf->p,ax3)-selected_w)>selected_wtol) continue;
         if (prefer_e==1 && nf->evalid) mag=nf_vec_mag_component(nf->ere,nf->eim,nearfield_comp_mode);
         else if (nf->hvalid) mag=nf_vec_mag_component(nf->hre,nf->him,nearfield_comp_mode);
         else continue;
         nf_heat_colour(mag,maxmag);
         nf_project_cell(&nf->p,ax1,ax2,s1,s2,poly);
         FillPolygon(poly,4);
      }
   }

   /* Vector overlay.  Draw every NEC near-field sample so an NX x NY plane
      shows NX*NY vectors.  Older builds decimated to about 160 vectors, which
      made a 41x41 NF grid appear to have far fewer arrows than the solver
      actually produced.  The vec slider controls length, not density. */
   stride=1;
   si=sin(-animphase);
   co=cos(-animphase);
   idx=0;
   if (nearfield_style_mode!=2) {
      SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      for (nf=ne->nf; nf; nf=nf->next,idx++) if ((idx%stride)==0) {
         Point pe;
         double v[3], c0[2], c1[2], scale, mag;
         int i;
         if (nf->coord!=0) continue;
         if (selected_slice>=0 && fabs(nf_axis_value(&nf->p,ax3)-selected_w)>selected_wtol) continue;
         if (prefer_e==1 && nf->evalid) {
            for (i=0;i<3;i++) v[i] = nf->ere[i]*co + nf->eim[i]*si;
            mag=nf_vec_mag_total(nf->ere,nf->eim);
            SetForeground(&c_efield);
         } else if (nf->hvalid) {
            for (i=0;i<3;i++) v[i] = nf->hre[i]*co + nf->him[i]*si;
            mag=nf_vec_mag_total(nf->hre,nf->him);
            SetForeground(&c_hfield);
         } else continue;
         if (mag<=0.0 || maxvecmag<=0.0) continue;
         /* Length is now field-strength proportional.  The previous code divided
            by each sample magnitude, normalizing every vector to the same length. */
         scale=1.05*nearfield_vec_scale*((s1>s2)?s1:s2)/maxvecmag;
         pe.x = nf->p.x + scale*v[0];
         pe.y = nf->p.y + scale*v[1];
         pe.z = nf->p.z + scale*v[2];
         proj(&nf->p,c0); proj(&pe,c1);
         nf_draw_arrow_screen(c0[0],c0[1],c1[0],c1[1]);
      }
      SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   }

   if (nearfield_leg_active) draw_nearfieldlegend();
   draw_nearfield_marker();

   SetForeground(&c_axis);
   {
      const char *comp = (nearfield_comp_mode==1)?"x":(nearfield_comp_mode==2)?"y":(nearfield_comp_mode==3)?"z":"total";
      const char *style = (nearfield_style_mode==1)?"cells+vectors":(nearfield_style_mode==2)?"surface":(nearfield_style_mode==3)?"vectors only":"surface+vectors";
      snprintf(msg,sizeof(msg),"Near %s field: %s, %s, floor %.0f dB, vec x%.2g, %d samples, max %.3g %s",
               prefer_e==1?"electric":"magnetic", comp, style, nearfield_floor_db, nearfield_vec_scale, count, maxmag, unit);
   }
   DrawString(12,24,msg,0,0);
   DrawString(12,24+fontheight,"Use RP controls for E/H, component, style and floor",0,0);
}



/* ------------------------- gain pattern drawing (non-opaque) ----------------------------------------------------------- */


void draw_polref(void)
{
   SetForeground(&c_gain_lin); DrawString(winsizex-5,5+0*fontheight,"linear",1,1);
   SetForeground(&c_gain_lhcp); DrawString(winsizex-5,5+1*fontheight,"left-hand circular",1,1);
   SetForeground(&c_gain_rhcp); DrawString(winsizex-5,5+2*fontheight,"right-hand circular",1,1);
}

static double gaindb_colormin=0;
static double gaindb_colormax=0;

static void draw_gainlegend(void)
{
   int x0,y0,w,h,i,lfh,nticks;
   char s[64];

   if (polarization==POLcolour) return;
   if (gaindb_max<gaindb_min) return;

   lfh = legend_font_unit();
   w = 2*lfh;
   h = 40*lfh;
   if (h>winsizey-7*lfh) h=winsizey-7*lfh;
   if (h<6*lfh) h=6*lfh;
   x0 = winsizex - 10*lfh;
#ifdef _WIN32
   x0 += 2*lfh;
#endif
   y0 = 3*lfh;
   if (x0<10) x0=10;
   if (y0<10) y0=10;

   for (i=0;i<h;i++) {
      double t = (double)(h-1-i)/(double)(h>1 ? h-1 : 1);
      double db = gaindb_colormin + t*(gaindb_colormax-gaindb_colormin);
      setgaincolour(db);
      DrawLine(x0,y0+i,x0+w,y0+i);
   }

   SetForeground(&c_axis);
   DrawLine(x0,y0,x0+w,y0);
   DrawLine(x0+w,y0,x0+w,y0+h);
   DrawLine(x0+w,y0+h,x0,y0+h);
   DrawLine(x0,y0+h,x0,y0);

   {
      int k;
      nticks = (h >= 32*lfh) ? 8 : 4;
      for (k=0;k<=nticks;k++) {
         double frac = 1.0 - ((double)k/(double)nticks);
         int yy = y0 + (int)((1.0-frac)*h + 0.5);
         double dbv = gaindb_colormin + frac*(gaindb_colormax-gaindb_colormin);
         DrawLine(x0+w,yy,x0+w+lfh/2,yy);
         if (polarization_is_field_component()) {
            double v = pow(10.0, dbv/20.0);
            sprintf(s,"%.3g V/m",v);
         } else sprintf(s,"%.1f dBi",dbv);
         DrawLegendStringLL(x0+w+lfh,yy,s);
      }
   }
   DrawLegendString(x0+w/2.0,y0-1.2*lfh,(char*)display_quantity_label(),0.5,1);
}


void setpolcolour(double axial)
{
   if (axial>Polthr) SetForeground(&c_gain_lhcp);
   else if (axial<-Polthr) SetForeground(&c_gain_rhcp);
   else SetForeground(&c_gain_lin);
}

void setgaincolour(double db)
{
   int idx;
   double t;
   if (gaindb_colormax<=gaindb_colormin) idx=NC_gain-1;
   else {
      t=(db-gaindb_colormin)/(gaindb_colormax-gaindb_colormin);
      if (t<0) t=0;
      else if (t>1) t=1;
      idx=(int)(t*(NC_gain-1)+0.5);
   }
   SetForeground(c_gaingrad+idx);
}

static double rp_realized_mismatch_loss_db(void)
{
   double loss;
   if (!rp_realized_gain_mode) return 0.0;
   if (polarization_is_field_component() || polarization==POLcolour) return 0.0;
   if (rp_index<0 || rp_index>=numneco) return 0.0;
   loss=neco[rp_index].d[neco_mismatch_loss];
   if (!isfinite(loss) || loss<0.0 || loss>199.0) return 0.0;
   return loss;
}

double displayed_gain_db(Gain *g)
{
   double f,db;

   if (polarization==POLetheta) {
      if (g->etheta<=0) return globalmaxdb-200;
      return 20*log10(g->etheta);
   }
   if (polarization==POLephi) {
      if (g->ephi<=0) return globalmaxdb-200;
      return 20*log10(g->ephi);
   }

   f=calc_polfactor(polarization,g);
   if (f<1e-200) return globalmaxdb-200;
   db=g->total+10*log10(f);
   db-=rp_realized_mismatch_loss_db();
   return db;
}

static void update_gain_range(Radpattern *rp)
{
   int i,j;
   double rawmin=DBL_MAX, floor_db;

   gaindb_max=-DBL_MAX;
   for (j=0;j<rp->numphi;j++)
      for (i=0;i<rp->numtheta;i++) {
         double db=displayed_gain_db(&rp->gain[j][i]);
         if (isfinite(db)) {
            if (db<rawmin) rawmin=db;
            if (db>gaindb_max) gaindb_max=db;
         }
      }

   if (rawmin==DBL_MAX || !isfinite(gaindb_max)) {
      gaindb_min=gaindb_max=0;
      gaindb_colormin=0;
      gaindb_colormax=0;
      return;
   }

   floor_db=DBL_MAX;
   if (rp_index>=0 && rp_index<numneco) {
      floor_db=(polarization==POLnone) ? neco[rp_index].d[neco_vgain] : neco[rp_index].d[neco_vgain2];
      if (!isfinite(floor_db) || floor_db>=gaindb_max) floor_db=DBL_MAX;
   }
   if (isfinite(gainfloor)) {
      if (gainfloor>-10.0) gainfloor=-10.0;
      if (gainfloor<-60.0) gainfloor=-60.0;
      floor_db=gaindb_max+gainfloor;
   } else if (floor_db==DBL_MAX) {
      floor_db=rawmin;
      if (!isfinite(floor_db) || gaindb_max-floor_db>60.0) floor_db=gaindb_max-60.0;
   }

   gaindb_min=floor_db;
   gaindb_colormax=gaindb_max;
   gaindb_colormin=gaindb_min+10.0;
   if (gaindb_colormin>gaindb_colormax-1e-6) gaindb_colormin=gaindb_colormax-1.0;
}

void draw_gain_theta(int i,Radpattern *rp)
{
   int j;
   double c0[2],c1[2];
   double a0,a1;

   proj(&rp->gpo[0][i],c1);
   a1=rp->gain[0][i].axial;
   for (j=1;j<rp->numphi;j++) {
      c0[0]=c1[0]; c0[1]=c1[1];
      proj(&rp->gpo[j][i],c1);
      if (polarization==POLcolour) {
         a0=a1;
         a1=rp->gain[j][i].axial;
         setpolcolour((a0+a1)/2);
      } else setgaincolour((displayed_gain_db(&rp->gain[j-1][i])+displayed_gain_db(&rp->gain[j][i]))/2);
      DrawLine(c0[0], c0[1], c1[0], c1[1]);
   }
   c0[0]=c1[0]; c0[1]=c1[1];
   proj(&rp->gpo[0][i],c1);
   if (polarization==POLcolour) {
      a0=a1;
      a1=rp->gain[0][i].axial;
      setpolcolour((a0+a1)/2);
   } else setgaincolour((displayed_gain_db(&rp->gain[j-1][i])+displayed_gain_db(&rp->gain[0][i]))/2);
   DrawLine(c0[0], c0[1], c1[0], c1[1]);
}

void draw_gain_phi(int j,Radpattern *rp)
{
   int i;
   double c0[2],c1[2];
   double a0,a1;

   proj(&rp->gpo[j][0],c1);
   a1=rp->gain[j][0].axial;
   for (i=1;i<rp->numtheta;i++) {
      c0[0]=c1[0]; c0[1]=c1[1];
      proj(&rp->gpo[j][i],c1);
      if (polarization==POLcolour) {
         a0=a1;
         a1=rp->gain[j][i].axial;
         setpolcolour((a0+a1)/2);
      } else setgaincolour((displayed_gain_db(&rp->gain[j][i-1])+displayed_gain_db(&rp->gain[j][i]))/2);
      DrawLine(c0[0], c0[1], c1[0], c1[1]);
   }
}


#define R90 (M_PI/2)
#define R180 M_PI
#define R270 (1.5*M_PI)
#define R360 (2*M_PI)

#include <sys/timeb.h>


typedef struct {
   Point2D poly[4];
   int npts;
   double depth;
   double color_db;
} GainPatch;

static int cmp_gainpatch_depth(const void *a,const void *b)
{
   const GainPatch *pa=(const GainPatch*)a;
   const GainPatch *pb=(const GainPatch*)b;
   if (pa->depth<pb->depth) return -1;
   if (pa->depth>pb->depth) return 1;
   return 0;
}

static void add_gain_patch(GainPatch *patches,int *npatches, Point *pts3d, int npts, double color_db)
{
   int k;
   GainPatch *gp=patches+(*npatches)++;
   gp->npts=npts;
   gp->depth=0.0;
   gp->color_db=color_db;
   for (k=0;k<npts;k++) {
      proj(&pts3d[k], &gp->poly[k].x);
      gp->depth+=point_depth(&pts3d[k]);
   }
   gp->depth/=npts;
}

static void draw_farfield_filled(Radpattern *rp)
{
   int i,j,npatches,maxpatches;
   double phi_span,avg_dphi=0.0;
   int close_phi=0;
   GainPatch *patches;

   if (!rp || rp->numtheta<2 || rp->numphi<1) return;

   maxpatches = rp->numphi * (rp->numtheta+2);
   patches = mymalloc(maxpatches*sizeof(GainPatch));
   npatches = 0;

   if (rp->numphi>1) {
      for (j=1;j<rp->numphi;j++) avg_dphi += fabs(rp->gphi[j]-rp->gphi[j-1]);
      avg_dphi /= (rp->numphi-1);
      phi_span = fabs(rp->gphi[rp->numphi-1]-rp->gphi[0]);
      if (avg_dphi>1e-9 && phi_span >= (2*M_PI - 1.5*avg_dphi)) close_phi=1;
   }

   for (j=0;j<rp->numphi-1 + close_phi;j++) {
      int j0=j;
      int j1=(j+1)%rp->numphi;

      if (rp->numtheta>=2 && fabs(rp->gtheta[0]) < 1e-6) {
         Point tri[3];
         tri[0]=rp->gpo[j0][0]; tri[1]=rp->gpo[j0][1]; tri[2]=rp->gpo[j1][1];
         add_gain_patch(patches,&npatches,tri,3,(displayed_gain_db(&rp->gain[j0][0])+displayed_gain_db(&rp->gain[j0][1])+displayed_gain_db(&rp->gain[j1][1]))/3.0);
      }

      for (i=1;i<rp->numtheta-1;i++) {
         Point quad[4];
         quad[0]=rp->gpo[j0][i];
         quad[1]=rp->gpo[j0][i+1];
         quad[2]=rp->gpo[j1][i+1];
         quad[3]=rp->gpo[j1][i];
         add_gain_patch(patches,&npatches,quad,4,
            (displayed_gain_db(&rp->gain[j0][i])+displayed_gain_db(&rp->gain[j0][i+1])+displayed_gain_db(&rp->gain[j1][i+1])+displayed_gain_db(&rp->gain[j1][i]))/4.0);
      }

      if (rp->numtheta>=2 && fabs(rp->gtheta[rp->numtheta-1]-M_PI) < 1e-6) {
         Point tri[3];
         int it=rp->numtheta-1;
         tri[0]=rp->gpo[j0][it-1]; tri[1]=rp->gpo[j0][it]; tri[2]=rp->gpo[j1][it-1];
         add_gain_patch(patches,&npatches,tri,3,(displayed_gain_db(&rp->gain[j0][it-1])+displayed_gain_db(&rp->gain[j0][it])+displayed_gain_db(&rp->gain[j1][it-1]))/3.0);
      }
   }

   qsort(patches,npatches,sizeof(GainPatch),cmp_gainpatch_depth);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   for (i=0;i<npatches;i++) {
      setgaincolour(patches[i].color_db);
      FillPolygon(patches[i].poly, patches[i].npts);
   }
   free(patches);
}


void draw_gain(int ie,Radpattern *rp)
{
   int i,j;
   int gainplot2=gainplot;

   update_gain_range(rp);
   SetForeground(&c_gain);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   if (gainplot==GPopaque && !quick) {
      while (rp) {
         draw_farfield_filled(rp);
         rp=rp->next;
      }
      return;
   }

   while (rp) {
      if (gainplot2==GPframe && !quick) {

         for (i=0;i<rp->numtheta;i++) draw_gain_theta(i,rp);
         if (Pending() && ie) return;
         for (j=0;j<rp->numphi;j++) draw_gain_phi(j,rp);

      } else {

         if (!scaleplot || theta!=90)      /* suppress if scaleplotting and XY-plane is perpendicular to screen */
            for (i=0;i<rp->numtheta;i++)
               if (fabs(rp->gtheta[i]-R90)<0.001)     /* points in XY-plane? */
                  draw_gain_theta(i,rp);

         for (j=0;j<rp->numphi;j++)
            if ((
                  ( (fabs((rp->gphi[j]+R90)-R90)<0.001 || fabs((rp->gphi[j])-R180)<0.001)  /* points in XZ-plane? */
                     && (!scaleplot || (phi!=0 && theta!=0)) )  /* suppress if that plane is perpendicular to screen and we're plotting the scale */
               ) || (
                  ( fabs((rp->gphi[j])-R90)<0.001 || fabs((rp->gphi[j])-R270)<0.001)       /* points in YZ-plane? */
                     && (!scaleplot || (phi!=90 && theta!=0) )  /* suppress if that plane is perpendicular to screen and we're plotting the scale */
               ))
               draw_gain_phi(j,rp);

      }
      rp=rp->next;
   }
}


void draw_gainscale(int ie)
{
   double a;
   Point po;
   double c0[2],c1[2],orig[2];
#define Npt 90
#define da R360/Npt
   static double si[Npt],co[Npt];
   static int firsttime=1;
   static double radii[numGS][6]=     /* this array determines the radius of all gain scale circles; note: if you change this, also update the labels in GSnumbers[][] and in labels, here below */
           {
             {    1,     0.794328,    0.501187,    0.251189,    0.1,       0   },   /* lin.power:    0, -1, -3, -6, -10 dB */
             {    1,     0.891251,    0.707946,    0.501187,    0.316228,  0   },   /* lin.voltage:  0, -1, -3, -6, -10 dB */
             {    1,     0.839624,    0.558406,    0.311817,    0.174121,  0   },   /* arrl:         0, -3, -10, -20, -30 dB */
             {    1,     0.75,        0.5,         0.25,        0   }               /* log:          0, -10, -20, -30 dB */
           } ;
   static char labels[numGS][6][4]=
           {
             { "0dB", "-1", "-3", "-6", "-10" },
             { "0dB", "-1", "-3", "-6", "-10" },
             { "0dB", "-3", "-10", "-20", "-30" },
             { "0dB", "-10", "-20", "-30" }
           } ;
   int i,j;
   double r;
   double *rp;

   if (!scaleplot) return;

   SetForeground(&c_scale);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   if (firsttime) {
      for (i=Npt-1, a=0; i>=0; i--, a+=da) {
         si[i]=sin(a);
         co[i]=cos(a);
      }
      firsttime=0;
   }

   if (phi!=90 && theta!=0) {
      /* draw radial lines (yz plane, 10 degrees spacing) */
      po.x=0; po.y=0; po.z=0;
      proj(&po,orig);
      for (i=0;i<360;i=i+10) {
         po.x=0;
         po.y=extr*cos(i*M_PI/180);
         po.z=extr*sin(i*M_PI/180);
         proj(&po,c1);
         DrawLine(orig[0],orig[1],c1[0],c1[1]);
      }
      /* draw circles */
      rp=radii[gainscale];
      j=0;
      while ((r=*rp++*extr)) {
         po.x=0; po.y=r; po.z=0;
         proj(&po,c0);
         for (i=0;i<Npt;i++) {
            po.y=r*co[i];
            po.z=r*si[i];
            proj(&po,c1);
            DrawLine(c0[0], c0[1], c1[0], c1[1]);
            c0[0]=c1[0]; c0[1]=c1[1];
         }
         po.y=0; po.z=r; proj(&po,c1);
         DrawStringLL(c1[0],c1[1],labels[gainscale][j++]);
      }
      if (Pending() && ie) return;
   }

   if (theta!=90) {
      /* draw radial lines (xy plane, 10 degrees spacing) */
      po.x=0; po.y=0; po.z=0;
      proj(&po,orig);
      for (i=0;i<360;i=i+10) {
         po.z=0;
         po.x=extr*cos(i*M_PI/180);
         po.y=extr*sin(i*M_PI/180);
         proj(&po,c1);
         DrawLine(orig[0],orig[1],c1[0],c1[1]);
      }
      /* draw circles */
      rp=radii[gainscale];
      j=0;
      while ((r=*rp++*extr)) {
         po.x=r; po.y=0; po.z=0;
         proj(&po,c0);
         for (i=0;i<Npt;i++) {
            po.x=r*co[i];
            po.y=r*si[i];
            proj(&po,c1);
            DrawLine(c0[0], c0[1], c1[0], c1[1]);
            c0[0]=c1[0]; c0[1]=c1[1];
         }
         po.x=-r; po.y=0; proj(&po,c1);
         DrawStringLL(c1[0],c1[1],labels[gainscale][j++]);
      }
      if (Pending() && ie) return;
   }
   
   if (phi!=0 && theta!=0) {
      /* draw radial lines (xz plane, 10 degrees spacing) */
      po.x=0; po.y=0; po.z=0;
      proj(&po,orig);
      for (i=0;i<360;i=i+10) {
         po.y=0;
         po.x=extr*cos(i*M_PI/180);
         po.z=extr*sin(i*M_PI/180);
         proj(&po,c1);
         DrawLine(orig[0],orig[1],c1[0],c1[1]);
      }
      /* draw circles */
      rp=radii[gainscale];
      j=0;
      while ((r=*rp++*extr)) {
         po.x=r; po.y=0; po.z=0;
         proj(&po,c0);
         for (i=0;i<Npt;i++) {
            po.x=r*co[i];
            po.z=r*si[i];
            proj(&po,c1);
            DrawLine(c0[0], c0[1], c1[0], c1[1]);
            c0[0]=c1[0]; c0[1]=c1[1];
         }
         po.x=0; po.z=r; proj(&po,c1);
         DrawStringLL(c1[0],c1[1],labels[gainscale][j++]);
      }
   }
}


/* ------------------------- draw complete picture ------------------------------------------------------------------------- */


static int nearest_phi_index(Radpattern *rp,double deg)
{
   int j,best=0;
   double want=deg*M_PI/180.0;
   double bestd=1e99;
   for (j=0;j<rp->numphi;j++) {
      double d=fabs(fmod(want-rp->gphi[j]+M_PI,2*M_PI)-M_PI);
      if (d<bestd) { bestd=d; best=j; }
   }
   return best;
}

static int nearest_theta_index(Radpattern *rp,double deg)
{
   int i,best=0;
   double want=deg*M_PI/180.0;
   double bestd=1e99;
   for (i=0;i<rp->numtheta;i++) {
      double d=fabs(want-rp->gtheta[i]);
      if (d<bestd) { bestd=d; best=i; }
   }
   return best;
}

static double polar_scale_value(double rel_db)
{
   double r;

   switch (gainscale) {
      case GSlinpower:
         return pow(10.0, rel_db/10.0);
      case GSlinvolt:
         return pow(10.0, rel_db/20.0);
      case GSarrl:
         return exp(0.116534*rel_db/2.0);
      case GSlog:
         r=rel_db;
         if (r<-40.0) return 0.0;
         return r/40.0 + 1.0;
   }
   return pow(10.0, rel_db/20.0);
}

static double polar_radius_from_db_scaled(double db,double dbmin,double dbmax)
{
   double v,vmin;

   if (!isfinite(db)) return 0.0;
   if (dbmax<=dbmin+1e-9) return 1.0;
   if (db<dbmin) db=dbmin;
   if (db>dbmax) db=dbmax;

   v=polar_scale_value(db-dbmax);
   vmin=polar_scale_value(dbmin-dbmax);
   if (v< vmin) v=vmin;
   if (1.0<=vmin+1e-12) return 1.0;
   return (v-vmin)/(1.0-vmin);
}


static void draw_polar_radial_ticks(double cx,double cy,double R,double dbmin,double dbmax,double dbstep)
{
   int ai,k,m;
   static const double axes_deg[4]={0.0,90.0,180.0,270.0};

   SetForeground(&c_axis);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   for (ai=0; ai<4; ai++) {
      double a=axes_deg[ai]*M_PI/180.0;
      double dx=sin(a), dy=-cos(a);
      double px=cos(a), py=sin(a);

      for (k=0; k<=1000; k++) {
         double dbv = dbmax - k*(dbstep/5.0);
         double rr,len,x,y;
         int is_major;

         if (dbv < dbmin-1.0e-9) break;
         rr = R*polar_radius_from_db_scaled(dbv,dbmin,dbmax);
         if (rr<1.0 || rr>R+1.0) continue;

         is_major = (k%5)==0;
         len = is_major ? 12.0 : 7.0;
         /* keep the center clean */
         if (rr<18.0) continue;

         x = cx + rr*dx;
         y = cy + rr*dy;
         DrawLine(x-len*px*0.5, y-len*py*0.5, x+len*px*0.5, y+len*py*0.5);
      }
   }

   /* Small ticks on the outer circle at 5 degree spacing, slightly longer at 15 degrees. */
   for (m=0; m<360; m+=5) {
      double a=m*M_PI/180.0;
      double dx=sin(a), dy=-cos(a);
      double len=(m%15)==0 ? 10.0 : 5.0;
      DrawLine(cx+(R-len)*dx, cy+(R-len)*dy, cx+R*dx, cy+R*dy);
   }
}


static double unwrap_deg_near(double a,double ref)
{
   while (a-ref>180.0) a-=360.0;
   while (a-ref<-180.0) a+=360.0;
   return a;
}

static double interp_crossing_deg(double a0,double d0,double a1,double d1,double thr)
{
   double den=d1-d0;
   double t;
   if (fabs(den)<1e-12) return 0.5*(a0+a1);
   t=(thr-d0)/den;
   if (t<0.0) t=0.0;
   if (t>1.0) t=1.0;
   return a0+t*(a1-a0);
}


static double norm360_deg(double a)
{
   while (a<0.0) a+=360.0;
   while (a>=360.0) a-=360.0;
   return a;
}

static Point2D polar_point_for_plot(double cx,double cy,double r,double adeg)
{
   double a=adeg*M_PI/180.0;
   Point2D p;
   if (gainplot==GPpolarPhi) {
      p.x=cx+r*cos(a);
      p.y=cy-r*sin(a);
   } else {
      p.x=cx+r*sin(a);
      p.y=cy-r*cos(a);
   }
   return p;
}

static GdkColor c_polar_bw_line, c_polar_bw_text;
static int c_polar_bw_init=0;

static void polar_bw_init_colors(void)
{
   if (!c_polar_bw_init) {
      getcolor((char*)"#5a0010", &c_polar_bw_line);  /* dark burgundy */
      getcolor((char*)"#0030cc", &c_polar_bw_text);  /* blue label text */
      c_polar_bw_init=1;
   }
}

static void polar_bw_set_line_color(void)
{
   polar_bw_init_colors();
   SetForeground(&c_polar_bw_line);
}

static void polar_bw_set_text_color(void)
{
   polar_bw_init_colors();
   SetForeground(&c_polar_bw_text);
}

static int append_profile_point(double *ang,double *db,int n,int maxn,double a,double v)
{
   if (n>=maxn) return n;
   if (n>0 && fabs(a-ang[n-1])<1e-9) {
      db[n-1]=v;
      return n;
   }
   ang[n]=a;
   db[n]=v;
   return n+1;
}

static int build_current_polar_profile(Radpattern *rp,double *ang,double *db,int maxn,int *periodic)
{
   int i;
   int n=0;

   *periodic=0;
   if (!rp || maxn<=0) return 0;

   if (gainplot==GPpolarPhi) {
      double want_theta=polar_theta_cut;
      double phi_display_offset=0.0;
      int ith;
      if (rp->numtheta>0) {
         double thmin=rp->gtheta[0], thmax=rp->gtheta[0];
         int it;
         for (it=1; it<rp->numtheta; it++) {
            if (rp->gtheta[it]<thmin) thmin=rp->gtheta[it];
            if (rp->gtheta[it]>thmax) thmax=rp->gtheta[it];
         }
         if (thmax<=1e-6 && want_theta>=0.0) {
            want_theta=-want_theta;
            phi_display_offset=M_PI;
         }
      }
      ith=nearest_theta_index(rp,want_theta);
      *periodic=1;
      for (i=0;i<rp->numphi && n<maxn;i++) {
         double a=norm360_deg((rp->gphi[i]+phi_display_offset)*180.0/M_PI);
         double v=displayed_gain_db(&rp->gain[i][ith]);
         if (i>0 && a<ang[n-1]) a+=360.0;
         n=append_profile_point(ang,db,n,maxn,a,v);
      }
      return n;
   }

   if (gainplot==GPpolarTheta) {
      int j=nearest_phi_index(rp,polar_phi_cut);
      int jopp=nearest_phi_index(rp,polar_phi_cut+180.0);
      double thmin=rp->gtheta[0], thmax=rp->gtheta[rp->numtheta-1];
      int has_full_theta=(thmin<=1e-6 && thmax>=M_PI-1e-6);
      int has_opposite_phi=(rp->numphi>1);
      *periodic=0;

      if (has_full_theta && has_opposite_phi) {
         /* This is a full 0..180 theta RP grid.  The stitched vertical-plane
            display is a closed 0..360 profile: phi=cut covers 0..180 and
            phi=cut+180 covers 180..360.  Treat it as periodic for 3 dB
            beamwidth detection so lobes centered on the +Z/-Z pole (theta=0
            or theta=180) are not discarded as edge intervals. */
         *periodic=1;
         for (i=0;i<rp->numtheta && n<maxn;i++)
            n=append_profile_point(ang,db,n,maxn,rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[j][i]));
         for (i=rp->numtheta-1;i>=0 && n<maxn;i--) {
            double a=360.0-rp->gtheta[i]*180.0/M_PI;
            if (a>=360.0-1e-9) a=360.0;
            n=append_profile_point(ang,db,n,maxn,a,displayed_gain_db(&rp->gain[jopp][i]));
         }
      } else if (thmax<=1e-6 && thmin < -1e-6) {
         int jr=has_opposite_phi ? jopp : j;
         int jl=j;
         for (i=0;i<rp->numtheta && n<maxn;i++)
            n=append_profile_point(ang,db,n,maxn,rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[jl][i]));
         for (i=rp->numtheta-1;i>=0 && n<maxn;i--)
            n=append_profile_point(ang,db,n,maxn,-rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[jr][i]));
      } else if (thmin>=-1e-6 && thmax > 1e-6) {
         int jr=j;
         int jl=has_opposite_phi ? jopp : j;
         for (i=rp->numtheta-1;i>=0 && n<maxn;i--)
            n=append_profile_point(ang,db,n,maxn,-rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[jl][i]));
         for (i=0;i<rp->numtheta && n<maxn;i++)
            n=append_profile_point(ang,db,n,maxn,rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[jr][i]));
      } else {
         for (i=0;i<rp->numtheta && n<maxn;i++)
            n=append_profile_point(ang,db,n,maxn,rp->gtheta[i]*180.0/M_PI,displayed_gain_db(&rp->gain[j][i]));
      }
      return n;
   }

   return 0;
}

static void draw_arc_for_plot(double cx,double cy,double r,double a0,double a1)
{
   int steps,k;
   Point2D prev,cur;
   double span=a1-a0;
   if (span<0.0) span=-span;
   steps=(int)(span/3.0)+4;
   if (steps<4) steps=4;
   if (steps>180) steps=180;
   prev=polar_point_for_plot(cx,cy,r,a0);
   for (k=1;k<=steps;k++) {
      double a=a0+(a1-a0)*(double)k/(double)steps;
      cur=polar_point_for_plot(cx,cy,r,a);
      DrawLine(prev.x,prev.y,cur.x,cur.y);
      prev=cur;
   }
}

static void draw_one_3db_beamwidth_marker(double cx,double cy,double R,double left,double right,int idx)
{
   double bw,amid,arc_r,label_r;
   Point2D p1,p2,pl;
   char label[64];

   while (right<left) right+=360.0;
   bw=right-left;
   if (!isfinite(bw) || bw<=0.0 || bw>=359.9) return;

   p1=polar_point_for_plot(cx,cy,R*1.03,left);
   p2=polar_point_for_plot(cx,cy,R*1.03,right);

   polar_bw_set_line_color();
   SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(cx,cy,p1.x,p1.y);
   DrawLine(cx,cy,p2.x,p2.y);

   arc_r=R*0.28;
   draw_arc_for_plot(cx,cy,arc_r,left,right);

   amid=0.5*(left+right);
   label_r=arc_r+42.0+12.0*(double)(idx%2);
   pl=polar_point_for_plot(cx,cy,label_r,amid);
   if (gainplot==GPpolarPhi) snprintf(label,sizeof(label),"dPhi=%.1f",bw);
   else snprintf(label,sizeof(label),"dTheta=%.1f",bw);

   polar_bw_set_text_color();
   DrawString(pl.x,pl.y,label,0.5,0.5);
}

static int draw_nonperiodic_3db_intervals(double *ang,double *db,int n,double maxdb,double thr,double cx,double cy,double R)
{
   int i,drawn=0;

   i=0;
   while (i<n) {
      int start,end;
      double localmax,left,right;

      while (i<n && (!isfinite(db[i]) || db[i]<thr)) i++;
      if (i>=n) break;
      start=i;
      localmax=db[i];
      while (i<n && isfinite(db[i]) && db[i]>=thr) {
         if (db[i]>localmax) localmax=db[i];
         i++;
      }
      end=i-1;

      if (localmax < maxdb-0.05) continue;
      if (start<=0 || end>=n-1) continue;

      left=interp_crossing_deg(ang[start-1],db[start-1],ang[start],db[start],thr);
      right=interp_crossing_deg(ang[end],db[end],ang[end+1],db[end+1],thr);
      draw_one_3db_beamwidth_marker(cx,cy,R,left,right,drawn);
      drawn++;
   }
   return drawn;
}

static int draw_periodic_3db_intervals(double *ang,double *db,int n,double maxdb,double thr,double cx,double cy,double R)
{
   int i,above_count=0,drawn=0;

   for (i=0;i<n;i++) if (isfinite(db[i]) && db[i]>=thr) above_count++;
   if (above_count<=0 || above_count>=n) return 0;

   for (i=0;i<n;i++) {
      int prev_i=(i-1+n)%n;
      int idx,end_i,next_i,steps;
      double localmax,left,right,start_ref,a0,a1;

      if (!isfinite(db[i]) || db[i]<thr) continue;
      if (isfinite(db[prev_i]) && db[prev_i]>=thr) continue;

      start_ref=ang[i];
      idx=i;
      steps=0;
      localmax=db[i];
      while (steps<n && isfinite(db[idx]) && db[idx]>=thr) {
         if (db[idx]>localmax) localmax=db[idx];
         idx=(idx+1)%n;
         steps++;
      }
      end_i=(idx-1+n)%n;
      next_i=idx;

      if (localmax < maxdb-0.05) continue;

      a0=unwrap_deg_near(ang[prev_i],start_ref);
      a1=unwrap_deg_near(ang[i],start_ref);
      if (a1<a0) a1+=360.0;
      left=interp_crossing_deg(a0,db[prev_i],a1,db[i],thr);

      a0=unwrap_deg_near(ang[end_i],start_ref);
      a1=unwrap_deg_near(ang[next_i],start_ref);
      if (a1<a0) a1+=360.0;
      right=interp_crossing_deg(a0,db[end_i],a1,db[next_i],thr);

      draw_one_3db_beamwidth_marker(cx,cy,R,left,right,drawn);
      drawn++;
   }
   return drawn;
}

static void draw_3db_beamwidth_overlay(Radpattern *rp,double cx,double cy,double R)
{
   int n,periodic=0,i;
   int maxn;
   double *ang,*db;
   double maxdb=-DBL_MAX,mindb=DBL_MAX,thr;
   int any=0;

   if (!polar_show_3db_beamwidth) return;
   if (!rp || rp->numtheta<1 || rp->numphi<1) return;

   maxn=2*(rp->numtheta+rp->numphi)+8;
   if (maxn<16) maxn=16;
   ang=(double *)malloc(maxn*sizeof(double));
   db=(double *)malloc(maxn*sizeof(double));
   if (!ang || !db) { if (ang) free(ang); if (db) free(db); return; }

   n=build_current_polar_profile(rp,ang,db,maxn,&periodic);
   if (periodic && n>1 && fabs((ang[n-1]-ang[0])-360.0)<1e-6) n--;
   if (n<3) { free(ang); free(db); return; }

   for (i=0;i<n;i++) {
      if (!isfinite(db[i])) continue;
      if (db[i]>maxdb) maxdb=db[i];
      if (db[i]<mindb) mindb=db[i];
   }
   if (!isfinite(maxdb) || !isfinite(mindb) || maxdb<=-DBL_MAX/4) { free(ang); free(db); return; }
   /* Beamwidth is a relative quantity: it is defined at 3 dB below the
      peak of the active cut.  Do not reject low absolute-gain cuts here.
      That old guard breaks RealGAIN mode, where mismatch loss shifts the
      whole pattern down without changing the beam shape.  Only reject truly
      flat cuts whose total variation is less than 3 dB (for example a nearly
      circular phi cut around a Z-directed horn near boresight). */
   if ((maxdb-mindb) < 3.0-1e-9) {
      polar_bw_set_text_color();
      DrawString(cx,cy,"3dB Beamwidth doesn't exist",0.5,0.5);
      SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
      free(ang);
      free(db);
      return;
   }

   thr=maxdb-3.0;

   if (periodic) any=draw_periodic_3db_intervals(ang,db,n,maxdb,thr,cx,cy,R);
   else any=draw_nonperiodic_3db_intervals(ang,db,n,maxdb,thr,cx,cy,R);

   if (!any) {
      polar_bw_set_text_color();
      DrawString(cx,cy,"3dB Beamwidth doesn't exist",0.5,0.5);
   }
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   free(ang);
   free(db);
}

void draw_gainpolar(int ie,Radpattern *rp)
{
   int i;
   double cx,cy,R;
   Point2D prev={0,0};
   int have_prev=0;
   char s[128];
   double dbmax,dbmin,dbstep;
   int nrings,k;

   if (!rp) return;
   update_gain_range(rp);

   dbmax = ceil(gaindb_max/5.0)*5.0;
   dbstep = (gaindb_max-gaindb_min>30.0) ? 10.0 : 5.0;
   dbmin = floor(gaindb_min/dbstep)*dbstep;
   if (dbmin > dbmax-5.0*dbstep) dbmin = dbmax-5.0*dbstep;
   nrings = (int)((dbmax-dbmin)/dbstep + 0.5);
   if (nrings<4) nrings=4;

   cx=0.5*winsizex;
   cy=0.5*(winsizey-fontheight*2.5);
   R=0.46*((winsizex<winsizey-fontheight*2)?winsizex:(winsizey-fontheight*2));
   if (R<10) R=10;

   SetForeground(&c_scale);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   /* radial lines */
   for (k=0;k<360;k+=5) {
      double a=k*M_PI/180.0;
      Point2D p1={cx,cy};
      Point2D p2={cx+R*sin(a), cy-R*cos(a)};
      DrawLine(p1.x,p1.y,p2.x,p2.y);
   }

   /* circular grid; ring positions follow the currently selected gain scale */
   for (k=1;k<=nrings;k++) {
      int m;
      double dbv=dbmin + k*dbstep;
      double rr=R*polar_radius_from_db_scaled(dbv,dbmin,dbmax);
      Point2D p0={cx,cy-rr};
      for (m=1;m<=360;m++) {
         double a=m*M_PI/180.0;
         Point2D p1={cx+rr*sin(a), cy-rr*cos(a)};
         DrawLine(p0.x,p0.y,p1.x,p1.y);
         p0=p1;
      }
   }

   /* main axes */
   SetForeground(&c_axis);
   DrawLine(cx,cy-R,cx,cy+R);
   DrawLine(cx-R,cy,cx+R,cy);
   draw_polar_radial_ticks(cx,cy,R,dbmin,dbmax,dbstep);

   /* radial-value labels along top-left side */
   for (k=0;k<=nrings;k++) {
      double dbv=dbmax - k*dbstep;
      double rr=R*polar_radius_from_db_scaled(dbv,dbmin,dbmax);
      if (polarization_is_field_component()) {
         double vv=pow(10.0, dbv/20.0);
         if (vv>=1.0) sprintf(s,"%.2g",vv);
         else if (vv>=0.1) sprintf(s,"%.3g",vv);
         else if (vv>=0.01) sprintf(s,"%.2e",vv);
         else sprintf(s,"%.1e",vv);
      } else {
         sprintf(s,"%.0f",dbv);
      }
      DrawStringUL(cx-10,cy-rr,s);
   }

   /* angle labels.
      Gain vs Phi uses the NEC azimuth convention: phi=0 on +X (right),
      increasing counter-clockwise through +Y.  Gain vs Theta keeps the
      existing vertical-plane polar convention used by the theta cut. */
   if (gainplot==GPpolarPhi) {
      for (k=0;k<360;k+=15) {
         double a=k*M_PI/180.0;
         char albl[16];
         Point2D p={cx+(R+14)*cos(a), cy-(R+14)*sin(a)};
         sprintf(albl,"%d",k);
         DrawString(p.x,p.y,albl,0.5,0.5);
      }
   } else {
      for (k=-180;k<=180;k+=15) {
         double a=(k>=0? k : 360+k)*M_PI/180.0;
         char albl[16];
         Point2D p={cx+(R+14)*sin(a), cy-(R+14)*cos(a)};
         if (k==180) strcpy(albl,"-180");
         else sprintf(albl,"%d",k);
         DrawString(p.x,p.y,albl,0.5,0.5);
      }
   }

   if (gainplot==GPpolarTheta) {
      int j=nearest_phi_index(rp,polar_phi_cut);
      int jopp=nearest_phi_index(rp,polar_phi_cut+180.0);
      double thmin=rp->gtheta[0], thmax=rp->gtheta[rp->numtheta-1];
      int has_full_theta = (thmin <= 1e-6 && thmax >= M_PI-1e-6);
      int has_opposite_phi = (rp->numphi > 1);
      sprintf(s,"Far Field 2D Polar: Gain vs Theta   phi = %.0f deg", polar_phi_cut);
      DrawString(winsizex/2,18,s,0.5,0.0);
      DrawString(winsizex-8,18,"Vertical plane",1.0,0.0);

      /* A NEC RP block with theta=0..180 and phi=0..360 contains the complete
         vertical plane as two half-planes: phi=cut is the +side of the plane,
         and phi=cut+180 is the opposite side.  Do not mirror phi=cut; that
         incorrectly makes front/back patterns symmetric (e.g. LP12). */
      if (has_full_theta && has_opposite_phi) {
         double prevdb=0.0;
         have_prev=0;
         for (i=0;i<rp->numtheta;i++) {
            double a=rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[j][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((prevdb+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            prevdb=curdb;
            have_prev=1;
         }
         for (i=rp->numtheta-1;i>=0;i--) {
            double a=-rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[jopp][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((prevdb+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            prevdb=curdb;
            have_prev=1;
         }
      } else if (thmax<=1e-6 && thmin < -1e-6) {
         /* Some NEC/4nec2-style RP blocks use negative theta/elevation
            (-90..0) for the upper vertical plane.  A negative-theta sample at
            phi=cut+180 represents the +side of the requested physical plane,
            while phi=cut represents the opposite side.  Use both azimuths; do
            not mirror a single phi, otherwise Y-directed antennas appear in
            the wrong half-plane. */
         int jr = has_opposite_phi ? jopp : j;
         int jl = j;
         have_prev=0;
         for (i=0;i<rp->numtheta;i++) {
            double a=rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[jl][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((displayed_gain_db(&rp->gain[jl][i-1])+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            have_prev=1;
         }
         have_prev=0;
         for (i=rp->numtheta-1;i>=0;i--) {
            double a=-rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[jr][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((displayed_gain_db(&rp->gain[jr][i<rp->numtheta-1?i+1:i])+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            have_prev=1;
         }
      } else if (thmin>=-1e-6 && thmax > 1e-6) {
         /* Only 0..+90 is available.  For positive theta, phi=cut is the
            +side of the plane and phi=cut+180 is the opposite side. */
         int jr = j;
         int jl = has_opposite_phi ? jopp : j;
         have_prev=0;
         for (i=rp->numtheta-1;i>=0;i--) {
            double a=-rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[jl][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((displayed_gain_db(&rp->gain[jl][i<rp->numtheta-1?i+1:i])+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            have_prev=1;
         }
         have_prev=0;
         for (i=0;i<rp->numtheta;i++) {
            double a=rp->gtheta[i];
            double curdb=displayed_gain_db(&rp->gain[jr][i]);
            double rr=R*polar_radius_from_db_scaled(curdb,dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((displayed_gain_db(&rp->gain[jr][i-1])+curdb)/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            have_prev=1;
         }
      } else {
         /* full theta span already available: plot directly */
         have_prev=0;
         for (i=0;i<rp->numtheta;i++) {
            double a=rp->gtheta[i];
            double rr=R*polar_radius_from_db_scaled(displayed_gain_db(&rp->gain[j][i]),dbmin,dbmax);
            Point2D cur={cx+rr*sin(a), cy-rr*cos(a)};
            if (have_prev) {
               if (polarization==POLcolour) SetForeground(&c_gain);
               else setgaincolour((displayed_gain_db(&rp->gain[j][i-1])+displayed_gain_db(&rp->gain[j][i]))/2.0);
               DrawLine(prev.x,prev.y,cur.x,cur.y);
            }
            prev=cur;
            have_prev=1;
         }
      }
      { char qlbl[64]; sprintf(qlbl,"%s [%s]", display_quantity_label(), display_quantity_units()); DrawString(8,18,qlbl,0.0,0.0); }
   } else if (gainplot==GPpolarPhi) {
      int jprev=-1;
      double want_theta=polar_theta_cut;
      double phi_display_offset=0.0;
      if (rp->numtheta>0) {
         double thmin=rp->gtheta[0], thmax=rp->gtheta[0];
         int it;
         for (it=1; it<rp->numtheta; it++) {
            if (rp->gtheta[it]<thmin) thmin=rp->gtheta[it];
            if (rp->gtheta[it]>thmax) thmax=rp->gtheta[it];
         }
         /* NEC/4nec2-style RP blocks may store elevation cuts as negative
            theta values (-90..0).  A stored point (-theta, phi) corresponds to
            the displayed physical direction (+theta, phi+180).  Use the
            negative theta row, but rotate the plotted azimuth by 180 degrees;
            otherwise Y-directed antennas appear at phi=270 instead of phi=90. */
         if (thmax<=1e-6 && want_theta>=0.0) {
            want_theta=-want_theta;
            phi_display_offset=M_PI;
         }
      }
      int ith=nearest_theta_index(rp,want_theta);
      sprintf(s,"Far Field 2D Polar: Gain vs Phi   theta = %.0f deg", polar_theta_cut);
      DrawString(winsizex/2,18,s,0.5,0.0);
      for (i=0;i<rp->numphi;i++) {
         double a=rp->gphi[i]+phi_display_offset;
         double rr=R*polar_radius_from_db_scaled(displayed_gain_db(&rp->gain[i][ith]),dbmin,dbmax);
         Point2D cur={cx+rr*cos(a), cy-rr*sin(a)};
         if (have_prev) {
            if (polarization==POLcolour) SetForeground(&c_gain);
            else setgaincolour((displayed_gain_db(&rp->gain[jprev][ith])+displayed_gain_db(&rp->gain[i][ith]))/2.0);
            DrawLine(prev.x,prev.y,cur.x,cur.y);
         }
         prev=cur;
         have_prev=1;
         jprev=i;
      }
      if (rp->numphi>1) {
         double a0=rp->gphi[0]+phi_display_offset;
         double rr=R*polar_radius_from_db_scaled(displayed_gain_db(&rp->gain[0][ith]),dbmin,dbmax);
         Point2D first={cx+rr*cos(a0), cy-rr*sin(a0)};
         if (polarization==POLcolour) SetForeground(&c_gain);
         else setgaincolour((displayed_gain_db(&rp->gain[rp->numphi-1][ith])+displayed_gain_db(&rp->gain[0][ith]))/2.0);
         DrawLine(prev.x,prev.y,first.x,first.y);
      }
      { char qlbl[64]; sprintf(qlbl,"%s [%s]", display_quantity_label(), display_quantity_units()); DrawString(8,18,qlbl,0.0,0.0); }
   }

   draw_3db_beamwidth_overlay(rp,cx,cy,R);
}

static Radpattern *radpat_pattern_by_index(NECoutput *ne,int idx)
{
   int k=0;
   Radpattern *rp;
   if (!ne || idx<0) return NULL;
   for (rp=ne->rp; rp; rp=rp->next,k++) if (k==idx) return rp;
   return NULL;
}

static double radpat_marker_sample_value(Gain *g)
{
   if (!g) return 0.0;
   if (polarization==POLetheta) return g->etheta;
   if (polarization==POLephi) return g->ephi;
   return displayed_gain_db(g);
}

static int radpat_polar_geometry(Radpattern *rp,double *cx,double *cy,double *R,double *dbmin,double *dbmax)
{
   double dbstep;
   if (!rp) return 0;
   update_gain_range(rp);
   *dbmax = ceil(gaindb_max/5.0)*5.0;
   dbstep = (gaindb_max-gaindb_min>30.0) ? 10.0 : 5.0;
   *dbmin = floor(gaindb_min/dbstep)*dbstep;
   if (*dbmin > *dbmax-5.0*dbstep) *dbmin = *dbmax-5.0*dbstep;
   *cx=0.5*winsizex;
   *cy=0.5*(winsizey-fontheight*2.5);
   *R=0.46*((winsizex<winsizey-fontheight*2)?winsizex:(winsizey-fontheight*2));
   if (*R<10) *R=10;
   return 1;
}

static int radpat_polar_point_for_sample_cached(Radpattern *rp,int jsel,int isel,Point2D *pp,
                                                double cx,double cy,double R,double dbmin,double dbmax)
{
   double want_theta,phi_display_offset,adeg,rr;
   int j,jopp,ith;
   double thmin,thmax;
   int has_full_theta,has_opposite_phi;

   if (!rp || !pp) return 0;
   if (jsel<0 || jsel>=rp->numphi || isel<0 || isel>=rp->numtheta) return 0;

   if (gainplot==GPpolarPhi) {
      want_theta=polar_theta_cut;
      phi_display_offset=0.0;
      if (rp->numtheta>0) {
         int it;
         thmin=thmax=rp->gtheta[0];
         for (it=1; it<rp->numtheta; it++) {
            if (rp->gtheta[it]<thmin) thmin=rp->gtheta[it];
            if (rp->gtheta[it]>thmax) thmax=rp->gtheta[it];
         }
         if (thmax<=1e-6 && want_theta>=0.0) {
            want_theta=-want_theta;
            phi_display_offset=M_PI;
         }
      }
      ith=nearest_theta_index(rp,want_theta);
      if (isel!=ith) return 0;
      adeg=(rp->gphi[jsel]+phi_display_offset)*180.0/M_PI;
      rr=R*polar_radius_from_db_scaled(displayed_gain_db(&rp->gain[jsel][isel]),dbmin,dbmax);
      *pp=polar_point_for_plot(cx,cy,rr,adeg);
      return 1;
   }

   if (gainplot!=GPpolarTheta) return 0;
   j=nearest_phi_index(rp,polar_phi_cut);
   jopp=nearest_phi_index(rp,polar_phi_cut+180.0);
   thmin=rp->gtheta[0]; thmax=rp->gtheta[rp->numtheta-1];
   has_full_theta=(thmin<=1e-6 && thmax>=M_PI-1e-6);
   has_opposite_phi=(rp->numphi>1);

   if (has_full_theta && has_opposite_phi) {
      if (jsel==j) adeg=rp->gtheta[isel]*180.0/M_PI;
      else if (jsel==jopp) adeg=-rp->gtheta[isel]*180.0/M_PI;
      else return 0;
   } else if (thmax<=1e-6 && thmin < -1e-6) {
      int jr=has_opposite_phi ? jopp : j;
      int jl=j;
      if (jsel==jl) adeg=rp->gtheta[isel]*180.0/M_PI;
      else if (jsel==jr) adeg=-rp->gtheta[isel]*180.0/M_PI;
      else return 0;
   } else if (thmin>=-1e-6 && thmax > 1e-6) {
      int jr=j;
      int jl=has_opposite_phi ? jopp : j;
      if (jsel==jl) adeg=-rp->gtheta[isel]*180.0/M_PI;
      else if (jsel==jr) adeg=rp->gtheta[isel]*180.0/M_PI;
      else return 0;
   } else {
      if (jsel!=j) return 0;
      adeg=rp->gtheta[isel]*180.0/M_PI;
   }

   rr=R*polar_radius_from_db_scaled(displayed_gain_db(&rp->gain[jsel][isel]),dbmin,dbmax);
   *pp=polar_point_for_plot(cx,cy,rr,adeg);
   return 1;
}

static int radpat_polar_point_for_sample(Radpattern *rp,int jsel,int isel,Point2D *pp)
{
   double cx,cy,R,dbmin,dbmax;
   if (!rp || !pp) return 0;
   if (!radpat_polar_geometry(rp,&cx,&cy,&R,&dbmin,&dbmax)) return 0;
   return radpat_polar_point_for_sample_cached(rp,jsel,isel,pp,cx,cy,R,dbmin,dbmax);
}

int radpat_marker_select_at_screen(double sx,double sy)
{
   NECoutput *ne;
   Radpattern *rp;
   int best_pat=-1,best_j=-1,best_i=-1;
   double bestd2=1.0e99;
   int pat_idx=0;

   if (rp_index<0 || rp_index>=numneco) return 0;
   if (gainplot!=GPopaque && gainplot!=GPframe && gainplot!=GPpolarTheta && gainplot!=GPpolarPhi) return 0;
   ne=neco+rp_index;
   if (!ne->rp) return 0;

   if (gainplot==GPpolarTheta || gainplot==GPpolarPhi) {
      int j,i;
      double cx,cy,R,dbmin,dbmax;
      rp=ne->rp;
      if (!radpat_polar_geometry(rp,&cx,&cy,&R,&dbmin,&dbmax)) return 0;

      /* Fast path for 2D Polar marker picking.  The old code called
         radpat_polar_point_for_sample() for every sample; that recomputed
         the gain range/plot geometry each time and made large RP grids
         (e.g. 181 x 361) feel frozen after a click.  Compute the polar
         geometry once and test only the displayed cut. */
      if (gainplot==GPpolarPhi) {
         int ith;
         double want_theta=polar_theta_cut;
         double thmin,thmax;
         if (rp->numtheta<=0 || rp->numphi<=0) return 0;
         thmin=thmax=rp->gtheta[0];
         for (i=1; i<rp->numtheta; i++) {
            if (rp->gtheta[i]<thmin) thmin=rp->gtheta[i];
            if (rp->gtheta[i]>thmax) thmax=rp->gtheta[i];
         }
         if (thmax<=1e-6 && want_theta>=0.0) want_theta=-want_theta;
         ith=nearest_theta_index(rp,want_theta);
         for (j=0; j<rp->numphi; j++) {
            Point2D pp;
            double dx,dy,d2;
            if (!radpat_polar_point_for_sample_cached(rp,j,ith,&pp,cx,cy,R,dbmin,dbmax)) continue;
            dx=pp.x-sx; dy=pp.y-sy; d2=dx*dx+dy*dy;
            if (d2<bestd2) { bestd2=d2; best_pat=0; best_j=j; best_i=ith; }
         }
      } else {
         int j1,j2;
         double thmin,thmax;
         int has_full_theta,has_opposite_phi;
         if (rp->numtheta<=0 || rp->numphi<=0) return 0;
         j1=nearest_phi_index(rp,polar_phi_cut);
         j2=nearest_phi_index(rp,polar_phi_cut+180.0);
         thmin=rp->gtheta[0]; thmax=rp->gtheta[rp->numtheta-1];
         has_full_theta=(thmin<=1e-6 && thmax>=M_PI-1e-6);
         has_opposite_phi=(rp->numphi>1);
         for (i=0; i<rp->numtheta; i++) {
            int pass;
            int js[2];
            int njs=1;
            js[0]=j1;
            if (has_opposite_phi && (has_full_theta || (thmax<=1e-6 && thmin < -1e-6) || (thmin>=-1e-6 && thmax > 1e-6)) && j2!=j1) {
               js[1]=j2;
               njs=2;
            }
            for (pass=0; pass<njs; pass++) {
               Point2D pp;
               double dx,dy,d2;
               j=js[pass];
               if (!radpat_polar_point_for_sample_cached(rp,j,i,&pp,cx,cy,R,dbmin,dbmax)) continue;
               dx=pp.x-sx; dy=pp.y-sy; d2=dx*dx+dy*dy;
               if (d2<bestd2) { bestd2=d2; best_pat=0; best_j=j; best_i=i; }
            }
         }
      }
      if (best_pat<0 || bestd2>28.0*28.0) return 0;
      radpat_marker_active=1;
      radpat_marker_rp_index=rp_index;
      radpat_marker_pattern_index=0;
      radpat_marker_phi_index=best_j;
      radpat_marker_theta_index=best_i;
      radpat_marker_plot_mode=gainplot;
      return 1;
   }

   for (rp=ne->rp,pat_idx=0; rp; rp=rp->next,pat_idx++) {
      int j,i;
      for (j=0;j<rp->numphi;j++) for (i=0;i<rp->numtheta;i++) {
         double c[2],dx,dy,d2;
         proj(&rp->gpo[j][i],c);
         dx=c[0]-sx; dy=c[1]-sy; d2=dx*dx+dy*dy;
         if (d2<bestd2) { bestd2=d2; best_pat=pat_idx; best_j=j; best_i=i; }
      }
   }
   if (best_pat<0 || bestd2>28.0*28.0) return 0;
   radpat_marker_active=1;
   radpat_marker_rp_index=rp_index;
   radpat_marker_pattern_index=best_pat;
   radpat_marker_phi_index=best_j;
   radpat_marker_theta_index=best_i;
   radpat_marker_plot_mode=gainplot;
   return 1;
}

static void draw_radpat_marker(void)
{
   NECoutput *ne;
   Radpattern *rp;
   Gain *g;
   Point2D pp;
   double c[2],val,thdeg,phdeg;
   char s[256];
   const char *qlabel,*qunit;

   if (!radpat_marker_active) return;
   if (rp_index<0 || rp_index>=numneco) return;
   if (radpat_marker_rp_index!=rp_index) return;
   if (radpat_marker_plot_mode!=gainplot) return;
   ne=neco+rp_index;
   rp=radpat_pattern_by_index(ne,radpat_marker_pattern_index);
   if (!rp) return;
   if (radpat_marker_phi_index<0 || radpat_marker_phi_index>=rp->numphi ||
       radpat_marker_theta_index<0 || radpat_marker_theta_index>=rp->numtheta) return;
   g=&rp->gain[radpat_marker_phi_index][radpat_marker_theta_index];
   val=radpat_marker_sample_value(g);
   thdeg=rp->gtheta[radpat_marker_theta_index]*180.0/M_PI;
   phdeg=norm360_deg(rp->gphi[radpat_marker_phi_index]*180.0/M_PI);
   qlabel=display_quantity_label();
   qunit=display_quantity_units();

   if (gainplot==GPpolarTheta || gainplot==GPpolarPhi) {
      if (!radpat_polar_point_for_sample(rp,radpat_marker_phi_index,radpat_marker_theta_index,&pp)) return;
      c[0]=pp.x; c[1]=pp.y;
   } else {
      proj(&rp->gpo[radpat_marker_phi_index][radpat_marker_theta_index],c);
   }

   SetForeground(&c_exci);
   SetLineAttributes(2, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   DrawLine(c[0]-8,c[1],c[0]+8,c[1]);
   DrawLine(c[0],c[1]-8,c[0],c[1]+8);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);

   if (gainplot==GPpolarTheta || gainplot==GPpolarPhi)
      snprintf(s,sizeof(s),"RP marker: %s = %.4g %s   theta=%.3g deg  phi=%.3g deg", qlabel,val,qunit,thdeg,phdeg);
   else
      snprintf(s,sizeof(s),"RP marker: %s = %.4g %s   theta=%.3g deg  phi=%.3g deg", qlabel,val,qunit,thdeg,phdeg);
   DrawString(12,winsizey-2*fontheight,s,0,0);
}

void draw_axes()		/* draw the axes */
{
   double c0[2],c1[2],c2[2],c3[2];
   Point pp;

   SetForeground(&c_axis);
   SetLineAttributes(0, GDK_LINE_SOLID, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   pp.x=0; pp.y=0; pp.z=0; proj(&pp,c0);
   pp.x=Axislen*extr; pp.y=0; pp.z=0; proj(&pp,c1);
   pp.x=0; pp.y=Axislen*extr; pp.z=0; proj(&pp,c2);
   pp.x=0; pp.y=0; pp.z=Axislen*extr; proj(&pp,c3);
   DrawLine(c0[0], c0[1], c1[0], c1[1]);
   DrawLine(c0[0], c0[1], c2[0], c2[1]);
   DrawLine(c0[0], c0[1], c3[0], c3[1]);
   if (!quick) {
      if (c1[0]>=c0[0] || !ascending(c0,c1)) DrawStringLL(c1[0]+2,c1[1],"X"); else DrawStringUL(c1[0]+2,c1[1],"X");
      if (c2[0]>=c0[0] || !ascending(c0,c2)) DrawStringLL(c2[0]+2,c2[1],"Y"); else DrawStringUL(c2[0]+2,c2[1],"Y");
      if (c3[0]>=c0[0] || !ascending(c0,c3)) DrawStringLL(c3[0]+2,c3[1],"Z"); else DrawStringUL(c3[0]+2,c3[1],"Z");
   }

   SetLineAttributes(0, GDK_LINE_ON_OFF_DASH, GDK_CAP_ROUND, GDK_JOIN_ROUND);
   pp.x=0; pp.y=0; pp.z=0; proj(&pp,c0);
   pp.x=-Axislen*extr; pp.y=0; pp.z=0; proj(&pp,c1);
   DrawLine(c0[0], c0[1], c1[0], c1[1]);
   pp.x=0; pp.y=-Axislen*extr; pp.z=0; proj(&pp,c1);
   DrawLine(c0[0], c0[1], c1[0], c1[1]);
   pp.x=0; pp.y=0; pp.z=-Axislen*extr; proj(&pp,c1);
   DrawLine(c0[0], c0[1], c1[0], c1[1]);
}



static int structure_status_count_frequencies(void)
{
   FILE *f;
   char line[1024];
   int total=0;

   if (!inputfilename || !*inputfilename) return 0;
   f=fopen(inputfilename,"r");
   if (!f) return 0;
   while (fgets(line,sizeof(line),f)) {
      char card[8];
      int i1=0,nfreq=0;
      double fstart=0.0,fstep=0.0;
      char *p=line;
      while (*p==' ' || *p=='\t') p++;
      if ((p[0]=='F' || p[0]=='f') && (p[1]=='R' || p[1]=='r')) {
         if (sscanf(p,"%7s %d %d %*d %*d %lf %lf",card,&i1,&nfreq,&fstart,&fstep)>=3) {
            if (nfreq<=0) nfreq=1;
            total += nfreq;
         }
      }
   }
   fclose(f);
   return total>0 ? total : 1;
}

static void draw_structure_status_line(void)
{
   char s[160];
   int nf;

   if (structplot==SPnone) return;
   nf=structure_status_count_frequencies();
   if (nf<=0) nf = (numneco>0) ? numneco : 1;
   snprintf(s,sizeof(s),"#Segments=%d   #Patches=%d   #Frequencies=%d",numwires,numsurfaces,nf);
   SetForeground(&c_axis);
   DrawString(12,winsizey,s,0,0);
}

void draw_all(int ie)
{
   char s[512];
   do {
      if (Pending() && ie) return;
      ClearWindow();
      /* v3.06: 2D Polar plots are far-field-only diagrams.
         Do not draw the NEC ground-plane/ground-screen helper there; it used to
         leave a faint geometry/ground rectangle over the polar chart when the
         source deck had a GN/GD ground model. */
      if (gainplot!=GPpolarTheta && gainplot!=GPpolarPhi) {
         draw_ground_plane();
         draw_axes();
      }
      if (Pending() && ie) break;
      if (structplot) {
#ifdef _WIN32
         if (win_large_model_fast_active()) {
            draw_large_model_decimated_preview();
         } else
#endif
         if (structplot==SPcurrents) {
            if (rp_index>=0 && rp_index<numneco && neco[rp_index].cu) {
               draw_currents_noanim(ie,neco[rp_index].cu);
               draw_currentlegend(neco[rp_index].cu);
            }
         } else if (structplot==SPanim) {
            if (rp_index>=0 && rp_index<numneco && neco[rp_index].cu) {
               if (surfacemode==SMwire || surfacemode==SMsolidedges) {
                  draw_antenna(ie);
                  if (Pending() && ie) break;
                  draw_currents_anim_colored(ie,neco[rp_index].cu);
                  draw_currentlegend(neco[rp_index].cu);
               } else {
                  draw_currents_anim(ie,neco[rp_index].cu);
               }
            }
         }
         else draw_antenna(ie);
      }
      if (Pending() && ie) break;
      if (gainplot!=GPnone && rp_index>=0 && rp_index<numneco) {
         if ((gainplot==GPopaque || gainplot==GPframe) && neco[rp_index].rp) {
            draw_gain(ie,neco[rp_index].rp);
            if (gainplot==GPopaque) draw_gainlegend();
            draw_radpat_marker();
         }
         if ((gainplot==GPpolarTheta || gainplot==GPpolarPhi) && neco[rp_index].rp) {
            draw_gainpolar(ie,neco[rp_index].rp);
            draw_radpat_marker();
         }
         if ((gainplot==GPnearfield || gainplot==GPnearfieldSph) && neco[rp_index].nf) draw_nearfield(ie,neco+rp_index);
         if (neco[rp_index].rp) {
            double maxgain,vgain;
            const char *qunit = display_quantity_units();
            const char *qlabel = display_quantity_label();
            if (polarization==POLnone || polarization==POLcolour) {
               maxgain=neco[rp_index].d[neco_maxgain];
               vgain=neco[rp_index].d[neco_vgain];
               if (rp_realized_gain_mode && polarization!=POLcolour) {
                  double loss=rp_realized_mismatch_loss_db();
                  maxgain-=loss;
                  vgain-=loss;
                  snprintf(s,sizeof(s),"f = %g MHz   RealGAIN max = %g dBi   view = %g dBi   Z0=%.4g ML=%.3g dB",
                     neco[rp_index].f, maxgain, vgain, r0, loss);
               } else {
                  snprintf(s,sizeof(s),"f = %g MHz   maxgain = %g dBi   vgain = %g dBi",
                     neco[rp_index].f, maxgain, vgain);
               }
            } else if (polarization_is_field_component()) {
               maxgain=gaindb_max;
               vgain=neco[rp_index].d[neco_vgain2];
               snprintf(s,sizeof(s),"f = %g MHz   max %s = %.4g %s   view %s = %.4g %s",
                  neco[rp_index].f, qlabel, pow(10.0,maxgain/20.0), qunit, qlabel,
                  (vgain>-DBL_MAX/2)?pow(10.0,vgain/20.0):0.0, qunit);
            } else {
               maxgain=neco[rp_index].d[Neco_polgain+Neco_gsize*polarization];
               vgain=neco[rp_index].d[neco_vgain2];
               if (rp_realized_gain_mode) {
                  double loss=rp_realized_mismatch_loss_db();
                  maxgain-=loss;
                  vgain-=loss;
                  snprintf(s,sizeof(s),"f = %g MHz   RealGAIN max = %g dBi   view = %g dBi   Z0=%.4g ML=%.3g dB",
                     neco[rp_index].f, maxgain, vgain, r0, loss);
               } else {
                  snprintf(s,sizeof(s),"f = %g MHz   maxgain = %g dBi   vgain = %g dBi",
                     neco[rp_index].f, maxgain, vgain);
               }
            }
         } else {
            sprintf(s,"f = %g MHz", neco[rp_index].f);

         }
         SetForeground(&c_axis);
         DrawString(winsizex/2,winsizey,s,0.5,0);
      }
      draw_structure_status_line();
   } while(0);
   out->Complete();
}


