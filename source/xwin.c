/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  This module contains all X-windows related stuff; this includes all
 *  event handlers, and thus most of the interaction with the user.
 */


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <float.h>
#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#ifdef _WIN32
 #include <windows.h>
 #include <shellapi.h>
 #include <process.h>
 #include <io.h>
 #include <direct.h>
 #define access _access
 #define F_OK 0
 #define R_OK 4
 #define unlink _unlink
 #define rmdir _rmdir
 #define lstat stat
#else
 #include <unistd.h>
 #include <sys/wait.h>
 #include <fcntl.h>
 #include <signal.h>
#endif
#include <errno.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#ifdef HAVE_LIBPNG
 #include <png.h>
#endif

#include "gefans.h"
#include "wiregrid_stl2nec_core.h"
#include "wiregrid_msh2nec.h"
#include "nec_card_help.h"

#ifndef GEFANS_DISABLE_XPM_WINDOW_ICON
#include "icon.xpm"
#endif

/* forward declaration: used by helper redraw functions before its definition below */
extern Outdev outX;
extern Outdev outX2;
extern int gefans_nec2c_lapack_enabled(void);

/* note: gdraw2, ggc2, etc. refer to the second window, i.e., the window containing the plots of SWR etc. vs. frequency */
GtkWidget *gdraw1=NULL,*gdraw2=NULL,*gdraw3=NULL;
GtkWidget *win1_widget=NULL,*win2_widget=NULL,*win3_widget=NULL;
GtkWidget *gp_option_menu_widget=NULL;
GtkWidget *sp_option_menu_widget=NULL;
GtkWidget *vbox1,*vbox3;    /* main struct window / radiation-pattern window */
GtkWidget *botrow_curr;   /* the (GTK) bottom row of buttons in window 1 for settings of the currents display */
GtkWidget *botrow_vgain;  /* the (GTK) bottom row of buttons in window 3 for settings of the viewer gain floor display */
GtkWidget *botrow_anim;   /* the (GTK) bottom row of buttons in window 1 for Animate Currents speed */
GtkWidget *botrow_nf;     /* the (GTK) bottom row of controls in window 3 for Near Field */
static GtkWidget *nf_nf_value_label=NULL;
static GtkWidget *nf_nf_value_menu=NULL;
static char *NFValueNames[257];
static char NFValueLabelBuf[257][32];
GtkWidget *botrow_peel;   /* legacy placeholder: front-peel zoom moved to Settings dialog */
static GtkAdjustment *peel_zoom_adj_global=NULL;
static GtkAdjustment *wheel_zoom_adj_global=NULL;
static GtkWidget *settings_dialog_widget=NULL;
static GtkWidget *simulate_dialog_widget=NULL;
static GtkWidget *settings_bg_black_radio=NULL;
static GtkWidget *settings_bg_white_radio=NULL;
static GtkWidget *settings_extended_menu_check=NULL;
static GtkWidget *settings_peel_enable_check=NULL;
static GtkWidget *settings_free_trackball_check=NULL;
static GtkAdjustment *sim_font_scale_adj_global=NULL;
static GtkAdjustment *large_fast_threshold_adj_global=NULL;
#ifdef _WIN32
static guint large_model_zoom_full_redraw_timer=0;
#endif
static GtkWidget *view_extended_items[5]={NULL,NULL,NULL,NULL,NULL};
static GtkWidget *current_extended_item=NULL;
int extended_menu=0;
int current_info_wire_elem=0;
int current_info_surface_elem=0;
static GtkWidget *vi_source_menu=NULL;
static GtkWidget *vi_source_button=NULL;

static GtkWidget *sim_page_widget=NULL;
static GtkWidget *sim_seqmt_frame=NULL;
static GtkWidget *sim_seq_radio=NULL;
static GtkWidget *sim_multithread_radio=NULL;
static GtkWidget *sim_cpu_radio=NULL;
static GtkWidget *sim_gpu_radio=NULL;
static GtkWidget *sim_log_check=NULL;
static GtkWidget *sim_serial_radio=NULL;
static GtkWidget *sim_parallel_radio=NULL;
static GtkWidget *sim_out_radio=NULL;
static GtkWidget *sim_sparam_radio=NULL;
static GtkWidget *sim_both_radio=NULL;
static GtkWidget *sim_log_textview=NULL;
static GtkWidget *sim_progress_bar=NULL;
static GtkWidget *sim_run_button=NULL;
static GtkWidget *sim_stop_button=NULL;
#ifndef _WIN32
static pid_t sim_current_pid=0;
#endif
#ifdef _WIN32
static HANDLE sim_win_process_handle=NULL;
static HANDLE sim_win_job_handle=NULL;
#endif
static int sim_stop_requested=0;
static int sim_progress_total_steps=0;
static int sim_progress_parallel_mode=0;
static int sim_progress_unsupported=0;
static int sim_progress_snp_mode=0;
static int sim_progress_snp_ports=0;
static int sim_progress_snp_frsteps=0;
static int sim_progress_snp_parallel=0;
static char *sim_progress_snp_tempdir=NULL;
static char *sim_progress_out_path=NULL;
static char *sim_progress_alt_out_path=NULL;
static char *sim_progress_nec_path=NULL;
static time_t sim_progress_start_time=0;
static int sim_progress_param_mode=0;
static int sim_progress_param_total_units=0;
static int sim_progress_param_base_units=0;
static int sim_progress_param_current_units=0;
static int sim_progress_last_done=0;
static int sim_stop_kill_ticks=0;
static GtkWidget *sim_solver_radio[4]={NULL,NULL,NULL,NULL};
static GtkWidget *sim_server_radio=NULL;
static GtkWidget *solver_dir_entry=NULL;
static int sim_solver_available[4]={0,0,0,0};
static GtkWidget *solver_entries[3][3]={{NULL,NULL,NULL},{NULL,NULL,NULL},{NULL,NULL,NULL}};
static GtkWidget *server_solver_entry=NULL;
static GtkWidget *internal_nec2_check=NULL;
static GtkWidget *internal_nec2_threads_entry=NULL;
static int solvers_init_loaded=0;
static GtkWidget *param_combo=NULL;
static GtkWidget *param_start_entry=NULL;
static GtkWidget *param_stop_entry=NULL;
static GtkWidget *param_step_entry=NULL;
static GtkWidget *param_run_button=NULL;
static GtkWidget *param_keep_inp_check=NULL;
static GtkWidget *seg_rule_check=NULL;
static GtkWidget *seg_rule_entry=NULL;
static int sim_solver_mode_available[3][3]={{0,0,0},{0,0,0},{0,0,0}};
static char param_var_names[128][64];
static int param_var_count=0;
GtkWidget *botrow_polar;  /* bottom row in window 3 for 2D polar cut slider */
GtkWidget *polar_cut_label;
GtkWidget *polar_cut_scale;
GtkWidget *polar_bw_check;
GdkGC *ggc,*ggc2,*ggc3;
GdkFont *gfont;
GdkFont *gfont_small=NULL;
GdkFont *gfont_med=NULL;
GdkFont *gfont_large=NULL;
static GdkFont *gfont_sim_08=NULL;
static GdkFont *gfont_sim_10=NULL;
static GdkFont *gfont_sim_12=NULL;
static GdkFont *gfont_sim_14=NULL;
static GdkFont *gfont_sim_16=NULL;
double sim_font_scale=1.0;

GdkPixmap *gbackg=NULL;       /* picture buffer used for double buffering code; it will serve as the background pixmap for the main struct window */
GdkPixmap *gbackg3=NULL;      /* picture buffer for the radiation-pattern window */
int winsize3x=640,winsize3y=640;
GtkLabel *msgwidget;     /* label widget in top right corner, used for several messages */
int fontheight;
GdkPixmap *gbackg2=NULL;      /* for window2, we draw into this pixmap */
GdkColormap *gcm;
int depth;

int redraw=1;        /* flag which signifies need for redrawing of struct/gain plot */
int dragging=0;      /* flag to indicate that user is dragging the struct/gain plot */
int quick;           /* flag to indicate that drawing should be rough but quick */
int quit=0;          /* flag to indicate that the user wants to quit */

static char *choose_open_filename(const char *title);
static char *choose_open_nec_filename(const char *title);
static char *choose_save_filename(const char *title);
static void cmd_open_file(GtkWidget *w,gpointer *dummy);
static void cmd_new_design(GtkWidget *w,gpointer *dummy);
static void cmd_edit_nec_file(GtkWidget *w,gpointer *dummy);
static void cmd_import_stl_nec5(GtkWidget *w,gpointer *dummy);
static void cmd_import_msh_nec5(GtkWidget *w,gpointer *dummy);
static void cmd_import_wiregrid(GtkWidget *w,gpointer *dummy);
static void cmd_open_settings(GtkWidget *w,gpointer *dummy);
static void cmd_open_simulate(GtkWidget *w,gpointer *dummy);
static void cmd_help_gefans_manual(GtkWidget *w,gpointer data);
static void cmd_help_main_window(GtkWidget *w,gpointer data);
static void cmd_help_radiation_window(GtkWidget *w,gpointer data);
static void cmd_help_sim_results_window(GtkWidget *w,gpointer data);
static void cmd_help_settings_window(GtkWidget *w,gpointer data);
static void cmd_help_simulate_window(GtkWidget *w,gpointer data);
static void cmd_help_solvers_window(GtkWidget *w,gpointer data);
static void cmd_help_editor_window(GtkWidget *w,gpointer data);
static void cmd_help_nec2_manual(GtkWidget *w,gpointer data);
static void cmd_help_nec4_manual(GtkWidget *w,gpointer data);
static void cmd_help_nec5_manual(GtkWidget *w,gpointer data);
void cmd_open_results(GtkWidget *w,gpointer *dummy);
static void update_simulation_sensitivity(void);
static void apply_structplot_selection(int new_structplot,int new_surfacemode);
static void stop_animation_before_reload_or_open(void);
static void force_clean_reload_after_simulation(const char *nec);
static void run_simulation_clicked(GtkWidget *w,gpointer data);
static void run_parametric_clicked(GtkWidget *w,gpointer data);
static void stop_simulation_clicked(GtkWidget *w,gpointer data);
static void cmd_param_var_changed(GtkWidget *w,gpointer data);
static void refresh_parametric_variables(void);

/* ------------------------------------------------------------------------ */
/* Tools -> Check Mesh/Segment Freq Limit                                   */

static void append_report(char *buf,size_t bufsz,size_t *pos,const char *fmt,...)
{
   va_list ap;
   int n;

   if (!buf || !pos || *pos>=bufsz) return;
   va_start(ap,fmt);
   n=vsnprintf(buf+*pos,bufsz-*pos,fmt,ap);
   va_end(ap);
   if (n<0) return;
   if ((size_t)n>=bufsz-*pos) *pos=bufsz-1;
   else *pos += (size_t)n;
}

static double point_distance3(Point a,Point b)
{
   double dx=(double)a.x-(double)b.x;
   double dy=(double)a.y-(double)b.y;
   double dz=(double)a.z-(double)b.z;
   return sqrt(dx*dx+dy*dy+dz*dz);
}

static int surface_nodes_for_freqcheck(Surface *su,Point nodes[4])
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

static void format_length(char *dst,size_t dstsz,double m)
{
   if (!dst || dstsz==0) return;
   if (m<=0.0 || !isfinite(m)) snprintf(dst,dstsz,"n/a");
   else if (m>=1.0) snprintf(dst,dstsz,"%.6g m",m);
   else if (m>=1e-3) snprintf(dst,dstsz,"%.6g mm",m*1e3);
   else if (m>=1e-6) snprintf(dst,dstsz,"%.6g um",m*1e6);
   else snprintf(dst,dstsz,"%.6g m",m);
}

static void format_freq_mhz(char *dst,size_t dstsz,double mhz)
{
   if (!dst || dstsz==0) return;
   if (mhz<=0.0 || !isfinite(mhz)) snprintf(dst,dstsz,"n/a");
   else if (mhz>=1000.0) snprintf(dst,dstsz,"%.6g GHz",mhz/1000.0);
   else if (mhz>=1.0) snprintf(dst,dstsz,"%.6g MHz",mhz);
   else snprintf(dst,dstsz,"%.6g kHz",mhz*1000.0);
}

static double fmax_mhz_for_length(double len_m,double div)
{
   if (len_m<=0.0 || div<=0.0) return 0.0;
   return 299792458.0/(div*len_m)/1.0e6;
}

static double max_loaded_frequency_mhz(void)
{
   double fmax=0.0;
   int i;

   for (i=0;i<numneco;i++) {
      if (neco[i].f>fmax) fmax=neco[i].f;
   }
   return fmax;
}

static double max_input_fr_frequency_mhz(void)
{
   FILE *f;
   char line[1024];
   double fmax=0.0;

   if (!inputfilename || !*inputfilename) return 0.0;
   f=fopen(inputfilename,"r");
   if (!f) return 0.0;

   while (fgets(line,sizeof(line),f)) {
      char *s=line;
      char c0,c1;
      double ifrq,nfrq,i3,i4,f1,f2;
      int n;

      while (*s && isspace((unsigned char)*s)) s++;
      if (!*s) continue;
      c0=(char)toupper((unsigned char)s[0]);
      c1=(char)toupper((unsigned char)s[1]);
      if (c0!='F' || c1!='R') continue;
      removecommas(s);
      ifrq=nfrq=i3=i4=f1=f2=0.0;
      n=sscanf(s+2,"%lf %lf %lf %lf %lf %lf",&ifrq,&nfrq,&i3,&i4,&f1,&f2);
      if (n>=5) {
         int steps=(int)(nfrq+0.5);
         double last=f1;
         if (steps<1) steps=1;
         if (steps>1 && n>=6) {
            if ((int)(ifrq+0.5)==1 && f2>0.0) last=f1*pow(f2,(double)(steps-1));
            else last=f1+((double)steps-1.0)*f2;
         }
         if (f1>fmax) fmax=f1;
         if (last>fmax) fmax=last;
      }
   }
   fclose(f);
   return fmax;
}

static void calc_wire_segment_stats(int *nseg,double *maxseg,double *meanseg,int *maxidx)
{
   double sum=0.0;
   int cnt=0;
   int i;

   *nseg=0; *maxseg=0.0; *meanseg=0.0; *maxidx=-1;
   for (i=0;i<numwires;i++) {
      int ns=(wires[i].ns>0) ? wires[i].ns : 1;
      double total=point_distance3(wires[i].p0,wires[i].p1);
      double seg=(ns>0) ? total/(double)ns : total;
      int j;

      if (seg>*maxseg) { *maxseg=seg; *maxidx=i; }
      for (j=0;j<ns;j++) { sum += seg; cnt++; }
   }
   *nseg=cnt;
   if (cnt>0) *meanseg=sum/(double)cnt;
}

static void calc_surface_edge_stats(int *nedges,double *maxedge,double *meanedge,int *maxidx)
{
   double sum=0.0;
   int cnt=0;
   int i;

   *nedges=0; *maxedge=0.0; *meanedge=0.0; *maxidx=-1;
   for (i=0;i<numsurfaces;i++) {
      Point nodes[4];
      int n=surface_nodes_for_freqcheck(&surfaces[i],nodes);
      int j;
      if (n<3) continue;
      for (j=0;j<n;j++) {
         double e=point_distance3(nodes[j],nodes[(j+1)%n]);
         if (e>*maxedge) { *maxedge=e; *maxidx=i; }
         sum += e;
         cnt++;
      }
   }
   *nedges=cnt;
   if (cnt>0) *meanedge=sum/(double)cnt;
}

static void append_freq_pair_triplet(char *buf,size_t bufsz,size_t *pos,double maxlen,double meanlen)
{
   char fmax10[64],fmax15[64],fmax20[64];
   char fmean10[64],fmean15[64],fmean20[64];

   format_freq_mhz(fmax10,sizeof(fmax10),fmax_mhz_for_length(maxlen,10.0));
   format_freq_mhz(fmax15,sizeof(fmax15),fmax_mhz_for_length(maxlen,15.0));
   format_freq_mhz(fmax20,sizeof(fmax20),fmax_mhz_for_length(maxlen,20.0));
   format_freq_mhz(fmean10,sizeof(fmean10),fmax_mhz_for_length(meanlen,10.0));
   format_freq_mhz(fmean15,sizeof(fmean15),fmax_mhz_for_length(meanlen,15.0));
   format_freq_mhz(fmean20,sizeof(fmean20),fmax_mhz_for_length(meanlen,20.0));

   append_report(buf,bufsz,pos,"  fmax/fmean lambda/10             = %s / %s\n",fmax10,fmean10);
   append_report(buf,bufsz,pos,"  fmax/fmean lambda/15 conservative= %s / %s\n",fmax15,fmean15);
   append_report(buf,bufsz,pos,"  fmax/fmean lambda/20 fine        = %s / %s\n",fmax20,fmean20);
}

static void cmd_check_mesh_segment_freq_limit(void)
{
   GtkWidget *dlg,*scr,*tv;
   GtkTextBuffer *tb;
   char report[12000];
   size_t pos=0;
   int nseg,nedge,widx,sidx;
   double maxseg,meanseg,maxedge,meanedge;
   double wire10,wire15,wire20,surf10,surf15,surf20,ov10,ov15,ov20;
   double fout,fin,freqmax;
   char tmp[128],tmp2[128];

   calc_wire_segment_stats(&nseg,&maxseg,&meanseg,&widx);
   calc_surface_edge_stats(&nedge,&maxedge,&meanedge,&sidx);

   wire10=fmax_mhz_for_length(maxseg,10.0);
   wire15=fmax_mhz_for_length(maxseg,15.0);
   wire20=fmax_mhz_for_length(maxseg,20.0);
   surf10=fmax_mhz_for_length(maxedge,10.0);
   surf15=fmax_mhz_for_length(maxedge,15.0);
   surf20=fmax_mhz_for_length(maxedge,20.0);

   ov10=0.0; ov15=0.0; ov20=0.0;
   if (wire10>0.0) { ov10=wire10; ov15=wire15; ov20=wire20; }
   if (surf10>0.0 && (ov10==0.0 || surf10<ov10)) { ov10=surf10; ov15=surf15; ov20=surf20; }

   fout=max_loaded_frequency_mhz();
   fin=max_input_fr_frequency_mhz();
   freqmax=(fout>fin)?fout:fin;

   append_report(report,sizeof(report),&pos,"Mesh / Segment Frequency Limit Estimate\n");
   append_report(report,sizeof(report),&pos,"=======================================\n\n");
   append_report(report,sizeof(report),&pos,"Assumption: NEC/GEFANS geometry coordinates are in metres.\n");
   append_report(report,sizeof(report),&pos,"The estimate uses the largest element length, not the mean value.\n\n");
   append_report(report,sizeof(report),&pos,"Rules used:\n");
   append_report(report,sizeof(report),&pos,"  lambda/10 : usual practical upper estimate\n");
   append_report(report,sizeof(report),&pos,"  lambda/15 : conservative estimate\n");
   append_report(report,sizeof(report),&pos,"  lambda/20 : fine/safer estimate\n\n");

   append_report(report,sizeof(report),&pos,"Wire segments:\n");
   append_report(report,sizeof(report),&pos,"  Number of effective segments = %d\n",nseg);
   if (nseg>0) {
      format_length(tmp,sizeof(tmp),maxseg);
      format_length(tmp2,sizeof(tmp2),meanseg);
      append_report(report,sizeof(report),&pos,"  Max segment length        = %s",tmp);
      if (widx>=0) append_report(report,sizeof(report),&pos,"  (wire index %d, tag %d)",widx+1,wires[widx].itg);
      append_report(report,sizeof(report),&pos,"\n");
      append_report(report,sizeof(report),&pos,"  Mean segment length       = %s\n",tmp2);
      append_freq_pair_triplet(report,sizeof(report),&pos,maxseg,meanseg);
   } else append_report(report,sizeof(report),&pos,"  No wire segments found.\n");

   append_report(report,sizeof(report),&pos,"\nSurface patches:\n");
   append_report(report,sizeof(report),&pos,"  Number of checked edges   = %d\n",nedge);
   if (nedge>0) {
      format_length(tmp,sizeof(tmp),maxedge);
      format_length(tmp2,sizeof(tmp2),meanedge);
      append_report(report,sizeof(report),&pos,"  Max surface edge length   = %s",tmp);
      if (sidx>=0) append_report(report,sizeof(report),&pos,"  (patch index %d, tag %d)",sidx+1,surfaces[sidx].itg);
      append_report(report,sizeof(report),&pos,"\n");
      append_report(report,sizeof(report),&pos,"  Mean surface edge length  = %s\n",tmp2);
      append_freq_pair_triplet(report,sizeof(report),&pos,maxedge,meanedge);
   } else append_report(report,sizeof(report),&pos,"  No surface patches found.\n");

   append_report(report,sizeof(report),&pos,"\nOverall limiting estimate:\n");
   if (ov10>0.0) {
      format_freq_mhz(tmp,sizeof(tmp),ov10);
      append_report(report,sizeof(report),&pos,"  Overall fmax lambda/10    = %s\n",tmp);
      format_freq_mhz(tmp,sizeof(tmp),ov15);
      append_report(report,sizeof(report),&pos,"  Overall fmax lambda/15    = %s\n",tmp);
      format_freq_mhz(tmp,sizeof(tmp),ov20);
      append_report(report,sizeof(report),&pos,"  Overall fmax lambda/20    = %s\n",tmp);
   } else append_report(report,sizeof(report),&pos,"  n/a: no wires or surface patches found.\n");

   append_report(report,sizeof(report),&pos,"\nFrequency data:\n");
   format_freq_mhz(tmp,sizeof(tmp),fin);
   append_report(report,sizeof(report),&pos,"  Max FR frequency in input = %s\n",tmp);
   format_freq_mhz(tmp,sizeof(tmp),fout);
   append_report(report,sizeof(report),&pos,"  Max loaded output freq    = %s\n",tmp);
   format_freq_mhz(tmp,sizeof(tmp),freqmax);
   append_report(report,sizeof(report),&pos,"  Max requested/loaded freq = %s\n",tmp);

   append_report(report,sizeof(report),&pos,"\nStatus:\n");
   if (ov10<=0.0) {
      append_report(report,sizeof(report),&pos,"  No estimate available.\n");
   } else if (freqmax<=0.0) {
      append_report(report,sizeof(report),&pos,"  No FR/output frequency was found. Compare your intended frequency with the estimates above.\n");
   } else if (freqmax<=ov20) {
      append_report(report,sizeof(report),&pos,"  OK: frequency is within the lambda/20 fine estimate.\n");
   } else if (freqmax<=ov15) {
      append_report(report,sizeof(report),&pos,"  OK: frequency is within the lambda/15 conservative estimate.\n");
   } else if (freqmax<=ov10) {
      append_report(report,sizeof(report),&pos,"  NOTE: frequency is within lambda/10, but above the lambda/15 conservative estimate.\n");
   } else {
      append_report(report,sizeof(report),&pos,"  WARNING: frequency exceeds the lambda/10 mesh/segment estimate.\n");
      append_report(report,sizeof(report),&pos,"           The geometry may be too coarse for reliable MoM results.\n");
   }

   append_report(report,sizeof(report),&pos,"\nNotes:\n");
   append_report(report,sizeof(report),&pos,"  - For non-uniform meshes, local feed gaps, junctions, sharp edges and high-current regions may require finer segmentation.\n");
   append_report(report,sizeof(report),&pos,"  - Use Tools -> Geometry Quality Check for detailed safe wire/patch warnings.\n");

   dlg=gtk_dialog_new_with_buttons("Check Mesh/Segment Freq Limit",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Close",GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_default_size(GTK_WINDOW(dlg),700,520);
   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   tv=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv),GTK_WRAP_NONE);
   tb=gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
   gtk_text_buffer_set_text(tb,report,-1);
   gtk_container_add(GTK_CONTAINER(scr),tv);
   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(dlg)->vbox),scr,TRUE,TRUE,8);
   g_signal_connect(dlg,"response",G_CALLBACK(gtk_widget_destroy),NULL);
   gtk_widget_show_all(dlg);
}


/* ------------------------------------------------------------------------ */
/* Tools -> Geometry Quality Check                                          */

typedef struct {
   int errors;
   int warnings;
   int notes;
} GQStats;

static void gq_add(GQStats *st,int sev,char *buf,size_t bufsz,size_t *pos,const char *fmt,...)
{
   va_list ap;
   int n;
   const char *prefix="NOTE";

   if (sev>=2) { prefix="ERROR"; if (st) st->errors++; }
   else if (sev==1) { prefix="WARNING"; if (st) st->warnings++; }
   else { if (st) st->notes++; }

   append_report(buf,bufsz,pos,"  %-7s ",prefix);
   if (!buf || !pos || *pos>=bufsz) return;
   va_start(ap,fmt);
   n=vsnprintf(buf+*pos,bufsz-*pos,fmt,ap);
   va_end(ap);
   if (n<0) return;
   if ((size_t)n>=bufsz-*pos) *pos=bufsz-1;
   else *pos += (size_t)n;
   append_report(buf,bufsz,pos,"\n");
}

static double gq_vec_dot(Point a,Point b)
{
   return (double)a.x*b.x + (double)a.y*b.y + (double)a.z*b.z;
}

static Point gq_vec_sub(Point a,Point b)
{
   Point r;
   r.x=a.x-b.x; r.y=a.y-b.y; r.z=a.z-b.z;
   return r;
}

static Point gq_vec_cross(Point a,Point b)
{
   Point r;
   r.x=a.y*b.z-a.z*b.y;
   r.y=a.z*b.x-a.x*b.z;
   r.z=a.x*b.y-a.y*b.x;
   return r;
}

static double gq_vec_len(Point a)
{
   return sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);
}

static double gq_triangle_area(Point a,Point b,Point c)
{
   Point ab=gq_vec_sub(b,a), ac=gq_vec_sub(c,a);
   return 0.5*gq_vec_len(gq_vec_cross(ab,ac));
}

static double gq_patch_area(Surface *su)
{
   Point n[4];
   int k=surface_nodes_for_freqcheck(su,n);
   if (k==3) return gq_triangle_area(n[0],n[1],n[2]);
   if (k==4) return gq_triangle_area(n[0],n[1],n[2]) + gq_triangle_area(n[0],n[2],n[3]);
   return 0.0;
}

static double gq_model_diag(void)
{
   int i,j,have=0;
   double xmin=0,xmax=0,ymin=0,ymax=0,zmin=0,zmax=0;
   for (i=0;i<numwires;i++) {
      Point pts[2]; pts[0]=wires[i].p0; pts[1]=wires[i].p1;
      for (j=0;j<2;j++) {
         double x=pts[j].x,y=pts[j].y,z=pts[j].z;
         if (!have) { xmin=xmax=x; ymin=ymax=y; zmin=zmax=z; have=1; }
         else { if (x<xmin) xmin=x; if (x>xmax) xmax=x; if (y<ymin) ymin=y; if (y>ymax) ymax=y; if (z<zmin) zmin=z; if (z>zmax) zmax=z; }
      }
   }
   for (i=0;i<numsurfaces;i++) {
      Point pts[4]; int n=surface_nodes_for_freqcheck(&surfaces[i],pts);
      for (j=0;j<n;j++) {
         double x=pts[j].x,y=pts[j].y,z=pts[j].z;
         if (!have) { xmin=xmax=x; ymin=ymax=y; zmin=zmax=z; have=1; }
         else { if (x<xmin) xmin=x; if (x>xmax) xmax=x; if (y<ymin) ymin=y; if (y>ymax) ymax=y; if (z<zmin) zmin=z; if (z>zmax) zmax=z; }
      }
   }
   if (!have) return 1.0;
   return sqrt((xmax-xmin)*(xmax-xmin)+(ymax-ymin)*(ymax-ymin)+(zmax-zmin)*(zmax-zmin));
}

static int gq_points_same(Point a,Point b,double tol)
{
   return point_distance3(a,b)<=tol;
}

static int gq_wire_endpoint_order(Point a0,Point a1,Point b0,Point b1,double tol)
{
   return (gq_points_same(a0,b0,tol) && gq_points_same(a1,b1,tol)) ||
          (gq_points_same(a0,b1,tol) && gq_points_same(a1,b0,tol));
}

static int gq_collinear_overlap(Point a0,Point a1,Point b0,Point b1,double tol)
{
   Point u=gq_vec_sub(a1,a0), v0=gq_vec_sub(b0,a0), v1=gq_vec_sub(b1,a0);
   Point c0=gq_vec_cross(u,v0), c1=gq_vec_cross(u,v1);
   double lu=gq_vec_len(u), axis0,axis1,bmin,bmax,amin,amax;
   int ax=0;
   if (lu<=tol) return 0;
   if (gq_vec_len(c0)>tol*lu || gq_vec_len(c1)>tol*lu) return 0;
   if (fabs(u.y)>fabs(u.x)) ax=1;
   if ((ax==0?fabs(u.z):fabs(u.z)) > (ax==0?fabs(u.x):fabs(u.y))) ax=2;
   if (ax==0) { axis0=a0.x; axis1=a1.x; bmin=(b0.x<b1.x?b0.x:b1.x); bmax=(b0.x>b1.x?b0.x:b1.x); }
   else if (ax==1) { axis0=a0.y; axis1=a1.y; bmin=(b0.y<b1.y?b0.y:b1.y); bmax=(b0.y>b1.y?b0.y:b1.y); }
   else { axis0=a0.z; axis1=a1.z; bmin=(b0.z<b1.z?b0.z:b1.z); bmax=(b0.z>b1.z?b0.z:b1.z); }
   amin=(axis0<axis1?axis0:axis1); amax=(axis0>axis1?axis0:axis1);
   if (bmax<amin+tol || bmin>amax-tol) return 0; /* touching at endpoint only is OK */
   return 1;
}


static Point gq_vec_add(Point a,Point b)
{
   Point r;
   r.x=a.x+b.x; r.y=a.y+b.y; r.z=a.z+b.z;
   return r;
}

static Point gq_vec_scale(Point a,double s)
{
   Point r;
   r.x=(float)(a.x*s); r.y=(float)(a.y*s); r.z=(float)(a.z*s);
   return r;
}

static Point gq_seg_point(Point a,Point b,double t)
{
   return gq_vec_add(a,gq_vec_scale(gq_vec_sub(b,a),t));
}

static double gq_clamp(double x,double lo,double hi)
{
   if (x<lo) return lo;
   if (x>hi) return hi;
   return x;
}

static double gq_point_segment_distance(Point p,Point a,Point b,double *tout)
{
   Point ab=gq_vec_sub(b,a), ap=gq_vec_sub(p,a);
   double ab2=gq_vec_dot(ab,ab), t=0.0;
   if (ab2>0.0) t=gq_clamp(gq_vec_dot(ap,ab)/ab2,0.0,1.0);
   if (tout) *tout=t;
   return point_distance3(p,gq_seg_point(a,b,t));
}

static double gq_segment_segment_distance(Point p1,Point q1,Point p2,Point q2,double *sout,double *tout)
{
   Point d1=gq_vec_sub(q1,p1), d2=gq_vec_sub(q2,p2), r=gq_vec_sub(p1,p2);
   double a=gq_vec_dot(d1,d1), e=gq_vec_dot(d2,d2), f=gq_vec_dot(d2,r);
   double s=0.0,t=0.0,c,b,denom;
   if (a<=0.0 && e<=0.0) {
      if (sout) *sout=0.0;
      if (tout) *tout=0.0;
      return point_distance3(p1,p2);
   }
   if (a<=0.0) {
      s=0.0;
      t=gq_clamp(f/e,0.0,1.0);
   } else {
      c=gq_vec_dot(d1,r);
      if (e<=0.0) {
         t=0.0;
         s=gq_clamp(-c/a,0.0,1.0);
      } else {
         b=gq_vec_dot(d1,d2);
         denom=a*e-b*b;
         if (denom!=0.0) s=gq_clamp((b*f-c*e)/denom,0.0,1.0);
         else s=0.0;
         t=(b*s+f)/e;
         if (t<0.0) { t=0.0; s=gq_clamp(-c/a,0.0,1.0); }
         else if (t>1.0) { t=1.0; s=gq_clamp((b-c)/a,0.0,1.0); }
      }
   }
   if (sout) *sout=s;
   if (tout) *tout=t;
   return point_distance3(gq_seg_point(p1,q1,s),gq_seg_point(p2,q2,t));
}

static int gq_segment_pair_shares_endpoint(Point a0,Point a1,Point b0,Point b1,double tol)
{
   return gq_points_same(a0,b0,tol) || gq_points_same(a0,b1,tol) ||
          gq_points_same(a1,b0,tol) || gq_points_same(a1,b1,tol);
}


static int gq_segment_pair_shared_endpoint_index(Wire *a,Wire *b,double tol,Point *pj)
{
   if (gq_points_same(a->p0,b->p0,tol)) { if (pj) *pj=a->p0; return 1; }
   if (gq_points_same(a->p0,b->p1,tol)) { if (pj) *pj=a->p0; return 1; }
   if (gq_points_same(a->p1,b->p0,tol)) { if (pj) *pj=a->p1; return 2; }
   if (gq_points_same(a->p1,b->p1,tol)) { if (pj) *pj=a->p1; return 2; }
   return 0;
}

static double gq_wire_seg_length(Wire *w)
{
   int ns=(w && w->ns>0) ? w->ns : 1;
   if (!w) return 0.0;
   return point_distance3(w->p0,w->p1)/(double)ns;
}

static double gq_wavelength_m_from_mhz(double fmhz)
{
   if (fmhz<=0.0) return 0.0;
   return 299792458.0/(fmhz*1.0e6);
}

static int gq_wires_parallel_overlap(Wire *a,Wire *b,double tol,double *dist_out,double *overlap_out)
{
   Point da,db;
   double la,lb,parallel,dist;
   int ax=0;
   double a0,a1,b0,b1,amin,amax,bmin,bmax,ov;
   if (!a || !b) return 0;
   da=gq_vec_sub(a->p1,a->p0);
   db=gq_vec_sub(b->p1,b->p0);
   la=gq_vec_len(da);
   lb=gq_vec_len(db);
   if (la<=tol || lb<=tol) return 0;
   parallel=gq_vec_len(gq_vec_cross(da,db))/(la*lb);
   if (parallel>1.0e-4) return 0;
   dist=gq_segment_segment_distance(a->p0,a->p1,b->p0,b->p1,NULL,NULL);
   if (fabs(da.y)>fabs(da.x)) ax=1;
   if ((ax==0?fabs(da.z):fabs(da.z)) > (ax==0?fabs(da.x):fabs(da.y))) ax=2;
   if (ax==0) { a0=a->p0.x; a1=a->p1.x; b0=b->p0.x; b1=b->p1.x; }
   else if (ax==1) { a0=a->p0.y; a1=a->p1.y; b0=b->p0.y; b1=b->p1.y; }
   else { a0=a->p0.z; a1=a->p1.z; b0=b->p0.z; b1=b->p1.z; }
   amin=(a0<a1)?a0:a1; amax=(a0>a1)?a0:a1;
   bmin=(b0<b1)?b0:b1; bmax=(b0>b1)?b0:b1;
   ov=((amax<bmax)?amax:bmax)-((amin>bmin)?amin:bmin);
   if (ov<0.0) ov=0.0;
   if (dist_out) *dist_out=dist;
   if (overlap_out) *overlap_out=ov;
   return 1;
}

static int gq_patch_normal(Surface *su,Point *nrm,double *len)
{
   Point n[4],v1,v2,c;
   int k=surface_nodes_for_freqcheck(su,n);
   if (k<3) return 0;
   v1=gq_vec_sub(n[1],n[0]);
   v2=gq_vec_sub(n[2],n[0]);
   c=gq_vec_cross(v1,v2);
   if (gq_vec_len(c)<=0.0 && k==4) c=gq_vec_cross(gq_vec_sub(n[2],n[0]),gq_vec_sub(n[3],n[0]));
   if (nrm) *nrm=c;
   if (len) *len=gq_vec_len(c);
   return (gq_vec_len(c)>0.0);
}

static double gq_point_plane_distance_abs(Point p,Point p0,Point nrm,double nl)
{
   if (nl<=0.0) return DBL_MAX;
   return fabs(gq_vec_dot(gq_vec_sub(p,p0),nrm))/nl;
}

static int gq_point_in_triangle(Point p,Point a,Point b,Point c,double tol)
{
   Point v0=gq_vec_sub(c,a), v1=gq_vec_sub(b,a), v2=gq_vec_sub(p,a);
   double dot00=gq_vec_dot(v0,v0), dot01=gq_vec_dot(v0,v1), dot02=gq_vec_dot(v0,v2);
   double dot11=gq_vec_dot(v1,v1), dot12=gq_vec_dot(v1,v2);
   double denom=dot00*dot11-dot01*dot01;
   double u,v;
   if (fabs(denom)<=tol*tol) return 0;
   u=(dot11*dot02-dot01*dot12)/denom;
   v=(dot00*dot12-dot01*dot02)/denom;
   return (u>=-1e-7 && v>=-1e-7 && u+v<=1.0+1e-7);
}

static int gq_point_on_patch_boundary(Point p,Point *n,int np,double tol)
{
   int i;
   for (i=0;i<np;i++) {
      double t,d=gq_point_segment_distance(p,n[i],n[(i+1)%np],&t);
      if (d<=tol && t>=-1e-8 && t<=1.0+1e-8) return 1;
   }
   return 0;
}

static int gq_point_strictly_inside_patch(Point p,Surface *su,double tol)
{
   Point n[4];
   int np=surface_nodes_for_freqcheck(su,n);
   int inside=0;
   if (np==3) inside=gq_point_in_triangle(p,n[0],n[1],n[2],tol);
   else if (np==4) inside=gq_point_in_triangle(p,n[0],n[1],n[2],tol) || gq_point_in_triangle(p,n[0],n[2],n[3],tol);
   if (!inside) return 0;
   if (gq_point_on_patch_boundary(p,n,np,tol)) return 0;
   return 1;
}

static int gq_wire_intersects_patch_interior(Wire *w,Surface *su,double tol,Point *hit,double *thit)
{
   Point n[4],nrm,dir,wp;
   int np=surface_nodes_for_freqcheck(su,n);
   double nl,den,t,dist0,dist1;
   if (np<3 || !gq_patch_normal(su,&nrm,&nl) || nl<=tol) return 0;
   dist0=gq_point_plane_distance_abs(w->p0,n[0],nrm,nl);
   dist1=gq_point_plane_distance_abs(w->p1,n[0],nrm,nl);
   dir=gq_vec_sub(w->p1,w->p0);
   den=gq_vec_dot(nrm,dir);
   if (fabs(den)<=tol*nl) {
      /* Coplanar wires are handled by wire/surface embedding/T-junction checks later. */
      return 0;
   }
   t=-gq_vec_dot(nrm,gq_vec_sub(w->p0,n[0]))/den;
   if (t<=1.0e-7 || t>=1.0-1.0e-7) return 0; /* endpoint touch is not reported here */
   wp=gq_seg_point(w->p0,w->p1,t);
   if (dist0<=tol && dist1<=tol) return 0;
   if (gq_point_strictly_inside_patch(wp,su,tol)) {
      if (hit) *hit=wp;
      if (thit) *thit=t;
      return 1;
   }
   return 0;
}

static int gq_points_coplanar_with_patch(Surface *a,Surface *b,double tol)
{
   Point an[4],bn[4],nrm;
   int i,na=surface_nodes_for_freqcheck(a,an),nb=surface_nodes_for_freqcheck(b,bn);
   double nl;
   if (na<3 || nb<3 || !gq_patch_normal(a,&nrm,&nl) || nl<=tol) return 0;
   for (i=0;i<nb;i++) if (gq_point_plane_distance_abs(bn[i],an[0],nrm,nl)>tol) return 0;
   return 1;
}

static int gq_patch_coplanar_overlap(Surface *a,Surface *b,double tol)
{
   Point an[4],bn[4];
   int ia,ib,na=surface_nodes_for_freqcheck(a,an),nb=surface_nodes_for_freqcheck(b,bn);
   if (!gq_points_coplanar_with_patch(a,b,tol) || !gq_points_coplanar_with_patch(b,a,tol)) return 0;
   for (ia=0;ia<na;ia++) if (gq_point_strictly_inside_patch(an[ia],b,tol)) return 1;
   for (ib=0;ib<nb;ib++) if (gq_point_strictly_inside_patch(bn[ib],a,tol)) return 1;
   for (ia=0;ia<na;ia++) for (ib=0;ib<nb;ib++) {
      double sa,sb,d=gq_segment_segment_distance(an[ia],an[(ia+1)%na],bn[ib],bn[(ib+1)%nb],&sa,&sb);
      if (d<=tol && sa>1e-7 && sa<1.0-1e-7 && sb>1e-7 && sb<1.0-1e-7) return 1;
   }
   return 0;
}

static int gq_point_same_as_any_patch_vertex(Point p,Point *n,int np,double tol)
{
   int i;
   for (i=0;i<np;i++) if (gq_points_same(p,n[i],tol)) return 1;
   return 0;
}

static void cmd_geometry_quality_check(void)
{
   GtkWidget *dlg,*scr,*tv;
   GtkTextBuffer *tb;
   char report[140000];
   char body[120000];
   char tmp[128],tmp2[128];
   size_t pos=0,bodypos=0;
   GQStats st={0,0,0};
   double diag=gq_model_diag();
   double tol=(diag>0.0 ? diag*1.0e-9 : 1.0e-9);
   double fin=max_input_fr_frequency_mhz();
   double freqmax=fin;
   int i,j;
   int nseg,nedge,widx,sidx;
   double maxseg,meanseg,maxedge,meanedge;
   double wire10,surf10,overall10;

   body[0]=0;
   report[0]=0;
   calc_wire_segment_stats(&nseg,&maxseg,&meanseg,&widx);
   calc_surface_edge_stats(&nedge,&maxedge,&meanedge,&sidx);
   wire10=fmax_mhz_for_length(maxseg,10.0);
   surf10=fmax_mhz_for_length(maxedge,10.0);
   overall10=0.0;
   if (wire10>0.0) overall10=wire10;
   if (surf10>0.0 && (overall10==0.0 || surf10<overall10)) overall10=surf10;

   append_report(body,sizeof(body),&bodypos,"Scope\n");
   append_report(body,sizeof(body),&bodypos,"-----\n");
   append_report(body,sizeof(body),&bodypos,"  Geometry source              : input NEC geometry\n");
   format_freq_mhz(tmp,sizeof(tmp),freqmax);
   append_report(body,sizeof(body),&bodypos,"  Frequency used for checks    : input FR max = %s\n",tmp);
   append_report(body,sizeof(body),&bodypos,"  Coincident endpoint handling : exact coincident wire endpoints are normal NEC junctions and are not listed\n");
   append_report(body,sizeof(body),&bodypos,"  Open endpoint handling       : isolated wire endpoints are normal in many antennas and are not listed\n");
   append_report(body,sizeof(body),&bodypos,"  Model tolerance              : %.3g m\n\n",tol);

   append_report(body,sizeof(body),&bodypos,"1. Critical geometry errors\n");
   append_report(body,sizeof(body),&bodypos,"----------------------------\n");
   if (numwires<=0 && numsurfaces<=0) {
      gq_add(&st,1,body,sizeof(body),&bodypos,"no wires or surface patches found in the input geometry");
   }
   if (numwires<=0) append_report(body,sizeof(body),&bodypos,"  NOTE    No wires found.\n");
   for (i=0;i<numwires;i++) {
      int ns=(wires[i].ns>0) ? wires[i].ns : 1;
      double len=point_distance3(wires[i].p0,wires[i].p1);
      double seg=(ns>0) ? len/(double)ns : len;
      if (len<=tol || seg<=tol) {
         gq_add(&st,2,body,sizeof(body),&bodypos,"zero-length wire/segment: wire %d tag %d length=%.6g m",i+1,wires[i].itg,len);
      }
      if (wires[i].rad<=0.0) {
         gq_add(&st,2,body,sizeof(body),&bodypos,"wire %d tag %d has non-positive radius %.6g",i+1,wires[i].itg,wires[i].rad);
      }
   }
   if (numsurfaces<=0) append_report(body,sizeof(body),&bodypos,"  NOTE    No surface patches found.\n");
   for (i=0;i<numsurfaces;i++) {
      double area=gq_patch_area(&surfaces[i]);
      if (area<=tol*tol) {
         gq_add(&st,2,body,sizeof(body),&bodypos,"zero-area patch: patch %d tag %d area=%.6g m^2",i+1,surfaces[i].itg,area);
      }
   }
   if (st.errors==0) append_report(body,sizeof(body),&bodypos,"  OK      No critical zero-length, non-positive-radius, or zero-area errors found.\n");

   append_report(body,sizeof(body),&bodypos,"\n2. Wire geometry and connectivity\n");
   append_report(body,sizeof(body),&bodypos,"---------------------------------\n");
   append_report(body,sizeof(body),&bodypos,"  Exact coincident endpoints are normal NEC junctions and are not reported.\n");
   append_report(body,sizeof(body),&bodypos,"  Isolated open endpoints are not reported.\n");
   if (numwires>1) {
      int dupcnt=0,ovcnt=0,reported_dup=0,reported_ov=0;
      long long pairs=(long long)numwires*(long long)(numwires-1)/2LL;
      if (pairs>5000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"duplicate/overlap exact wire pair scan skipped for %d wires (%lld pairs); this will need an indexed check later",numwires,pairs);
      } else {
         for (i=0;i<numwires;i++) for (j=i+1;j<numwires;j++) {
            if (gq_wire_endpoint_order(wires[i].p0,wires[i].p1,wires[j].p0,wires[j].p1,tol)) {
               dupcnt++;
               if (reported_dup<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,"duplicate/overlaid wire: wire %d tag %d and wire %d tag %d",i+1,wires[i].itg,j+1,wires[j].itg);
                  reported_dup++;
               }
            } else if (gq_collinear_overlap(wires[i].p0,wires[i].p1,wires[j].p0,wires[j].p1,tol)) {
               ovcnt++;
               if (reported_ov<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,"collinear overlapping wires: wire %d tag %d and wire %d tag %d",i+1,wires[i].itg,j+1,wires[j].itg);
                  reported_ov++;
               }
            }
         }
         if (dupcnt==0 && ovcnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No duplicate/overlaid or collinear-overlapping wires found.\n");
         if (dupcnt>reported_dup) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional duplicate/overlaid wire pair(s) not listed",dupcnt-reported_dup);
         if (ovcnt>reported_ov) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional collinear-overlapping wire pair(s) not listed",ovcnt-reported_ov);
      }
   } else {
      append_report(body,sizeof(body),&bodypos,"  OK      Not enough wires to compare for duplicate/overlap checks.\n");
   }
   {
      int nend=2*numwires;
      long long pairs=(long long)nend*(long long)(nend-1)/2LL;
      int nearcnt=0,reported_near=0;
      double near_tol=(diag>0.0 ? diag*1.0e-6 : 1.0e-6);
      if (near_tol < 100.0*tol) near_tol=100.0*tol;
      append_report(body,sizeof(body),&bodypos,"  Near-miss tolerance = %.3g m\n",near_tol);
      if (nend<=1) {
         append_report(body,sizeof(body),&bodypos,"  OK      Not enough wire endpoints to compare for near-miss checks.\n");
      } else if (pairs>5000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"near-miss endpoint scan skipped for %d endpoints (%lld pairs); this will need an indexed check later",nend,pairs);
      } else {
         int a,b;
         for (a=0;a<nend;a++) {
            int wa=a/2, ea=(a%2)+1;
            Point pa=(ea==1)?wires[wa].p0:wires[wa].p1;
            for (b=a+1;b<nend;b++) {
               int wb=b/2, eb=(b%2)+1;
               Point pb=(eb==1)?wires[wb].p0:wires[wb].p1;
               double d=point_distance3(pa,pb);
               if (d>tol && d<=near_tol) {
                  nearcnt++;
                  if (reported_near<20) {
                     gq_add(&st,1,body,sizeof(body),&bodypos,
                        "near but not connected endpoints: wire %d tag %d endpoint %d and wire %d tag %d endpoint %d distance=%.6g m",
                        wa+1,wires[wa].itg,ea,wb+1,wires[wb].itg,eb,d);
                     reported_near++;
                  }
               }
            }
         }
         if (nearcnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No near-miss wire endpoints found.\n");
         else if (nearcnt>reported_near) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional near-miss endpoint pair(s) not listed",nearcnt-reported_near);
      }
   }
   {
      int cnt=0,rep=0;
      long long pairs=(long long)numwires*(long long)(numwires-1)/2LL;
      if (pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"wire-wire intersection scan skipped for %d wires (%lld pairs); design is too large for brute-force check",numwires,pairs);
      } else {
         for (i=0;i<numwires;i++) for (j=i+1;j<numwires;j++) {
            double si,tj,d;
            if (gq_segment_pair_shares_endpoint(wires[i].p0,wires[i].p1,wires[j].p0,wires[j].p1,tol)) continue;
            d=gq_segment_segment_distance(wires[i].p0,wires[i].p1,wires[j].p0,wires[j].p1,&si,&tj);
            if (d<=tol && si>1e-7 && si<1.0-1e-7 && tj>1e-7 && tj<1.0-1e-7) {
               cnt++;
               if (rep<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,
                     "wire-wire intersection away from endpoints: wire %d tag %d and wire %d tag %d",
                     i+1,wires[i].itg,j+1,wires[j].itg);
                  rep++;
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No wire-wire intersections away from endpoints found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional wire-wire intersection(s) not listed",cnt-rep);
      }
   }

   append_report(body,sizeof(body),&bodypos,"\n3. Wire segmentation quality\n");
   append_report(body,sizeof(body),&bodypos,"-----------------------------\n");
   {
      double wl=gq_wavelength_m_from_mhz(freqmax);
      int len_warn=0,len_err_long=0,len_err_short=0,rad_warn=0,rad_err=0,lr_warn=0,lr_err=0;
      int len_rep=0,rad_rep=0,lr_rep=0;
      if (freqmax<=0.0 || wl<=0.0) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"wire wavelength-based segment checks skipped because no input FR frequency was found");
      } else {
         append_report(body,sizeof(body),&bodypos,"  NEC thresholds use input FR max wavelength lambda = %.6g m.\n",wl);
         for (i=0;i<numwires;i++) {
            double seg=gq_wire_seg_length(&wires[i]);
            double ratio=(wires[i].rad>0.0) ? seg/wires[i].rad : 0.0;
            if (seg>wl/5.0) {
               len_err_long++;
               if (len_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"wire %d tag %d segment length %.6g m > lambda/5",i+1,wires[i].itg,seg); len_rep++; }
            } else if (seg>wl/10.0) {
               len_warn++;
               if (len_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"wire %d tag %d segment length %.6g m > lambda/10",i+1,wires[i].itg,seg); len_rep++; }
            }
            if (seg>0.0 && seg<wl/1000.0) {
               len_err_short++;
               if (len_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"wire %d tag %d segment length %.6g m < lambda/1000",i+1,wires[i].itg,seg); len_rep++; }
            }
            if (wires[i].rad>wl/30.0) {
               rad_err++;
               if (rad_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"wire %d tag %d radius %.6g m > lambda/30",i+1,wires[i].itg,wires[i].rad); rad_rep++; }
            } else if (wires[i].rad>wl/100.0) {
               rad_warn++;
               if (rad_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"wire %d tag %d radius %.6g m > lambda/100",i+1,wires[i].itg,wires[i].rad); rad_rep++; }
            }
            if (wires[i].rad>0.0 && ratio<2.0) {
               lr_err++;
               if (lr_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"wire %d tag %d segment length/radius = %.3g (<2)",i+1,wires[i].itg,ratio); lr_rep++; }
            } else if (wires[i].rad>0.0 && ratio<8.0) {
               lr_warn++;
               if (lr_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"wire %d tag %d segment length/radius = %.3g (<8)",i+1,wires[i].itg,ratio); lr_rep++; }
            }
         }
         if (len_warn+len_err_long+len_err_short==0) append_report(body,sizeof(body),&bodypos,"  OK      No wire segment length warnings/errors found.\n");
         else if (len_warn+len_err_long+len_err_short>len_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional wire segment length issue(s) not listed",len_warn+len_err_long+len_err_short-len_rep);
         if (rad_warn+rad_err==0) append_report(body,sizeof(body),&bodypos,"  OK      No wire radius versus wavelength warnings/errors found.\n");
         else if (rad_warn+rad_err>rad_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional wire radius issue(s) not listed",rad_warn+rad_err-rad_rep);
      }
      if (lr_warn+lr_err==0) append_report(body,sizeof(body),&bodypos,"  OK      No segment length/radius problems found.\n");
      else if (lr_warn+lr_err>lr_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional segment length/radius issue(s) not listed",lr_warn+lr_err-lr_rep);
   }
   {
      double wl=gq_wavelength_m_from_mhz(freqmax);
      int cnt=0,rep=0;
      long long pairs=(long long)numwires*(long long)(numwires-1)/2LL;
      if (freqmax<=0.0 || wl<=0.0) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"parallel-wire unequal-segmentation check skipped because no input FR frequency was found");
      } else if (pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"parallel-wire unequal-segmentation scan skipped for %d wires (%lld pairs); design is too large for brute-force check",numwires,pairs);
      } else {
         for (i=0;i<numwires;i++) for (j=i+1;j<numwires;j++) {
            double dist,overlap;
            int nsi=(wires[i].ns>0)?wires[i].ns:1;
            int nsj=(wires[j].ns>0)?wires[j].ns:1;
            if (nsi==nsj) continue;
            if (!gq_wires_parallel_overlap(&wires[i],&wires[j],tol,&dist,&overlap)) continue;
            if (dist<wl/20.0 && overlap>wl/10.0) {
               cnt++;
               if (rep<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,
                     "parallel nearby wires with unequal segmentation: wire %d tag %d ns=%d and wire %d tag %d ns=%d, distance=%.6g m, overlap=%.6g m",
                     i+1,wires[i].itg,nsi,j+1,wires[j].itg,nsj,dist,overlap);
                  rep++;
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No unequal segmentation found for nearby overlapping parallel wires.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional unequal-parallel-segmentation issue(s) not listed",cnt-rep);
      }
   }
   append_report(body,sizeof(body),&bodypos,"\n4. Junction quality\n");
   append_report(body,sizeof(body),&bodypos,"-------------------\n");
   {
      int cnt=0,rep=0;
      long long wire_pairs=(long long)numwires*(long long)(numwires-1)*2LL;
      if (wire_pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"wire T-junction scan skipped for %d wires; design is too large for brute-force check",numwires);
      } else {
         for (i=0;i<numwires;i++) {
            Point ep[2]; int e;
            ep[0]=wires[i].p0; ep[1]=wires[i].p1;
            for (e=0;e<2;e++) for (j=0;j<numwires;j++) if (j!=i) {
               double t,d;
               if (gq_points_same(ep[e],wires[j].p0,tol) || gq_points_same(ep[e],wires[j].p1,tol)) continue;
               d=gq_point_segment_distance(ep[e],wires[j].p0,wires[j].p1,&t);
               if (d<=tol && t>1e-7 && t<1.0-1e-7) {
                  cnt++;
                  if (rep<20) {
                     gq_add(&st,1,body,sizeof(body),&bodypos,
                        "wire T-junction: wire %d tag %d endpoint %d lies on interior of wire %d tag %d",
                        i+1,wires[i].itg,e+1,j+1,wires[j].itg);
                     rep++;
                  }
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No wire T-junctions found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional wire T-junction(s) not listed",cnt-rep);
      }
   }

   {
      int lenratio_cnt=0,rr_warn=0,rr_err=0,jlr_warn=0,jlr_err=0;
      int lenratio_rep=0,rr_rep=0,jlr_rep=0;
      long long pairs=(long long)numwires*(long long)(numwires-1)/2LL;
      if (pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"junction length/radius ratio scan skipped for %d wires (%lld pairs); design is too large for brute-force check",numwires,pairs);
      } else {
         for (i=0;i<numwires;i++) for (j=i+1;j<numwires;j++) {
            double li,lj,lbig,lsmall,ri,rj,rbig,rsmall,ratio;
            if (!gq_segment_pair_shared_endpoint_index(&wires[i],&wires[j],tol,NULL)) continue;
            li=gq_wire_seg_length(&wires[i]);
            lj=gq_wire_seg_length(&wires[j]);
            lbig=(li>lj)?li:lj; lsmall=(li<lj)?li:lj;
            if (lsmall>0.0 && lbig>5.0*lsmall) {
               lenratio_cnt++;
               if (lenratio_rep<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,
                     "junction segment length ratio Lbig/Lsmall = %.3g (>5): wire %d tag %d and wire %d tag %d",
                     lbig/lsmall,i+1,wires[i].itg,j+1,wires[j].itg);
                  lenratio_rep++;
               }
            }
            ri=wires[i].rad; rj=wires[j].rad;
            if (ri>0.0 && rj>0.0) {
               rbig=(ri>rj)?ri:rj; rsmall=(ri<rj)?ri:rj;
               ratio=rbig/rsmall;
               if (ratio>10.0) {
                  rr_err++;
                  if (rr_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"junction radius ratio Rbig/Rsmall = %.3g (>10): wire %d tag %d and wire %d tag %d",ratio,i+1,wires[i].itg,j+1,wires[j].itg); rr_rep++; }
               } else if (ratio>5.0) {
                  rr_warn++;
                  if (rr_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"junction radius ratio Rbig/Rsmall = %.3g (>5): wire %d tag %d and wire %d tag %d",ratio,i+1,wires[i].itg,j+1,wires[j].itg); rr_rep++; }
               }
            }
            if (wires[i].rad>0.0) {
               ratio=li/wires[i].rad;
               if (ratio<2.0) { jlr_err++; if (jlr_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"junction segment length/radius = %.3g (<2): wire %d tag %d",ratio,i+1,wires[i].itg); jlr_rep++; } }
               else if (ratio<6.0) { jlr_warn++; if (jlr_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"junction segment length/radius = %.3g (<6): wire %d tag %d",ratio,i+1,wires[i].itg); jlr_rep++; } }
            }
            if (wires[j].rad>0.0) {
               ratio=lj/wires[j].rad;
               if (ratio<2.0) { jlr_err++; if (jlr_rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"junction segment length/radius = %.3g (<2): wire %d tag %d",ratio,j+1,wires[j].itg); jlr_rep++; } }
               else if (ratio<6.0) { jlr_warn++; if (jlr_rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"junction segment length/radius = %.3g (<6): wire %d tag %d",ratio,j+1,wires[j].itg); jlr_rep++; } }
            }
         }
         if (lenratio_cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No junction segment-length ratio warnings found.\n");
         else if (lenratio_cnt>lenratio_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional junction segment-length ratio issue(s) not listed",lenratio_cnt-lenratio_rep);
         if (rr_warn+rr_err==0) append_report(body,sizeof(body),&bodypos,"  OK      No junction radius-ratio warnings/errors found.\n");
         else if (rr_warn+rr_err>rr_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional junction radius-ratio issue(s) not listed",rr_warn+rr_err-rr_rep);
         if (jlr_warn+jlr_err==0) append_report(body,sizeof(body),&bodypos,"  OK      No junction length/radius warnings/errors found.\n");
         else if (jlr_warn+jlr_err>jlr_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional junction length/radius issue(s) not listed",jlr_warn+jlr_err-jlr_rep);
      }
   }

   append_report(body,sizeof(body),&bodypos,"\n5. Surface patch quality\n");
   append_report(body,sizeof(body),&bodypos,"------------------------\n");
   if (numsurfaces<=0) append_report(body,sizeof(body),&bodypos,"  NOTE    No surface patches found.\n");
   {
      int qualcnt=0,area_err=0,area_rep=0;
      double wl=gq_wavelength_m_from_mhz(freqmax);
      for (i=0;i<numsurfaces;i++) {
         Point n[4];
         int np=surface_nodes_for_freqcheck(&surfaces[i],n);
         double area=gq_patch_area(&surfaces[i]);
         double mine=DBL_MAX,maxe=0.0,diagp=0.0,aspect=0.0;
         if (wl>0.0 && area>wl*wl/25.0) {
            area_err++; qualcnt++;
            if (area_rep<20) {
               gq_add(&st,2,body,sizeof(body),&bodypos,"surface patch area too large: patch %d tag %d area=%.6g m^2 > lambda^2/25",i+1,surfaces[i].itg,area);
               area_rep++;
            }
         }
         for (j=0;j<np;j++) {
            double e=point_distance3(n[j],n[(j+1)%np]);
            if (e<mine) mine=e;
            if (e>maxe) maxe=e;
         }
         if (np==4) {
            double d1=point_distance3(n[0],n[2]), d2=point_distance3(n[1],n[3]);
            diagp=(d1>d2)?d1:d2;
         } else if (np==3) diagp=maxe;
         if (mine>0.0 && mine<DBL_MAX) aspect=maxe/mine;
         if (aspect>20.0) {
            qualcnt++;
            gq_add(&st,1,body,sizeof(body),&bodypos,"patch %d tag %d aspect ratio %.3g (>20)",i+1,surfaces[i].itg,aspect);
         } else if (aspect>10.0) {
            qualcnt++;
            gq_add(&st,1,body,sizeof(body),&bodypos,"patch %d tag %d aspect ratio %.3g (>10)",i+1,surfaces[i].itg,aspect);
         }
         if (np==4 && diagp>tol) {
            Point nrm=gq_vec_cross(gq_vec_sub(n[1],n[0]),gq_vec_sub(n[2],n[0]));
            double nl=gq_vec_len(nrm);
            if (nl>tol) {
               double dist=fabs(gq_vec_dot(gq_vec_sub(n[3],n[0]),nrm))/nl;
               double rel=dist/diagp;
               if (rel>1.0e-3) { qualcnt++; gq_add(&st,1,body,sizeof(body),&bodypos,"non-planar quad: patch %d tag %d distance/diagonal %.3g (>1e-3)",i+1,surfaces[i].itg,rel); }
               else if (rel>1.0e-4) { qualcnt++; gq_add(&st,0,body,sizeof(body),&bodypos,"slightly non-planar quad: patch %d tag %d distance/diagonal %.3g",i+1,surfaces[i].itg,rel); }
            }
         }
      }
      if (wl<=0.0 && numsurfaces>0) gq_add(&st,0,body,sizeof(body),&bodypos,"surface patch area wavelength check skipped because no input FR frequency was found");
      if (area_err>area_rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional oversized surface patch area issue(s) not listed",area_err-area_rep);
      if (numsurfaces>0 && qualcnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No surface patch quality warnings/errors found.\n");
   }

   append_report(body,sizeof(body),&bodypos,"\n6. Wire-surface and surface topology\n");
   append_report(body,sizeof(body),&bodypos,"------------------------------------\n");
   append_report(body,sizeof(body),&bodypos,"  These checks are conservative. Shared patch edges and exact wire junctions are not reported.\n");
   {
      int cnt=0,rep=0;
      long long pairs=(long long)numwires*(long long)numsurfaces;
      if (pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"wire-surface intersection scan skipped for %d wires and %d patches (%lld pairs); design is too large for brute-force check",numwires,numsurfaces,pairs);
      } else {
         for (i=0;i<numwires;i++) for (j=0;j<numsurfaces;j++) {
            Point hit;
            double t;
            if (gq_wire_intersects_patch_interior(&wires[i],&surfaces[j],tol,&hit,&t)) {
               cnt++;
               if (rep<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,
                     "wire-surface intersection through patch interior: wire %d tag %d and patch %d tag %d at wire t=%.4g",
                     i+1,wires[i].itg,j+1,surfaces[j].itg,t);
                  rep++;
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No wire-surface interior intersections found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional wire-surface intersection(s) not listed",cnt-rep);
      }
   }
   {
      int cnt=0,rep=0;
      long long pairs=(long long)numsurfaces*(long long)(numsurfaces-1)/2LL;
      if (pairs>2000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"coplanar patch-overlap scan skipped for %d patches (%lld pairs); design is too large for brute-force check",numsurfaces,pairs);
      } else {
         for (i=0;i<numsurfaces;i++) for (j=i+1;j<numsurfaces;j++) {
            if (gq_patch_coplanar_overlap(&surfaces[i],&surfaces[j],tol)) {
               cnt++;
               if (rep<20) {
                  gq_add(&st,1,body,sizeof(body),&bodypos,
                     "coplanar patch overlap/crossing: patch %d tag %d and patch %d tag %d",
                     i+1,surfaces[i].itg,j+1,surfaces[j].itg);
                  rep++;
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No coplanar patch overlaps/crossings found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional coplanar patch overlap(s) not listed",cnt-rep);
      }
   }
   {
      int cnt=0,rep=0;
      long long pairs=(long long)numsurfaces*(long long)(numsurfaces-1)*16LL;
      if (pairs>3000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"surface T-junction scan skipped for %d patches; design is too large for brute-force check",numsurfaces);
      } else {
         for (i=0;i<numsurfaces;i++) {
            Point vi[4]; int ni=surface_nodes_for_freqcheck(&surfaces[i],vi), iv;
            for (iv=0;iv<ni;iv++) for (j=0;j<numsurfaces;j++) if (j!=i) {
               Point vj[4]; int nj=surface_nodes_for_freqcheck(&surfaces[j],vj), ej;
               if (gq_point_same_as_any_patch_vertex(vi[iv],vj,nj,tol)) continue;
               for (ej=0;ej<nj;ej++) {
                  double t,d=gq_point_segment_distance(vi[iv],vj[ej],vj[(ej+1)%nj],&t);
                  if (d<=tol && t>1e-7 && t<1.0-1e-7) {
                     cnt++;
                     if (rep<20) {
                        gq_add(&st,1,body,sizeof(body),&bodypos,
                           "surface T-junction: patch %d tag %d vertex %d lies on edge %d of patch %d tag %d",
                           i+1,surfaces[i].itg,iv+1,ej+1,j+1,surfaces[j].itg);
                        rep++;
                     }
                  }
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No surface T-junctions found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional surface T-junction(s) not listed",cnt-rep);
      }
   }
   {
      int cnt=0,rep=0;
      int total_edges=0;
      for (i=0;i<numsurfaces;i++) total_edges += surface_nodes_for_freqcheck(&surfaces[i],(Point[4]){{0,0,0},{0,0,0},{0,0,0},{0,0,0}});
      if ((long long)total_edges*(long long)total_edges>5000000LL) {
         gq_add(&st,0,body,sizeof(body),&bodypos,"non-manifold edge scan skipped for %d patch edges; design is too large for brute-force check",total_edges);
      } else {
         for (i=0;i<numsurfaces;i++) {
            Point ni[4]; int ni_count=surface_nodes_for_freqcheck(&surfaces[i],ni), ei;
            for (ei=0;ei<ni_count;ei++) {
               int owners=0;
               int k;
               if (i>0 || ei>0) {
                  int seen=0;
                  for (j=0;j<i && !seen;j++) {
                     Point nj[4]; int njc=surface_nodes_for_freqcheck(&surfaces[j],nj), ej;
                     for (ej=0;ej<njc;ej++) {
                        if (gq_wire_endpoint_order(ni[ei],ni[(ei+1)%ni_count],nj[ej],nj[(ej+1)%njc],tol)) { seen=1; break; }
                     }
                  }
                  for (k=0;k<ei && !seen;k++) {
                     if (gq_wire_endpoint_order(ni[ei],ni[(ei+1)%ni_count],ni[k],ni[(k+1)%ni_count],tol)) seen=1;
                  }
                  if (seen) continue;
               }
               for (j=0;j<numsurfaces;j++) {
                  Point nj[4]; int njc=surface_nodes_for_freqcheck(&surfaces[j],nj), ej;
                  for (ej=0;ej<njc;ej++) {
                     if (gq_wire_endpoint_order(ni[ei],ni[(ei+1)%ni_count],nj[ej],nj[(ej+1)%njc],tol)) owners++;
                  }
               }
               if (owners>2) {
                  cnt++;
                  if (rep<20) {
                     gq_add(&st,1,body,sizeof(body),&bodypos,
                        "non-manifold patch edge: patch %d tag %d edge %d is shared by %d patches",
                        i+1,surfaces[i].itg,ei+1,owners);
                     rep++;
                  }
               }
            }
         }
         if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No non-manifold patch edges found.\n");
         else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional non-manifold patch edge(s) not listed",cnt-rep);
      }
   }

   append_report(body,sizeof(body),&bodypos,"\n7. Source/load placement\n");
   append_report(body,sizeof(body),&bodypos,"------------------------\n");
   {
      int cnt=0,rep=0;
      for (i=0;i<numexcis;i++) {
         if (excis[i].is_surface) {
            if (!excis[i].surf) {
               cnt++;
               if (rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"EX source %d references an invalid surface patch",i+1); rep++; }
            } else if (excis[i].edge<1 || excis[i].edge>4) {
               cnt++;
               if (rep<20) { gq_add(&st,1,body,sizeof(body),&bodypos,"EX source %d on patch tag %d has suspicious edge number %d",i+1,excis[i].surf->itg,excis[i].edge); rep++; }
            }
         } else {
            int ns;
            if (!excis[i].wire) {
               cnt++;
               if (rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"EX source %d references an invalid wire/segment",i+1); rep++; }
            } else {
               ns=(excis[i].wire->ns>0)?excis[i].wire->ns:1;
               if (excis[i].seg<1 || excis[i].seg>ns) {
                  cnt++;
                  if (rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"EX source %d references tag %d segment %d outside 1..%d",i+1,excis[i].wire->itg,excis[i].seg,ns); rep++; }
               }
            }
         }
      }
      for (i=0;i<numloads;i++) {
         int ns;
         if (!loads[i].wire) {
            cnt++;
            if (rep<20) { gq_add(&st,2,body,sizeof(body),&bodypos,"LD load %d references an invalid wire/segment",i+1); rep++; }
            continue;
         }
         ns=(loads[i].wire->ns>0)?loads[i].wire->ns:1;
         if (loads[i].firstseg<1 || loads[i].lastseg<loads[i].firstseg || loads[i].lastseg>ns) {
            cnt++;
            if (rep<20) {
               gq_add(&st,2,body,sizeof(body),&bodypos,"LD load %d references tag %d segment range %d..%d outside 1..%d",i+1,loads[i].wire->itg,loads[i].firstseg,loads[i].lastseg,ns);
               rep++;
            }
         }
      }
      if (cnt==0) append_report(body,sizeof(body),&bodypos,"  OK      No EX/LD source/load placement reference errors found.\n");
      else if (cnt>rep) gq_add(&st,0,body,sizeof(body),&bodypos,"%d additional EX/LD reference issue(s) not listed",cnt-rep);
      if (numexcis==0) gq_add(&st,0,body,sizeof(body),&bodypos,"no EX sources found in currently loaded input geometry");
   }

   append_report(body,sizeof(body),&bodypos,"\n8. Frequency-related consistency\n");
   append_report(body,sizeof(body),&bodypos,"--------------------------------\n");
   format_freq_mhz(tmp,sizeof(tmp),freqmax);
   format_freq_mhz(tmp2,sizeof(tmp2),overall10);
   append_report(body,sizeof(body),&bodypos,"  Max FR frequency in input      = %s\n",tmp);
   append_report(body,sizeof(body),&bodypos,"  Overall lambda/10 estimate     = %s\n",tmp2);
   if (overall10<=0.0) {
      gq_add(&st,0,body,sizeof(body),&bodypos,"no wire/surface frequency estimate available");
   } else if (freqmax<=0.0) {
      gq_add(&st,0,body,sizeof(body),&bodypos,"no FR frequency was found in the input file; compare intended frequency manually");
   } else if (freqmax>overall10) {
      gq_add(&st,1,body,sizeof(body),&bodypos,"input FR max frequency exceeds lambda/10 geometry estimate");
   } else {
      append_report(body,sizeof(body),&bodypos,"  OK      Input FR max frequency is within the lambda/10 geometry estimate.\n");
   }

   append_report(report,sizeof(report),&pos,"Geometry Quality Check\n");
   append_report(report,sizeof(report),&pos,"======================\n\n");
   append_report(report,sizeof(report),&pos,"Summary\n");
   append_report(report,sizeof(report),&pos,"-------\n");
   append_report(report,sizeof(report),&pos,"  Errors   : %d\n",st.errors);
   append_report(report,sizeof(report),&pos,"  Warnings : %d\n",st.warnings);
   append_report(report,sizeof(report),&pos,"  Notes    : %d\n",st.notes);
   if (st.errors>0) append_report(report,sizeof(report),&pos,"  Status   : CRITICAL - fix errors before trusting the model\n\n");
   else if (st.warnings>0) append_report(report,sizeof(report),&pos,"  Status   : NEEDS ATTENTION - review warnings before trusting final results\n\n");
   else append_report(report,sizeof(report),&pos,"  Status   : OK - no reported geometry errors or warnings\n\n");
   append_report(report,sizeof(report),&pos,"Severity meaning\n");
   append_report(report,sizeof(report),&pos,"----------------\n");
   append_report(report,sizeof(report),&pos,"  ERROR   : likely invalid geometry or NEC reference; should be corrected.\n");
   append_report(report,sizeof(report),&pos,"  WARNING : geometry may run, but accuracy or intended connectivity should be reviewed.\n");
   append_report(report,sizeof(report),&pos,"  NOTE    : information, skipped expensive scan, or diagnostic context.\n\n");
   append_report(report,sizeof(report),&pos,"%s",body);

   dlg=gtk_dialog_new_with_buttons("Geometry Quality Check",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Close",GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_default_size(GTK_WINDOW(dlg),760,560);
   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   tv=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv),GTK_WRAP_NONE);
   tb=gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
   gtk_text_buffer_set_text(tb,report,-1);
   gtk_container_add(GTK_CONTAINER(scr),tv);
   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(dlg)->vbox),scr,TRUE,TRUE,8);
   g_signal_connect(dlg,"response",G_CALLBACK(gtk_widget_destroy),NULL);
   gtk_widget_show_all(dlg);
}

static void update_peel_row_visibility(void);
static void refresh_swap_controls(void);
static void refresh_nf1d_controls(void);
static int get_available_vi_sources(void);
static void rebuild_vi_source_menu(void);
static void apply_menu_bg_from_button(GtkWidget *menu,GtkWidget *button);
void cmd_setvisource_idx(GtkWidget *w, gpointer data);
static void update_all_window_titles(void);
static const char *design_title_name(void);
static void sync_settings_dialog_controls(void);
static void update_extended_menu_visibility(void);
static void load_settings_ini_if_present(void);
static void cmd_save_settings_ini(GtkWidget *w,gpointer data);
static void trim_line(char *s);
void apply_bgmode_colors(void);

static char *self_exe_path_dup(void);
static char *dir_name_dup(const char *path);
static char *base_name_dup(const char *path);
static void delete_old_simulation_files_for_nec(const char *nec);
static int selected_solver_family(void);
static char *join_path_dup(const char *a,const char *b);
static int count_parallel_finished_jobs(const char *nec);
static void rename_snp_outputs_to_original_base(const char *tmpnec,const char *orig_nec);
static void rename_snp_outputs_to_sweep_base(const char *tmpnec,const char *orig_nec,const char *var,const char *value);
static void current_table_select_at_screen(double sx,double sy);
static int current_index_from_wire_elem(int elem);
static void update_current_table_dialog(void);
static void mesh_info_select_at_screen(double sx,double sy);
static double point_line_dist2(double px,double py,double ax,double ay,double bx,double by);

static GtkWidget *mesh_info_dialog_widget=NULL;
static GtkWidget *mesh_info_text_widget=NULL;

static void strip_extension_inplace(char *s)
{
   char *dot;
   if (!s) return;
   dot=strrchr(s,'.');
   if (dot) *dot=0;
}

static int is_touchstone_name_for_base(const char *name,const char *base)
{
   const char *p,*ext;
   size_t blen;
   if (!name || !base || !*base) return 0;
   blen=strlen(base);
   if (strncmp(name,base,blen)!=0) return 0;
   p=name+blen;
   if (*p=='_') {
      if (strncmp(p,"_inter",6)==0) p+=6;
      else return 0;
   }
   ext=strrchr(p,'.');
   if (!ext) ext=p;
   if (ext[0]!='.') return 0;
   if (tolower((unsigned char)ext[1])!='s') return 0;
   if (!isdigit((unsigned char)ext[2])) return 0;
   if (tolower((unsigned char)ext[3])!='p') return 0;
   return ext[4]==0;
}

static void rename_snp_outputs_to_original_base(const char *tmpnec,const char *orig_nec)
{
   char *dir=NULL,*tmpbase=NULL,*origbase=NULL;
   DIR *d;
   struct dirent *de;

   if (!tmpnec || !orig_nec) return;
   dir=dir_name_dup(orig_nec);
   tmpbase=base_name_dup(tmpnec);
   origbase=base_name_dup(orig_nec);
   strip_extension_inplace(tmpbase);
   strip_extension_inplace(origbase);

   d=opendir(dir);
   if (!d) { free(dir); free(tmpbase); free(origbase); return; }

   while ((de=readdir(d))!=NULL) {
      char *src,*dst,*suffix,*dstpath;
      size_t n;
      if (!is_touchstone_name_for_base(de->d_name,tmpbase)) continue;
      suffix=de->d_name+strlen(tmpbase);
      n=strlen(origbase)+strlen(suffix)+1;
      dst=mymalloc(n);
      snprintf(dst,n,"%s%s",origbase,suffix);
      src=join_path_dup(dir,de->d_name);
      dstpath=join_path_dup(dir,dst);
      rename(src,dstpath);
      free(dstpath);
      free(src);
      free(dst);
   }
   closedir(d);
   free(dir); free(tmpbase); free(origbase);
}

static char *sweep_sparam_stem_from_nec_dup(const char *nec,const char *var,const char *value)
{
   char *p,*dot,*safe;
   int i;
   safe=mymalloc(strlen(value)+1);
   strcpy(safe,value);
   for (i=0; safe[i]; i++) if (safe[i]=='/' || safe[i]=='\\' || isspace((unsigned char)safe[i])) safe[i]='_';
   p=mymalloc(strlen(nec)+strlen(var)+strlen(safe)+16);
   strcpy(p,nec);
   dot=strrchr(p,'.');
   if (dot && !strcasecmp(dot,".nec")) *dot=0;
   sprintf(p+strlen(p),"&%s=%s",var,safe);
   free(safe);
   return p;
}

static void rename_snp_outputs_to_sweep_base(const char *tmpnec,const char *orig_nec,const char *var,const char *value)
{
   char *dir=NULL,*tmpbase=NULL,*targetstem=NULL,*targetbase=NULL;
   DIR *d;
   struct dirent *de;
   if (!tmpnec || !orig_nec || !var || !value) return;
   dir=dir_name_dup(orig_nec);
   tmpbase=base_name_dup(tmpnec);
   strip_extension_inplace(tmpbase);
   targetstem=sweep_sparam_stem_from_nec_dup(orig_nec,var,value);
   targetbase=base_name_dup(targetstem);
   d=opendir(dir);
   if (!d) { free(dir); free(tmpbase); free(targetstem); free(targetbase); return; }
   while ((de=readdir(d))!=NULL) {
      char *src,*dst,*suffix,*dstpath;
      size_t n;
      if (!is_touchstone_name_for_base(de->d_name,tmpbase)) continue;
      suffix=de->d_name+strlen(tmpbase);
      n=strlen(targetbase)+strlen(suffix)+1;
      dst=mymalloc(n);
      snprintf(dst,n,"%s%s",targetbase,suffix);
      src=join_path_dup(dir,de->d_name);
      dstpath=join_path_dup(dir,dst);
      rename(src,dstpath);
      free(dstpath); free(src); free(dst);
   }
   closedir(d);
   free(dir); free(tmpbase); free(targetstem); free(targetbase);
}


/* Embedded import converters: compiled and linked into gefans. */
extern int stl2nec5_cli_main(int argc, char **argv);
extern int gmsh2nec5_cli_main(int argc, char **argv);

/* Internal NEC file editor globals.  These must be visible to the card-builder
   callbacks, which are defined before the editor window constructor below. */
static GtkWidget *edit_win=NULL;
static GtkWidget *edit_text_view=NULL;
static GtkWidget *edit_file_label=NULL;
static char *edit_filename=NULL;

int redraw2=1;       /* flag which signifies need for redrawing of frequency plots; extra for speedup: if it ==2, then only the vgain plot needs to be redrawn */
static GtkWidget *swap_var_button=NULL;
static GtkWidget *swap_freq_menu=NULL;
static GtkWidget *swap_out_menu=NULL;
static GtkWidget *sim_results_notebook=NULL;
static GtkWidget *sim_nec_controls=NULL;
static GtkWidget *sim_sparam_controls=NULL;
static GtkWidget *nf1d_button_widget=NULL;
static GtkWidget *nf1d_field_menu_widget=NULL;
static GtkWidget *nf1d_log_button_widget=NULL;
static double zoom3=ini_zoom;
static double trx3=ini_trx, try3=ini_try;
static double phi3=ini_phi, theta3=ini_theta, roll3=0.0;
int redraw3=1;       /* flag which signifies need for redrawing of radiation-pattern window */
static int redraw1_pixmap_dirty=0;  /* recreate main backing pixmap at safe redraw boundary */
static int main_initial_fit_pending=0; /* fit new geometry after the main window has its real size */
static int redraw2_pixmap_dirty=1;  /* recreate Sim Results backing pixmap at safe redraw boundary */
static int redraw3_pixmap_dirty=1;  /* recreate radiation backing pixmap at safe redraw boundary */
static int drawing3_in_progress=0;  /* avoid destroying radiation pixmap from configure events during draw */
int animbusy=0;      /* flag to indicate that we're still busy processing the previous animation picture, to slow down the animation sufficiently on slow machines and/or complicated models */

double old_animfreq=0;   /* storage for animation frequency when animation is temporarily suspended using the 'z' key */

static void stop_animation_before_reload_or_open(void)
{
   /* Hard barrier before any operation that can replace output/current data.
      Do not leave the viewer in a current/animation draw path while geometry or
      output buffers are being rebuilt. */
   animbusy=0;
   animphase=0.0;
   old_animfreq=0.0;
   if (structplot==SPanim || structplot==SPcurrents) {
      if (vbox1 && gdraw1 && (botrow_anim || botrow_curr)) apply_structplot_selection(SPwires,-1);
      else structplot=SPwires;
   }
   if (botrow_anim) gtk_widget_hide(botrow_anim);
   if (botrow_curr) gtk_widget_hide(botrow_curr);
   redraw=1;
   redraw3=1;
}


static void force_clean_reload_after_simulation(const char *nec)
{
   /* A solver run replaces the .out file while GEFANS is already holding
      patch-current / surface-current draw state.  For NL/patch models this
      must be treated like a fresh program load, even when the NEC filename is
      the same, otherwise the first current animation after Run Sim can use
      stale backing pixmaps/current display state and appear monochrome or hang.
      Keep this limited to the post-simulation reload path. */
   if (!nec || !*nec) return;
   stop_animation_before_reload_or_open();
   reset_view_state_for_new_design();
   redraw1_pixmap_dirty=1;
   redraw3_pixmap_dirty=1;
   if (gbackg) { gdk_pixmap_unref(gbackg); gbackg=NULL; }
   if (gbackg3) { gdk_pixmap_unref(gbackg3); gbackg3=NULL; }
   load_selected_files(nec,NULL);
   sparam_mark_dirty();
   stop_animation_before_reload_or_open();
   if (rp_index>=0 && rp_index<numneco && (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf))
      process_nec_output(neco+rp_index);
   calcproj();
   calc_vgain();
   update_peel_row_visibility();
   update_all_window_titles();
   refresh_swap_controls();
   refresh_parametric_variables();
   redraw=1;
   redraw2=1;
   redraw3=1;
}

void reset_view_state_for_new_design(void)
{
   /* Opening a different design must not inherit the previous model's
      zoom/translation/orientation or front-peel threshold.  In particular,
      a deeply zoomed wire model followed by an NL/surface model could leave
      front peeling active and show only a thin slice of the new surface mesh. */
   zoom=ini_zoom;
   trx=ini_trx;
   try=ini_try;
   phi=ini_phi;
   theta=ini_theta;
   roll=0.0;

   zoom3=ini_zoom;
   trx3=ini_trx;
   try3=ini_try;
   phi3=ini_phi;
   theta3=ini_theta;
   roll3=0.0;

   peel_zoom_start=8.3;
   if (peel_zoom_adj_global) gtk_adjustment_set_value(peel_zoom_adj_global, peel_zoom_start);

   scaleplot=0;
   quick=0;
   dragging=0;
   main_initial_fit_pending=1;

   /* Do not carry a paused/busy animation state from the previous design.
      This matters when switching between a wire antenna and an NL/surface
      model without restarting GEFANS. */
   animbusy=0;
   animphase=0.0;
   old_animfreq=0.0;

   redraw=1;
   redraw2=1;
   redraw3=1;
   redraw1_pixmap_dirty=1;
   redraw3_pixmap_dirty=1;
   calcproj();
}

Outdev *out=NULL;

static void set_gefans_window_icon(GtkWidget *win)
{
#ifdef GEFANS_DISABLE_XPM_WINDOW_ICON
   /* MSYS2/UCRT64 GTK2/GdkPixbuf can crash during early XPM pixbuf icon
      registration with "cannot register existing type 'GdkPixbuf'".
      Keep the existing icon path for MINGW64/MXE/Linux, but allow UCRT64
      builds to disable only this non-essential decoration safely. */
   (void)win;
#else
   static GdkPixbuf *pixbuf=NULL;
   static int default_set=0;

   if (!win) return;
   if (!pixbuf)
      pixbuf = gdk_pixbuf_new_from_xpm_data(icon_xpm);
   if (!pixbuf) return;

   if (!default_set) {
      gtk_window_set_default_icon(pixbuf);
      default_set=1;
   }
   gtk_window_set_icon(GTK_WINDOW(win), pixbuf);
#endif
}


static const char *design_title_name(void)
{
   const char *p, *b;
   static char buf[256];
   size_t n;

   if (!inputfilename || !*inputfilename) return "untitled";
   b=strrchr(inputfilename,'/');
   p=strrchr(inputfilename,'\\');
   if (p && (!b || p>b)) b=p;
   b = b ? b+1 : inputfilename;
   n=strlen(b);
   if (n>=4 && (!strcasecmp(b+n-4,".nec") || !strcasecmp(b+n-4,".out"))) n-=4;
   if (n>=sizeof(buf)) n=sizeof(buf)-1;
   memcpy(buf,b,n);
   buf[n]=0;
   return buf[0] ? buf : "untitled";
}

static void set_window_title_with_design(GtkWidget *win,const char *prefix)
{
   char title[512];
   if (!win) return;
   if (!prefix || !*prefix)
      snprintf(title,sizeof(title),"GEFANS %s - %s",VERSION,design_title_name());
   else
      snprintf(title,sizeof(title),"GEFANS %s - %s - %s",VERSION,prefix,design_title_name());
   gtk_window_set_title(GTK_WINDOW(win),title);
}

static void update_all_window_titles(void)
{
   set_window_title_with_design(win1_widget,NULL);
   set_window_title_with_design(win2_widget,"Sim Results");
   set_window_title_with_design(win3_widget,"Radiation Pattern");
}

static GtkWidget *active_gdraw=NULL;
static GdkGC *active_ggc=NULL;
static GdkPixmap *active_gbackg=NULL;
static int active_winsizex=0,active_winsizey=0;

static void set_active_draw_context(GtkWidget **gdraw_slot,GdkGC **ggc_slot,GdkPixmap **gbackg_slot,int *sx,int *sy)
{
   active_gdraw=gdraw1;
   active_ggc=ggc;
   active_gbackg=gbackg;
   active_winsizex=winsizex;
   active_winsizey=winsizey;

   gdraw1=*gdraw_slot;
   ggc=*ggc_slot;
   gbackg=*gbackg_slot;
   winsizex=*sx;
   winsizey=*sy;
}

static void restore_active_draw_context(GtkWidget **gdraw_slot,GdkGC **ggc_slot,GdkPixmap **gbackg_slot,int *sx,int *sy)
{
   *gdraw_slot=gdraw1;
   *ggc_slot=ggc;
   *gbackg_slot=gbackg;
   *sx=winsizex;
   *sy=winsizey;

   gdraw1=active_gdraw;
   ggc=active_ggc;
   gbackg=active_gbackg;
   winsizex=active_winsizex;
   winsizey=active_winsizey;
}

static void activate_radiation_view(double *save_zoom,double *save_trx,double *save_try,double *save_phi,double *save_theta,double *save_roll)
{
   *save_zoom=zoom;
   *save_trx=trx;
   *save_try=try;
   *save_phi=phi;
   *save_theta=theta;
   *save_roll=roll;
   zoom=zoom3;
   trx=trx3;
   try=try3;
   phi=phi3;
   theta=theta3;
   roll=roll3;
}

static void restore_radiation_view(double save_zoom,double save_trx,double save_try,double save_phi,double save_theta,double save_roll)
{
   zoom3=zoom;
   trx3=trx;
   try3=try;
   phi3=phi;
   theta3=theta;
   roll3=roll;
   zoom=save_zoom;
   trx=save_trx;
   try=save_try;
   phi=save_phi;
   theta=save_theta;
   roll=save_roll;
}

static void calc_vgain_from_radiation_view(void)
{
   double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;
   if (!(win3_widget && GTK_WIDGET_VISIBLE(win3_widget))) return;
   activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
   calc_vgain();
   restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);
}

static void request_vgain_plot_refresh(void)
{
   if (sim_results_tab==0 && plot2_vgain) {
      /* Use a full Sim Results redraw.  The old vgain-only redraw could clear
         or partially repaint the tab while the main structure window was being
         zoomed, leaving the Sim Results pixmap in a stale/no-data state until
         the user clicked inside it. */
      redraw2=1;
   }
}


static void redraw_main_window(void)
{
   int saved_gainplot=gainplot;

   if (!gdraw1 || !gdraw1->window) return;
   if (winsizex<=0 || winsizey<=0) return;

   /* Rebuild the backing pixmap only at a redraw boundary.  Destroying it
      directly from configure_event can race with draw_all(), because draw_all
      periodically lets GTK process pending events.  That race produced
      GDK_IS_DRAWABLE criticals and a black main window after editor reloads. */
   if (redraw1_pixmap_dirty || !gbackg) {
      if (gbackg) gdk_pixmap_unref(gbackg);
      gbackg=gdk_pixmap_new(gdraw1->window,winsizex,winsizey,
                            gdk_drawable_get_depth(gdraw1->window));
      redraw1_pixmap_dirty=0;
   }
   if (!gbackg) return;

   set_active_draw_context(&gdraw1,&ggc,&gbackg,&winsizex,&winsizey);
   if (main_initial_fit_pending && (numwires+numsurfaces)>0) {
      if (fit_structure_to_window(0.86)) main_initial_fit_pending=0;
   }
   calcproj();
   gainplot=GPnone;
   out=&outX;
#ifdef _WIN32
   /* v1.97: avoid structure-window flicker during rotate on GTK2/Win32.
      draw_all(1) can abort a frame when Pending() sees queued mouse-motion
      events, but it still calls X_Complete(), which blits a partially drawn
      backing pixmap to the visible window.  During interactive rotate this
      appears as brief missing faces/edges.  Complete each main-window frame
      on Win32, as already done for the RP window; large models still use the
      quick preview path to keep the frame cost bounded while dragging. */
   draw_all(0);
#else
   draw_all(1);
#endif
   gainplot=saved_gainplot;
   restore_active_draw_context(&gdraw1,&ggc,&gbackg,&winsizex,&winsizey);
   calcproj();
}

static void redraw_radiation_window(void)
{
   int saved_structplot=structplot;
   double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;

   if (!gdraw3 || !gdraw3->window) return;
   if (winsize3x<=0 || winsize3y<=0) return;

   if (redraw3_pixmap_dirty || !gbackg3) {
      if (gbackg3) gdk_pixmap_unref(gbackg3);
      gbackg3=gdk_pixmap_new(gdraw3->window,winsize3x,winsize3y,gdk_drawable_get_depth(gdraw3->window));
      redraw3_pixmap_dirty=0;
   }
   if (!gbackg3) return;

   drawing3_in_progress=1;
   set_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
   activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
   /* Keep the status line in the radiation-pattern window in sync with the
      current radiation view direction. calc_vgain() works from the active
      phi/theta globals, so compute it while the radiation view is active,
      draw the window, then restore the main-view values afterwards. */
   calc_vgain();
   calcproj();
   structplot=SPnone;
   out=&outX;
   /* v1.45 buildprep58: complete each Radiation Pattern frame once started.
      draw_all(1) may call Pending() and abort mid-frame while mouse-motion
      events are still queued; on Win32/GTK2 this can show a brief flicker/jump
      during Far Field and Near Field rotation.  The main and Sim Results
      windows keep their interruptible redraw paths. */
   draw_all(0);
   structplot=saved_structplot;
   restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);
   restore_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
   calcproj();
   /* Keep neco_vgain tied to the Radiation Pattern view.  Do not call
      calc_vgain() after restoring the main-window view, otherwise the Sim
      Results vgain plot uses the wrong viewer direction. */
   drawing3_in_progress=0;
}

static void draw_all3(int ie)
{
   int saved_structplot=structplot;
   double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;

   set_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
   activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
   calc_vgain();
   calcproj();
   structplot=SPnone;
   draw_all(ie);
   structplot=saved_structplot;
   restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);
   restore_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
   calcproj();
}

static void redraw_sim_window(int onlyvgain)
{
   if (!gdraw2 || !gdraw2->window) return;
   if (win2sizex<=0 || win2sizey<=0) return;

   if (redraw2_pixmap_dirty || !gbackg2) {
      if (gbackg2) gdk_pixmap_unref(gbackg2);
      gbackg2=gdk_pixmap_new(gdraw2->window,win2sizex,win2sizey,
                             gdk_drawable_get_depth(gdraw2->window));
      redraw2_pixmap_dirty=0;
   }
   if (!gbackg2) return;

   if (sim_results_tab==0 && plot2_vgain && win3_widget && GTK_WIDGET_VISIBLE(win3_widget))
      calc_vgain_from_radiation_view();

   out=&outX2;
   draw_all2(onlyvgain);
}

/* color values for several items: */
GdkColor col[NC];
GdkColor gcol[NC];


/* -------------------- X windows stuff: drawing ---------------------------------------- */

void X_SetLineAttributes(unsigned int a,int b,int c,int d)
{
   if (!ggc) return;
   gdk_gc_set_line_attributes(ggc, a,b,c,d);
}

void X_DrawLine(double a,double b,double c,double d)
{
#if 0
   if (a>32000 || a<-32000 
      || b>32000 || b<-32000 
      || c>32000 || c<-32000 
      || d>32000 || d<-32000 
      )
#endif
   if (a>winsizex || a<0 
      || b>winsizey || b<0 
      || c>winsizex || c<0 
      || d>winsizey || d<0 
      ) 
      {
      /* clipping is needed, otherwise we run into problems when feeding these extremely large coordinates to the X server; apparently, the X11 protocol uses only 16 bits for the coordinates */
      double h;

      if (a>winsizex && c>winsizex) return;
      if (a<0 && c<0) return;
      if (b>winsizey && d>winsizey) return;
      if (b<0 && d<0) return;

      if (c<a) { h=a; a=c; c=h; h=b; b=d; d=h; }
      if (a<0) {
         b -= (d-b)*a/(c-a);
         a=0;
      }
      if (c>winsizex) {
         d -= (d-b)*(c-winsizex)/(c-a);
         c=winsizex;
      }

      if (d<b) { h=a; a=c; c=h; h=b; b=d; d=h; }
      if (b<0) {
         a -= (c-a)*b/(d-b);
         b=0;
      }
      if (d>winsizey) {
         c -= (c-a)*(d-winsizey)/(d-b);
         d=winsizey;
      }
   }
   if (!gbackg || !ggc) return;
   gdk_draw_line(gbackg,ggc,(int)(a+0.5),(int)(b+0.5),(int)(c+0.5),(int)(d+0.5));
}

void X_FillPolygon(Point2D *p,int n)
{
   GdkPoint gp[8];
   int i;
   if (n>8) n=8;
   for (i=0;i<n;i++) {
      gp[i].x=(int)(p[i].x+0.5);
      gp[i].y=(int)(p[i].y+0.5);
   }
   if (!gbackg || !ggc) return;
   gdk_draw_polygon(gbackg,ggc,TRUE,gp,n);
}

void X_SetForeground(GdkColor *xc)
{
   if (!ggc) return;
   gdk_gc_set_foreground(ggc,xc);
}

void X_ClearWindow()
{
   X_SetForeground(&c_bg);
   if (!gbackg || !ggc) return;
   gdk_draw_rectangle(gbackg,ggc,TRUE,0,0,winsizex,winsizey);
}


#ifdef _WIN32
/* v2.84: Windows GTK2/UCRT/MINGW can render the old GdkFont overlay text
   much larger than Linux.  Use compact Pango overlay fonts for the 3D/RP/NF
   drawing windows on Win32 only.  Do not change GTK widget/menu fonts. */
static int win32_plot_pango_points(int variant)
{
   int pts;
   if (variant < 0) pts = 7;
   else if (variant > 0) pts = 9;
   else pts = 8;
   return pts;
}

static void X_DrawStringPango(double a,double b,char *s,double d,double e,int variant,int bold)
{
   PangoLayout *layout;
   PangoFontDescription *desc;
   char fontspec[64];
   int tw=0, th=0;
   int x, y;

   if (!gbackg || !ggc || !gdraw1 || !s) return;

   layout = gtk_widget_create_pango_layout(gdraw1, s);
   if (!layout) return;

   snprintf(fontspec,sizeof(fontspec),"Sans %d", win32_plot_pango_points(variant));
   desc = pango_font_description_from_string(fontspec);
   if (desc) {
      if (bold) pango_font_description_set_weight(desc, PANGO_WEIGHT_BOLD);
      pango_layout_set_font_description(layout, desc);
      pango_font_description_free(desc);
   }

   pango_layout_get_pixel_size(layout, &tw, &th);
   if (d>0) a -= d*tw;
   if (e>0) b += e*th;
   y = (int)(b - th + 0.5);
   x = (int)(a + 0.5);
   gdk_draw_layout(gbackg, ggc, x, y, layout);
   g_object_unref(layout);
}
#endif

void X_DrawString(double a,double b,char *s,double d,double e)    /* draw string */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,0,0);
#else
   if (!gbackg || !ggc || !gfont || !s) return;
   if (d>0) a-=d*gdk_string_width(gfont,s);
   b += -gfont->descent + e*(gfont->descent+gfont->ascent);
   gdk_draw_string(gbackg,gfont,ggc,(int)(a+0.5),(int)(b+0.5),s);
#endif
}

void X_DrawStringBold(double a,double b,char *s,double d,double e)    /* pseudo-bold normal-size string */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,0,1);
#else
   X_DrawString(a,b,s,d,e);
   X_DrawString(a+1,b,s,d,e);
#endif
}

void X_DrawStringSmall(double a,double b,char *s,double d,double e)    /* draw string using a smaller font when available */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,-1,0);
#else
   GdkFont *f = gfont_small ? gfont_small : gfont;
   if (!gbackg || !ggc || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg,f,ggc,(int)(a+0.5),(int)(b+0.5),s);
#endif
}

void X_DrawStringSmallBold(double a,double b,char *s,double d,double e)    /* pseudo-bold small string */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,-1,1);
#else
   X_DrawStringSmall(a,b,s,d,e);
   X_DrawStringSmall(a+1,b,s,d,e);
#endif
}

#ifndef _WIN32
static void X_DrawStringFont(GdkFont *f,double a,double b,char *s,double d,double e)
{
   if (!gbackg || !ggc || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg,f,ggc,(int)(a+0.5),(int)(b+0.5),s);
}
#endif

void X_DrawStringMedBold(double a,double b,char *s,double d,double e)    /* pseudo-bold medium-size string, about 1.2x normal */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,0,1);
#else
   GdkFont *f = gfont_med ? gfont_med : gfont;
   X_DrawStringFont(f,a,b,s,d,e);
   X_DrawStringFont(f,a+1,b,s,d,e);
#endif
}

void X_DrawStringLarge(double a,double b,char *s,double d,double e)    /* draw string using a larger font when available */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,1,0);
#else
   GdkFont *f = gfont_large ? gfont_large : gfont;
   if (!gbackg || !ggc || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg,f,ggc,(int)(a+0.5),(int)(b+0.5),s);
#endif
}

void X_DrawStringLargeBold(double a,double b,char *s,double d,double e)    /* pseudo-bold large string */
{
#ifdef _WIN32
   X_DrawStringPango(a,b,s,d,e,1,1);
#else
   X_DrawStringLarge(a,b,s,d,e);
   X_DrawStringLarge(a+1,b,s,d,e);
#endif
}


void X_Complete(void)
{
   /* v1.92: main-structure redraw now uses an explicit offscreen-to-window
      blit.  The previous gdk_window_set_back_pixmap()+gdk_window_clear() path
      could flicker on GTK2/Win32 during mouse rotation because the window was
      visibly cleared/repainted by the backend.  All geometry is still rendered
      into gbackg first; the visible window receives one final copy only. */
   if (!gdraw1 || !gdraw1->window || !gbackg || !ggc) return;
   gdk_draw_drawable(gdraw1->window,ggc,gbackg,0,0,0,0,winsizex,winsizey);
}

Outdev outX={ X_SetLineAttributes, X_DrawLine, X_SetForeground, X_ClearWindow, X_DrawString, X_Complete, X_FillPolygon, NULL, NULL };


void X2_SetLineAttributes(unsigned int a,int b,int c,int d)
{
   if (!ggc2) return;
   gdk_gc_set_line_attributes(ggc2, a,b,c,d);
}

void X2_DrawLine(double a,double b,double c,double d)
{
   if (!gbackg2 || !ggc2) return;
   if (b<-32000 || d<-32000 || b>32000 || d>32000) return;
   gdk_draw_line(gbackg2,ggc2,(int)(a+0.5),(int)(b+0.5),(int)(c+0.5),(int)(d+0.5));
}

void X2_SetForeground(GdkColor *xc)
{
   if (!ggc2 || !xc) return;
   gdk_gc_set_foreground(ggc2,xc);
}

void X2_SetClipRectangle(double x1,double y1,double x2,double y2)
{
   GdkRectangle gr;
   if (!ggc2) return;
   gr.x=(int)(x1+0.5);
   gr.y=(int)(y1+0.5);
   gr.width=(int)(x2-gr.x+1.5);
   gr.height=(int)(y2-gr.y+1.5);
   if (gr.width<0) gr.width=0;
   if (gr.height<0) gr.height=0;
   gdk_gc_set_clip_rectangle(ggc2,&gr);
}

void X2_ClearWindow()
{
   if (!gbackg2 || !ggc2) return;
   X2_SetClipRectangle(0,0,win2sizex,win2sizey);
   X2_SetForeground(&c_bg);
   gdk_draw_rectangle(gbackg2,ggc2,TRUE,0,0,win2sizex,win2sizey);
}

void X2_ClearRectangle(double x1,double y1,double x2,double y2)
{
   if (!gbackg2 || !ggc2) return;
   X2_SetClipRectangle(0,0,win2sizex,win2sizey);
   X2_SetForeground(&c_bg);
   gdk_draw_rectangle(gbackg2,ggc2,TRUE, (int)(x1+0.5),(int)(y1+0.5), (int)(x2-x1+1.5),(int)(y2-y1+1.5));
}



#ifdef _WIN32
static int
sim_pango_points(int variant)
{
   double base = 9.0 * sim_font_scale;
   if (variant < 0) base -= 1.0;
   if (variant > 0) base += 1.0;
   if (base < 6.0) base = 6.0;
   if (base > 18.0) base = 18.0;
   return (int)(base + 0.5);
}

static void
X2_DrawStringPango(double a,double b,char *s,double d,double e,int variant)
{
   PangoLayout *layout;
   PangoFontDescription *desc;
   char fontspec[64];
   int tw=0, th=0;
   int x, y;

   if (!gbackg2 || !ggc2 || !gdraw2 || !s) return;

   layout = gtk_widget_create_pango_layout(gdraw2, s);
   if (!layout) return;

   snprintf(fontspec,sizeof(fontspec),"Sans %d", sim_pango_points(variant));
   desc = pango_font_description_from_string(fontspec);
   if (desc) {
      pango_layout_set_font_description(layout, desc);
      pango_font_description_free(desc);
   }

   pango_layout_get_pixel_size(layout, &tw, &th);
   if (d>0) a -= d*tw;
   if (e>0) b += e*th;
   y = (int)(b - th + 0.5);
   x = (int)(a + 0.5);
   gdk_draw_layout(gbackg2, ggc2, x, y, layout);
   g_object_unref(layout);
}
#endif

static int sim_font_level(void)
{
   if (sim_font_scale < 0.90) return 0;
   if (sim_font_scale < 1.10) return 1;
   if (sim_font_scale < 1.30) return 2;
   if (sim_font_scale < 1.50) return 3;
   return 4;
}

static GdkFont *sim_font_by_level(int level)
{
   if (level<0) level=0;
   if (level>4) level=4;
   switch (level) {
      case 0: if (gfont_sim_08) return gfont_sim_08; break;
      case 1: if (gfont_sim_10) return gfont_sim_10; break;
      case 2: if (gfont_sim_12) return gfont_sim_12; break;
      case 3: if (gfont_sim_14) return gfont_sim_14; break;
      case 4: if (gfont_sim_16) return gfont_sim_16; break;
   }
   if (gfont) return gfont;
   if (gfont_small) return gfont_small;
   if (gfont_med) return gfont_med;
   return gfont_large;
}

static GdkFont *sim_font_normal(void)
{
   return sim_font_by_level(sim_font_level());
}

#ifndef _WIN32
static GdkFont *sim_font_small(void)
{
   return sim_font_by_level(sim_font_level()-1);
}

static GdkFont *sim_font_large(void)
{
   return sim_font_by_level(sim_font_level()+1);
}
#endif

int sim_fontheight(void)
{
   GdkFont *f=sim_font_normal();
   if (!f) return fontheight>0 ? fontheight : 12;
   return f->ascent+f->descent;
}

void X2_DrawString(double a,double b,char *s,double d,double e)    /* draw string */
{
#ifdef _WIN32
   X2_DrawStringPango(a,b,s,d,e,0);
#else
   GdkFont *f = sim_font_normal();
   if (!gbackg2 || !ggc2 || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg2,f,ggc2,(int)(a+0.5),(int)(b+0.5),s);
#endif
}


void X2_DrawStringSmall(double a,double b,char *s,double d,double e)    /* draw string using the Sim Results scaled small font */
{
#ifdef _WIN32
   X2_DrawStringPango(a,b,s,d,e,-1);
#else
   GdkFont *f = sim_font_small();
   if (!gbackg2 || !ggc2 || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg2,f,ggc2,(int)(a+0.5),(int)(b+0.5),s);
#endif
}


void X2_DrawStringLarge(double a,double b,char *s,double d,double e)    /* draw string using the Sim Results scaled large font */
{
#ifdef _WIN32
   X2_DrawStringPango(a,b,s,d,e,1);
#else
   GdkFont *f = sim_font_large();
   if (!gbackg2 || !ggc2 || !f || !s) return;
   if (d>0) a-=d*gdk_string_width(f,s);
   b += -f->descent + e*(f->descent+f->ascent);
   gdk_draw_string(gbackg2,f,ggc2,(int)(a+0.5),(int)(b+0.5),s);
#endif
}

void X2_FillPolygon(Point2D *p,int n)
{
   GdkPoint gp[8];
   int i;
   if (!gbackg2 || !ggc2 || !p || n<=0) return;
   if (n>8) n=8;
   for (i=0;i<n;i++) {
      gp[i].x=(int)(p[i].x+0.5);
      gp[i].y=(int)(p[i].y+0.5);
   }
   gdk_draw_polygon(gbackg2,ggc2,TRUE,gp,n);
}

void X2_Complete(void)
{
   if (!gdraw2 || !gdraw2->window || !gbackg2 || !ggc2) return;
   gdk_draw_drawable(gdraw2->window,ggc2,gbackg2,0,0,0,0,win2sizex,win2sizey);
}

Outdev outX2={ 
   X2_SetLineAttributes,
   X2_DrawLine,
   X2_SetForeground,
   X2_ClearWindow,
   X2_DrawString,
   X2_Complete,
   X2_FillPolygon,
   X2_SetClipRectangle,
   X2_ClearRectangle,
};


/* -------------------- support function for querying the image ---------------------------- */


int query_pixmap(GdkPixmap *w,int x, int y)
/* returns index in phase colours array of colour at (x,y); or -1 if the colour is c_inactive, or -2 if the colour is yet another one */
{
   int i;
   guint32 u;
   GdkImage *im;
   int width,height;

   gdk_window_get_size(w,&width,&height);
   if (x<0 || y<0 || x>=width || y>=height) return -2;

   im = gdk_image_get(w, x, y, 1, 1);
   u = gdk_image_get_pixel(im, 0, 0);
   gdk_image_destroy(im);
   if (u==c_bg.pixel) return -2;  /* most common case first :-) */
   for (i=0;i<NC_phase;i++)
      if (c_currents[i].pixel==u) return i;
   if (u==c_inactive.pixel) return -1;
   return -2;
}



/* -------------------- export a widget as a PNG file ---------------------------------------- */

#ifdef HAVE_LIBPNG
static int write_pixbuf_png_tmp(GdkPixbuf *pixbuf,const char *filename)
{
   GError *err=NULL;
   char *tmpname;
   int ok;

   if (!pixbuf || !filename || !*filename) return 1;

   tmpname=g_strdup_printf("%s.tmp.png",filename);
   if (!tmpname) return 1;
   remove(tmpname);

   ok=gdk_pixbuf_save(pixbuf,tmpname,"png",&err,NULL);
   if (!ok) {
      if (err) {
         fprintf(stderr,"PNG export failed: %s\n",err->message);
         g_error_free(err);
      } else fprintf(stderr,"PNG export failed: gdk_pixbuf_save returned false\n");
      remove(tmpname);
      g_free(tmpname);
      return 1;
   }

#ifdef _WIN32
   remove(filename);
#endif
   if (rename(tmpname,filename)!=0) {
      fprintf(stderr,"PNG export failed: cannot rename temporary file to final name\n");
      remove(tmpname);
      g_free(tmpname);
      return 1;
   }

   g_free(tmpname);
   return 0;
}

int write_png(int which,const char *filename)
{
   GdkDrawable *drawable;
   GdkColormap *cmap;
   GdkPixbuf *pixbuf;
   int width,height,rc;

   /* Export the already-rendered backing pixmap.  Do not call draw_all() from
      PNG export.  Use the GTK/GDK pixbuf PNG writer instead of the old low-level
      libpng row writer; this avoids Windows-specific GdkImage/colormap/libpng
      crashes and lets GTK report encoder/plugin failures cleanly. */
   if (which==1) {
      if (!gbackg) return 1;
      drawable=GDK_DRAWABLE(gbackg);
   } else if (which==2) {
      if (!gbackg2) return 1;
      drawable=GDK_DRAWABLE(gbackg2);
   } else {
      if (!gbackg3) return 1;
      drawable=GDK_DRAWABLE(gbackg3);
   }

   gdk_drawable_get_size(drawable,&width,&height);
   if (width<=0 || height<=0) return 1;

   cmap=gdk_drawable_get_colormap(drawable);
   if (!cmap) cmap=gdk_colormap_get_system();

   pixbuf=gdk_pixbuf_get_from_drawable(NULL,drawable,cmap,0,0,0,0,width,height);
   if (!pixbuf) {
      fprintf(stderr,"PNG export failed: could not capture backing pixmap\n");
      return 1;
   }

   rc=write_pixbuf_png_tmp(pixbuf,filename);
   g_object_unref(pixbuf);
   return rc;
}
#endif




/* -------------------- event handlers (and their supporting code) for window 1 (struct/gain plot) ---------------------- */

char GSnumbers[][32]={" 0 -1 -3 -6 -10 dB",
                      " 0 -1 -3 -6 -10 dB",
                      " 0 -3 -10 -20 -30 dB",
                      " 0 -10 -20 -30 dB"};

void upd_msg(void)
{
   char s[32];
return;
   if (scaleplot && (gainplot==GPopaque)) {
      gtk_label_set_text(msgwidget,GSnumbers[gainscale]);
   } else {
      sprintf(s,"phi=%g  theta=%g",rint(phi),rint(theta)); 
      gtk_label_set_text(msgwidget,s);
   }
}


static void update_nf_value_control(void);
void setrpfreq(void)
{
   redraw=1;
   redraw2=1;
   redraw3=1;
   if (rp_index>=0 && rp_index<numneco && (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf))
      process_nec_output(neco+rp_index);
   update_nf_value_control();
   /* redraw2=1 above is sufficient; avoid forcing a direct clear here,
      because that can race with resize handling on some GTK/WSL2 setups. */
}




gint resize_event(GtkWidget *w,GdkEventConfigure *ev,gpointer dummy)
{
   if (w==gdraw3) {
      if (winsize3x==ev->width && winsize3y==ev->height) return FALSE;
      winsize3x=ev->width;
      winsize3y=ev->height;

      /* Do not destroy/recreate the backing pixmap inside configure_event.
         During a fast resize GTK may deliver configure while draw_all() is
         still drawing and periodically processing events via Pending();
         unref'ing gbackg3 at that point leaves the draw path with an invalid
         drawable.  Mark it dirty and rebuild it only at the next redraw
         boundary in redraw_radiation_window(). */
      redraw3_pixmap_dirty=1;
      redraw3=1;
      return FALSE;
   }
   if (winsizex==ev->width && winsizey==ev->height) return FALSE;
   winsizex=ev->width;
   winsizey=ev->height;

   /* Do not unref/recreate gbackg here.  It may currently be in use by a
      draw path that processed this configure event through Pending().  Mark it
      dirty and let redraw_main_window() rebuild it safely. */
   redraw1_pixmap_dirty=1;
   calcproj();
   redraw=1;
#if 0
   w->requisition.width=winsizex;
   w->requisition.height=winsizey;
#endif
   return FALSE;
}


int lastx=0;
int lasty=0;
int origx=0;
int origy=0;

static int zoomrect_active=0;
static int zoomrect_x0=0, zoomrect_y0=0, zoomrect_x1=0, zoomrect_y1=0;

static double norm_angle360(double a)
{
   a=fmod(a,360.0);
   if (a<0.0) a+=360.0;
   return a;
}

static double clamp1(double x)
{
   if (x<-1.0) return -1.0;
   if (x>1.0) return 1.0;
   return x;
}

static double angle_dist_deg(double a,double b)
{
   double d=fmod(a-b+540.0,360.0)-180.0;
   if (d<0.0) d=-d;
   return d;
}

static double nearest_equiv_angle(double a,double ref)
{
   while (a-ref > 180.0) a-=360.0;
   while (a-ref < -180.0) a+=360.0;
   return a;
}

static void current_view_basis(double p_phi,double p_theta,double p_roll,double r[3],double u[3],double e[3])
{
   double ph=p_phi*(M_PI/180.0), th=p_theta*(M_PI/180.0), rr=p_roll*(M_PI/180.0);
   double r0[3], u0[3], cr=cos(rr), sr=sin(rr);
   r0[0]=-sin(ph);        r0[1]= cos(ph);        r0[2]=0.0;
   u0[0]= cos(ph)*cos(th); u0[1]= sin(ph)*cos(th); u0[2]=-sin(th);
   e[0]= sin(th)*cos(ph);  e[1]= sin(th)*sin(ph);  e[2]= cos(th);
   r[0]=r0[0]*cr + u0[0]*sr;
   r[1]=r0[1]*cr + u0[1]*sr;
   r[2]=r0[2]*cr + u0[2]*sr;
   u[0]=-r0[0]*sr + u0[0]*cr;
   u[1]=-r0[1]*sr + u0[1]*cr;
   u[2]=-r0[2]*sr + u0[2]*cr;
}

static void rotate_vec(double v[3],const double a[3],double ang)
{
   double c=cos(ang), s=sin(ang), d=a[0]*v[0]+a[1]*v[1]+a[2]*v[2];
   double x = v[0]*c + (a[1]*v[2]-a[2]*v[1])*s + a[0]*d*(1.0-c);
   double y = v[1]*c + (a[2]*v[0]-a[0]*v[2])*s + a[1]*d*(1.0-c);
   double z = v[2]*c + (a[0]*v[1]-a[1]*v[0])*s + a[2]*d*(1.0-c);
   v[0]=x; v[1]=y; v[2]=z;
}

static void normalize_vec(double v[3])
{
   double n=sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
   if (n<1e-15) return;
   v[0]/=n; v[1]/=n; v[2]/=n;
}

static void screen_to_trackball(int px,int py,int sx,int sy,double v[3])
{
   double scale=(sx<sy)?sx:sy;
   double x,y,r2;

   if (scale<1.0) scale=1.0;

   /* v1.79-style virtual trackball mapping.  Horizontal screen motion is
      mirrored so the visible object follows the mouse, while vertical motion
      keeps the normal screen coordinate sense. */
   x=((double)sx - 2.0*(double)px)/scale;
   y=((double)sy - 2.0*(double)py)/scale;
   r2=x*x+y*y;

   if (r2<=1.0) {
      v[0]=x;
      v[1]=y;
      v[2]=sqrt(1.0-r2);
   } else {
      double r=sqrt(r2);
      v[0]=x/r;
      v[1]=y/r;
      v[2]=0.0;
   }
}

static void basis_to_angles(const double r[3],const double u[3],const double e[3],double old_phi,double old_theta,double old_roll,double *p_phi,double *p_theta,double *p_roll)
{
   double ph,th,rr;
   double r0[3],u0[3];
   double st=sqrt(e[0]*e[0]+e[1]*e[1]);
   double cand_phi[2],cand_theta[2],cand_roll[2];
   double best_score=1e99;
   int i,k;
   (void)u;

   th=acos(clamp1(e[2]));
   if (st>1e-9) ph=atan2(e[1],e[0]);
   else ph=old_phi*(M_PI/180.0);
   r0[0]=-sin(ph);        r0[1]= cos(ph);        r0[2]=0.0;
   u0[0]= cos(ph)*cos(th); u0[1]= sin(ph)*cos(th); u0[2]=-sin(th);
   rr=atan2(r[0]*u0[0]+r[1]*u0[1]+r[2]*u0[2], r[0]*r0[0]+r[1]*r0[1]+r[2]*r0[2]);

   /* Keep the Euler representation continuous across the poles.  The same
      physical view can be written as (phi,theta,roll) or as
      (phi+180,360-theta,roll+180).  Choose the equivalent solution closest to
      the previous angles; otherwise spherical NF appears to reverse direction
      when the old acos() conversion folds theta back into 0..180 degrees. */
   cand_phi[0]=ph*180.0/M_PI;
   cand_theta[0]=th*180.0/M_PI;
   cand_roll[0]=rr*180.0/M_PI;
   cand_phi[1]=cand_phi[0]+180.0;
   cand_theta[1]=360.0-cand_theta[0];
   cand_roll[1]=cand_roll[0]+180.0;

   for (i=0;i<2;i++) {
      for (k=-1;k<=1;k++) {
         double cth=cand_theta[i]+360.0*(double)k;
         double cph=nearest_equiv_angle(cand_phi[i],old_phi);
         double crl=nearest_equiv_angle(cand_roll[i],old_roll);
         double score=fabs(cth-old_theta) + 0.20*angle_dist_deg(cph,old_phi) + 0.20*angle_dist_deg(crl,old_roll);
         if (score<best_score) {
            best_score=score;
            *p_theta=cth;
            *p_phi=cph;
            *p_roll=crl;
         }
      }
   }
}

static void trackball_view_angles(double *p_phi,double *p_theta,double *p_roll,int x0,int y0,int x1,int y1,int sx,int sy)
{
   double v0[3],v1[3],axis_cam[3],axis[3],r[3],u[3],e[3];
   double len,dot,ang,old_phi=*p_phi,old_theta=*p_theta,old_roll=*p_roll;

   if (sx<1) sx=1;
   if (sy<1) sy=1;

   screen_to_trackball(x0,y0,sx,sy,v0);
   screen_to_trackball(x1,y1,sx,sy,v1);

   axis_cam[0]=v0[1]*v1[2]-v0[2]*v1[1];
   axis_cam[1]=v0[2]*v1[0]-v0[0]*v1[2];
   axis_cam[2]=v0[0]*v1[1]-v0[1]*v1[0];
   len=sqrt(axis_cam[0]*axis_cam[0]+axis_cam[1]*axis_cam[1]+axis_cam[2]*axis_cam[2]);
   if (len<1e-8) return;

   dot=clamp1(v0[0]*v1[0]+v0[1]*v1[1]+v0[2]*v1[2]);
   ang=-atan2(len,dot);

   axis_cam[0]/=len;
   axis_cam[1]/=len;
   axis_cam[2]/=len;

   current_view_basis(*p_phi,*p_theta,*p_roll,r,u,e);
   axis[0]=axis_cam[0]*r[0] + axis_cam[1]*u[0] + axis_cam[2]*e[0];
   axis[1]=axis_cam[0]*r[1] + axis_cam[1]*u[1] + axis_cam[2]*e[1];
   axis[2]=axis_cam[0]*r[2] + axis_cam[1]*u[2] + axis_cam[2]*e[2];
   normalize_vec(axis);

   rotate_vec(r,axis,ang);
   rotate_vec(u,axis,ang);
   rotate_vec(e,axis,ang);
   normalize_vec(r);
   normalize_vec(u);
   normalize_vec(e);

   basis_to_angles(r,u,e,old_phi,old_theta,old_roll,p_phi,p_theta,p_roll);
}

static void orbit_view_angles(double *p_phi,double *p_theta,double *p_roll,int dx,int dy)
{
   /* NEC5GI-like default structure/RP rotation.

      GEFANS stores phi/theta as the *view/eye* direction, not as an explicit
      object transform.  Therefore the mouse signs must be the inverse of the
      naive camera update if we want the visible object to feel as if it is
      grabbed by the mouse.  Also, during a mostly-horizontal drag small Y
      jitter must not pitch the object; that was the main reason the view felt
      ambiguous compared with NEC5GI. */
   double ph=*p_phi;
   double th=*p_theta;
   double mdx=(double)dx;
   double mdy=(double)dy;
   const double speed=0.35;
   int adx=abs(dx), ady=abs(dy);

   /* Dominant-axis filtering: a horizontal Z-orbit stays a clean Z-orbit,
      while a vertical drag still pitches the view.  Diagonal drags keep both
      components. */
   if (adx > 2*ady) mdy=0.0;
   else if (ady > 2*adx) mdx=0.0;

   /* Object-grab direction on screen. */
   ph -= mdx * speed;
   th -= mdy * speed;

   /* Do not clamp theta to 0..180.  xnecview-style clamping makes the
      object appear to stop at the pole.  The renderer uses sin/cos(theta),
      so keeping theta continuous allows full overturn/orbit motion while
      roll remains zero in the default drag mode. */
   *p_phi = nearest_equiv_angle(ph,*p_phi);
   *p_theta = th;
   *p_roll = 0.0;
}

static void constrained_axis_view_angles(double *p_phi,double *p_theta,double *p_roll,int dx,int dy,int axis_id)
{
   double r[3],u[3],e[3],axis[3],ang,old_phi=*p_phi,old_theta=*p_theta,old_roll=*p_roll;
   current_view_basis(*p_phi,*p_theta,*p_roll,r,u,e);

   /* Constrained drags are model/world-axis rotations.  Keep the v1.83
      default NEC5GI-like grab rotation untouched; only remap the constrained
      mouse component requested by the user:

        Shift + left drag : vertical mouse motion   -> world Y rotation
        Ctrl  + left drag : horizontal mouse motion -> world X rotation

      The signs below preserve the previous constrained-axis sense as much as
      possible; only the driving mouse component is swapped. */
   if (axis_id==0) {          /* world X axis: horizontal mouse motion */
      axis[0]=1.0; axis[1]=0.0; axis[2]=0.0;
      ang = -(double)dx * (M_PI/180.0) * 0.5;
   } else {                   /* world Y axis: vertical mouse motion */
      axis[0]=0.0; axis[1]=1.0; axis[2]=0.0;
      ang = (double)dy * (M_PI/180.0) * 0.5;
   }
   normalize_vec(axis);
   rotate_vec(r,axis,ang);
   rotate_vec(u,axis,ang);
   rotate_vec(e,axis,ang);
   normalize_vec(r); normalize_vec(u); normalize_vec(e);
   basis_to_angles(r,u,e,old_phi,old_theta,old_roll,p_phi,p_theta,p_roll);
}



static void draw_zoomrect_overlay(void)
{
   int x,y,w,h;
   if (!zoomrect_active) return;
   if (!gdraw1 || !gdraw1->window || !gbackg || !ggc) return;

   x = zoomrect_x0 < zoomrect_x1 ? zoomrect_x0 : zoomrect_x1;
   y = zoomrect_y0 < zoomrect_y1 ? zoomrect_y0 : zoomrect_y1;
   w = abs(zoomrect_x1-zoomrect_x0);
   h = abs(zoomrect_y1-zoomrect_y0);

   /* Restore the window from the backing pixmap first, so the old rubber-band
      rectangle is erased without forcing a full redraw of a large structure. */
   gdk_draw_drawable(gdraw1->window,ggc,gbackg,0,0,0,0,winsizex,winsizey);
   if (w<2 || h<2) return;

   /* Strong, high-visibility rubber-band: thick solid outline plus a thin
      secondary outline one pixel inside.  This stays much more visible on
      dense surface meshes than the old 1-pixel dashed rectangle. */
   gdk_gc_set_foreground(ggc,&c_axis);
   gdk_gc_set_line_attributes(ggc,3,GDK_LINE_SOLID,GDK_CAP_BUTT,GDK_JOIN_MITER);
   gdk_draw_rectangle(gdraw1->window,ggc,FALSE,x,y,w,h);
   if (w>6 && h>6) {
      gdk_gc_set_foreground(ggc,&c_scale);
      gdk_gc_set_line_attributes(ggc,1,GDK_LINE_SOLID,GDK_CAP_BUTT,GDK_JOIN_MITER);
      gdk_draw_rectangle(gdraw1->window,ggc,FALSE,x+2,y+2,w-4,h-4);
   }
   gdk_gc_set_line_attributes(ggc,0,GDK_LINE_SOLID,GDK_CAP_ROUND,GDK_JOIN_ROUND);
}

static int apply_zoomrect_to_structure_view(void)
{
   int x0=zoomrect_x0, x1=zoomrect_x1, y0=zoomrect_y0, y1=zoomrect_y1;
   int rw,rh,smin;
   double cx,cy,fx,fy,factor,oldzoom;

   if (x0>x1) { int t=x0; x0=x1; x1=t; }
   if (y0>y1) { int t=y0; y0=y1; y1=t; }
   rw=x1-x0;
   rh=y1-y0;
   if (rw<8 || rh<8 || winsizex<=0 || winsizey<=0) return 0;

   smin=(winsizex<winsizey)?winsizex:winsizey;
   if (smin<=0 || zoom<=0.0) return 0;

   cx=0.5*(x0+x1);
   cy=0.5*(y0+y1);
   fx=0.86*(double)winsizex/(double)rw;
   fy=0.86*(double)winsizey/(double)rh;
   factor=(fx<fy)?fx:fy;
   if (factor<1.01) factor=1.01;
   if (factor>200.0) factor=200.0;

   oldzoom=zoom;
   /* Center the selected screen point in the same normalized projection
      coordinates used by calcproj(): screen = center + zoom*winsize*q. */
   trx -= (cx-0.5*(double)winsizex)/(oldzoom*(double)smin);
   try -= (cy-0.5*(double)winsizey)/(oldzoom*(double)smin);
   zoom *= factor;
   calcproj();
   return 1;
}

gint buttonpress_event(GtkWidget *w,GdkEventButton *ev,gpointer dummy)
{
   origx=lastx=(int)ev->x;
   origy=lasty=(int)ev->y;
   dragging=0;
   quick=0;

   if (w==gdraw1 && ev->button==3 && (ev->state & GDK_SHIFT_MASK)) {
      zoomrect_active=1;
      zoomrect_x0=zoomrect_x1=(int)ev->x;
      zoomrect_y0=zoomrect_y1=(int)ev->y;
      draw_zoomrect_overlay();
      return TRUE;
   }

   return TRUE;
}


gint buttonrelease_event(GtkWidget *w,GdkEventButton *ev,gpointer dummy)
{
   if (zoomrect_active && w==gdraw1 && ev->button==3) {
      zoomrect_x1=(int)ev->x;
      zoomrect_y1=(int)ev->y;
      zoomrect_active=0;
      if (apply_zoomrect_to_structure_view()) {
         scaleplot=0;
         upd_msg();
         redraw=1;
      } else {
         if (gdraw1 && gdraw1->window && gbackg && ggc)
            gdk_draw_drawable(gdraw1->window,ggc,gbackg,0,0,0,0,winsizex,winsizey);
      }
      return TRUE;
   }

   if (dragging) {
      dragging=0;
      if (quick) {
         quick=0;
         if (w==gdraw3) redraw3=1; else redraw=1;
      }
      if (structplot==SPcurrents) { if (w==gdraw3) redraw3=1; else redraw=1; }  /* this redraw is needed to grab a correct copy of the phaseplot */
      return TRUE;
   }

   if (ev->button==1 && w==gdraw1 && mesh_info_dialog_widget) {
      mesh_info_select_at_screen(ev->x,ev->y);
      return TRUE;
   }

   if (ev->button==1 && w==gdraw1 && structplot==SPcurrents) {
      current_table_select_at_screen(ev->x,ev->y);
      return TRUE;
   }

   if ((ev->button==1 || ev->button==3) && w==gdraw3 &&
       (gainplot==GPnearfield || gainplot==GPnearfieldSph ||
        gainplot==GPopaque || gainplot==GPframe ||
        gainplot==GPpolarTheta || gainplot==GPpolarPhi)) {
      double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;
      int picked=0;
      /* Marker picking in the Radiation Pattern window must use the RP window
         projection/view context, not the main-structure window context. */
      set_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
      activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
      calcproj();
      if (gainplot==GPnearfield || gainplot==GPnearfieldSph) {
         if (ev->button==3) {
            nearfield_marker_clear();
            picked=1;
         } else {
            picked=nearfield_marker_select_at_screen(ev->x,ev->y);
         }
      } else {
         if (ev->button==3) {
            radpat_marker_clear();
            picked=1;
         } else {
            picked=radpat_marker_select_at_screen(ev->x,ev->y);
         }
      }
      restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);
      restore_active_draw_context(&gdraw3,&ggc3,&gbackg3,&winsize3x,&winsize3y);
      calcproj();
      if (picked) {
         redraw3=1;
         return TRUE;
      }
   }

   if (ev->button==2) { 
      if (w==gdraw3) {
         zoom3=ini_zoom;
         trx3=ini_trx;
         try3=ini_try;
         phi3=ini_phi;
         theta3=ini_theta;
         roll3=0.0;
         redraw3=1;
      } else {
         /* Middle-click in the structure window should behave as a true
            "reset and fit" operation.  The old code only restored the
            hard-coded initial zoom/translation, which can leave large or
            off-centre models partly outside the window. */
         phi=ini_phi;
         theta=ini_theta;
         roll=0.0;
         if (!fit_structure_to_window(0.86)) {
            zoom=ini_zoom;
            trx=ini_trx;
            try=ini_try;
            calcproj();
         }
         redraw=1;
      }
      scaleplot=0;
      upd_msg();
      if (w==gdraw3) calcproj();
      if (w==gdraw3) {
         calc_vgain_from_radiation_view();
         request_vgain_plot_refresh();
      } else {
         /* Main structure view changes do not define the Sim Results GAIN
            direction.  GAIN is tied to the Radiation Pattern window view. */
      }
   }

   return TRUE;
}


#ifdef _WIN32
static int large_model_fast_preview_needed(GtkWidget *w)
{
   return (w==gdraw1 && large_model_fast_threshold > 0 &&
           (numwires + numsurfaces) >= large_model_fast_threshold);
}

static gint large_model_zoom_full_redraw_cb(gpointer data)
{
   (void)data;
   large_model_zoom_full_redraw_timer=0;
   if (quick) {
      quick=0;
      redraw=1;
   }
   return FALSE;
}
#endif



gint scroll_event(GtkWidget *w,GdkEventScroll *ev,gpointer dummy)
{
   int sx=(w==gdraw3)?winsize3x:winsizex;
   int sy=(w==gdraw3)?winsize3y:winsizey;
   int smin=(sx<sy)?sx:sy;
   double factor;

   if (mouse_wheel_zoom_step<0.80) mouse_wheel_zoom_step=0.80;
   if (mouse_wheel_zoom_step>1.50) mouse_wheel_zoom_step=1.50;

   /* Mouse Wheel Zoom Speed is a multiplier applied to the classic
      1.15x wheel step.  A value of 1.0 keeps the old behaviour; lower
      values slow the wheel zoom and higher values speed it up visibly. */
   factor=1.15 * mouse_wheel_zoom_step;
   if (factor<1.01) factor=1.01;
   if (ev->direction==GDK_SCROLL_DOWN) factor=1.0/factor;
   else if (ev->direction!=GDK_SCROLL_UP) return FALSE;

   if (w==gdraw3) {
      zoom3*=factor;
      /* Keep the point under the mouse cursor fixed during wheel zoom.
         The previous code translated only on zoom-in and by too large an
         amount, so repeated zoom-in/out slowly walked the structure away. */
      trx3 += (double)(ev->x-sx/2)/zoom3/smin*(1.0-factor);
      try3 += (double)(ev->y-sy/2)/zoom3/smin*(1.0-factor);
      redraw3=1;
   } else {
      zoom*=factor;
      /* Keep the point under the mouse cursor fixed during wheel zoom.
         This formula is symmetric for zoom-in followed by zoom-out, so the
         structure no longer drifts out of the window. */
      trx += (double)(ev->x-sx/2)/zoom/smin*(1.0-factor);
      try += (double)(ev->y-sy/2)/zoom/smin*(1.0-factor);
      redraw=1;
   }
   calcproj();
#ifdef _WIN32
   if (large_model_fast_preview_needed(w)) {
      quick=1;
      if (large_model_zoom_full_redraw_timer)
         g_source_remove(large_model_zoom_full_redraw_timer);
      /* Wheel zoom has no button-release event.  Keep the decimated preview
         during the wheel burst, then redraw the full-quality view shortly
         after the user stops scrolling. */
      large_model_zoom_full_redraw_timer = g_timeout_add(220, large_model_zoom_full_redraw_cb, NULL);
   } else if (w==gdraw1) {
      quick=0;
   }
#endif
   if (w==gdraw3) {
      calc_vgain_from_radiation_view();
      request_vgain_plot_refresh();
   } else {
      /* Main-window zoom is independent of Sim Results GAIN; do not redraw
         Sim Results here. */
   }
   return TRUE;
}

gint motion_event(GtkWidget *w,GdkEventMotion *ev,gpointer dummy)
{
   int dx,dy; 
   int pos_x,pos_y;
   unsigned int keys_buttons;

   int sx=(w==gdraw3)?winsize3x:winsizex;
   int sy=(w==gdraw3)?winsize3y:winsizey;
   GdkPixmap *backg=(w==gdraw3)?gbackg3:gbackg;
   GtkWidget *gdraw=(w==gdraw3)?gdraw3:gdraw1;

   /* Get the pointer position*/
   gdk_window_get_pointer(w->window, &pos_x, &pos_y, &keys_buttons);

   if (zoomrect_active && w==gdraw1) {
      if (!(keys_buttons & GDK_BUTTON3_MASK)) {
         zoomrect_active=0;
         if (gdraw1 && gdraw1->window && gbackg && ggc)
            gdk_draw_drawable(gdraw1->window,ggc,gbackg,0,0,0,0,winsizex,winsizey);
         return TRUE;
      }
      zoomrect_x1=pos_x;
      zoomrect_y1=pos_y;
      draw_zoomrect_overlay();
      return TRUE;
   }

   /* if we have a currents display, try to find the phase of the point under the cursor */
   if (structplot==SPcurrents && !dragging) {
#ifndef _WIN32
      int i;
      double phase;
      int r,xc,yc,x,y;
      r=winsize/10;
      xc=yc=r+r/2+1;
      i=query_pixmap(backg,pos_x,pos_y);
      if (i>=0) {
         phase=((i*360.0/NC_phase)-phaseoffset)*M_PI/180.0;
         x=xc+r*cos(phase);
         y=yc+r*sin(phase);
         gdk_window_clear(gdraw->window);
         gdk_gc_set_foreground(ggc,&c_axis);   /* black */
         gdk_draw_line(gdraw->window,ggc,xc,yc,x,y);
      } else if (i==-1) {
         gdk_window_clear(gdraw->window);
      }
#else
      /* GTK2/Win32: skip the old small phase-vector overlay entirely.
         That overlay used window clear/copy operations during mouse motion in
         SPcurrents mode. On Win32 this can leave either a blank drawing area or
         a stale short line near the top-left legend area until the next full
         zoom/expose redraw. The current-colour legend remains visible, so avoid
         drawing the transient cursor phase indicator on Windows. */
      (void)backg;
      (void)gdraw;
#endif
   }

   /* Don't allow motion which is too small*/
   if (abs(pos_x-origx)+abs(pos_y-origy)<2) return TRUE;

   /* Calculate motion vector */
   dx=pos_x-lastx;
   dy=pos_y-lasty;

   if (w==gdraw3) {
      if (keys_buttons & GDK_BUTTON1_MASK) {
         if (keys_buttons & GDK_SHIFT_MASK) constrained_axis_view_angles(&phi3,&theta3,&roll3,dx,dy,1);
         else if (keys_buttons & GDK_CONTROL_MASK) constrained_axis_view_angles(&phi3,&theta3,&roll3,dx,dy,0);
         else if (free_3d_trackball_rotation) trackball_view_angles(&phi3,&theta3,&roll3,lastx,lasty,pos_x,pos_y,sx,sy);
         else orbit_view_angles(&phi3,&theta3,&roll3,dx,dy);
      } else if (keys_buttons & GDK_BUTTON2_MASK) {
         /* drag with button2: zoom in/out */
         double z;
         { int smin=(sx<sy)?sx:sy; z=5*(double)(dx-dy)/smin; }
         zoom3*=z+1;
         { int smin=(sx<sy)?sx:sy; trx3-=(double)(origx-sx/2)/smin*z/zoom3; try3-=(double)(origy-sy/2)/smin*z/zoom3; }
      } else if (keys_buttons & GDK_BUTTON3_MASK) {
         /* drag with button3: translate */
         { int smin=(sx<sy)?sx:sy; trx3+=(double)(dx)/zoom3/smin; try3+=(double)(dy)/zoom3/smin; }
      } else return TRUE;
   } else {
      if (keys_buttons & GDK_BUTTON1_MASK) {
         if (keys_buttons & GDK_SHIFT_MASK) constrained_axis_view_angles(&phi,&theta,&roll,dx,dy,1);
         else if (keys_buttons & GDK_CONTROL_MASK) constrained_axis_view_angles(&phi,&theta,&roll,dx,dy,0);
         else if (free_3d_trackball_rotation) trackball_view_angles(&phi,&theta,&roll,lastx,lasty,pos_x,pos_y,sx,sy);
         else orbit_view_angles(&phi,&theta,&roll,dx,dy);
         scaleplot=0;
      } else if (keys_buttons & GDK_BUTTON2_MASK) {
         /* drag with button2: zoom in/out */
         double z;
         { int smin=(sx<sy)?sx:sy; z=5*(double)(dx-dy)/smin; }
         zoom*=z+1;
         { int smin=(sx<sy)?sx:sy; trx-=(double)(origx-sx/2)/smin*z/zoom; try-=(double)(origy-sy/2)/smin*z/zoom; }
      } else if (keys_buttons & GDK_BUTTON3_MASK) {
         /* drag with button3: translate */
         { int smin=(sx<sy)?sx:sy; trx+=(double)(dx)/zoom/smin; try+=(double)(dy)/zoom/smin; }
      } else return TRUE;
   }

   /* Windows GTK2 is very slow when a large NL/surface mesh is redrawn
      after every mouse-motion event.  During interactive motion, use the
      existing quick flag to request a lightweight large-model preview; on
      button release quick is reset and a full-quality redraw is requested. */
#ifdef _WIN32
   quick = large_model_fast_preview_needed(w) ? 1 : 0;
#else
   quick=0;
#endif
   upd_msg();
   if (w==gdraw3) {
      double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;
      activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
      calcproj();
      calc_vgain();
      restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);
      request_vgain_plot_refresh();
      redraw3=1;
   } else {
      calcproj();
      redraw=1;
   }

   dragging=1;

   lastx=pos_x;
   lasty=pos_y;
   
   return TRUE;
}


gint keypress_event(GtkWidget *w,GdkEventKey *ev,gpointer dummy)
{
   int i;

   switch (ev->keyval) {
      case GDK_Up:
      case GDK_KP_Up:
         theta=norm_angle360(theta+5);
         upd_msg();
         calcproj();
         redraw=1; redraw3=1;
         /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
         break;
      case GDK_Down:
      case GDK_KP_Down:
         theta=norm_angle360(theta-5);
         upd_msg();
         calcproj();
         redraw=1; redraw3=1;
         /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
         break;
      case GDK_Left:
      case GDK_KP_Left:
         phi=norm_angle360(phi+5);
         upd_msg();
         calcproj();
         redraw=1; redraw3=1;
         /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
         break;
      case GDK_Right:
      case GDK_KP_Right:
         phi=norm_angle360(phi-5);
         upd_msg();
         calcproj();
         redraw=1; redraw3=1;
         /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
         break;
      case GDK_Page_Down:
      case GDK_KP_Page_Down:
         i=rp_index;
         do {
            i--;
            if (i<0) return TRUE;
         } while (!neco[i].rp && !neco[i].cu && !neco[i].nf);
         rp_index=i;
         setrpfreq();
         break;
      case GDK_Page_Up:
      case GDK_KP_Page_Up:
         i=rp_index;
         do {
            i++;
            if (i>=numneco) return TRUE;
         } while (!neco[i].rp && !neco[i].cu && !neco[i].nf);
         rp_index=i;
         setrpfreq();
         break;
      case '>':
         animphase+=M_PI/8;
         redraw=1;
         break;
      case '<':
         animphase-=M_PI/8;
         redraw=1;
         break;
      case 'v':
         switch (structplot) {
            case SPwires: printf(" --struct"); break;
            case SPtags: printf(" --tags"); break;
            case SPpatchtags: printf(" --ptags"); break;
            case SPcurrents: printf(" --currents"); break;
            case SPanim: printf(" --animation"); break;
         }
         switch (gainplot) {
            case GPnearfield: printf(" --near"); break;
            case GPslice: printf(" --opaque"); break;
            case GPframe: printf(" --opaque"); break;
            case GPopaque: printf(" --opaque"); break;
         }
         if (gainplot==GPopaque) switch (gainscale) {
            case GSlinpower: printf(" --linpower"); break;
            case GSlinvolt: printf(" --linvolt"); break;
            case GSlog: printf(" --log"); break;
            case GSarrl: printf(" --arrl"); break;
         }
         if (gainplot==GPslice || gainplot==GPframe || gainplot==GPopaque || structplot==SPcurrents) switch (polarization) {
            case POLnone: printf(" --pol=total"); break;
            case POLhor: printf(" --pol=hor"); break;
            case POLvert: printf(" --pol=vert"); break;
            case POLlhcp: printf(" --pol=lhcp"); break;
            case POLrhcp: printf(" --pol=rhcp"); break;
            case POLcolour: printf(" --pol=colour"); break;
         }
         printf("\n");
         if (structplot!=SPnone || gainplot!=SPnone) printf(" --view=%g,%g,%g,%g,%g",phi,theta,zoom,trx,try);
         if (numneco>1) printf(" --freq=%g",neco[rp_index].f);
         printf("\n");
         if (structplot==SPanim || gainplot==GPnearfield || gainplot==GPnearfieldSph) printf(" --afreq=%g --aphase=%g",animfreq,animphase*180/M_PI);
         if (gainplot==GPnearfield || gainplot==GPnearfieldSph) printf(" --escale=%g --hscale=%g%s",escale, hscale, show_p?"":" --hidepoynting");
         if (structplot==SPanim) printf(" --iscale=%g --qscale=%g",iscale, qscale);
         printf("\n");
         break;
      case 'z':
         if (animfreq==old_animfreq) break;
         if (animfreq==0) { animfreq=old_animfreq; old_animfreq=0; }
         else { old_animfreq=animfreq; animfreq=0; }
         break;
      default:
         return FALSE;
   }
   return TRUE;
}





void cmd_reload(void)
{
   int was_anim = (structplot==SPanim);
   stop_animation_before_reload_or_open();
   if (g_argc>0) reread();
   sparam_mark_dirty();
   refresh_swap_controls();
   if (rp_index>=0 && rp_index<numneco && (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf))
      process_nec_output(neco+rp_index);
   if (was_anim) {
      /* Stay out of animation after reload.  The user can select
         Simulation -> Print Currents -> animation again after the new data
         is fully loaded. */
      structplot=SPwires;
      if (botrow_anim) gtk_widget_hide(botrow_anim);
   }
   calcproj();
   calc_vgain();
   update_peel_row_visibility();
   redraw=redraw2=redraw3=1;
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
   if (gdraw3) gtk_widget_grab_focus(gdraw3);
}

void cmd_X(void)
{
   phi=0; theta=90; roll=0; redraw=1;
   scaleplot=1;
   calcproj();
   /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
   upd_msg();
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

void cmd_Y()
{
   phi=90; theta=90; roll=0; redraw=1;
   scaleplot=1;
   calcproj();
   /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
   upd_msg();
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

void cmd_Z()
{
   phi=0; theta=0; roll=0; redraw=1;
   scaleplot=1;
   calcproj();
   /* Sim Results GAIN follows the Radiation Pattern window, not the main view. */
   upd_msg();
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

static void rp_set_axis_view(double new_phi,double new_theta,double new_roll)
{
   double save_zoom,save_trx,save_try,save_phi,save_theta,save_roll;

   phi3=new_phi;
   theta3=new_theta;
   roll3=new_roll;
   redraw3=1;

   /* Radiation-pattern/NF X/Y/Z buttons are intentionally independent of the
      main structure X/Y/Z buttons.  Only the RP view state (phi3/theta3/roll3)
      is changed, and Sim Results GAIN is refreshed from that RP view. */
   activate_radiation_view(&save_zoom,&save_trx,&save_try,&save_phi,&save_theta,&save_roll);
   calcproj();
   calc_vgain();
   restore_radiation_view(save_zoom,save_trx,save_try,save_phi,save_theta,save_roll);

   request_vgain_plot_refresh();
   upd_msg();
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

void cmd_X3(void)
{
   rp_set_axis_view(0,90,0);
}

void cmd_Y3(void)
{
   rp_set_axis_view(90,90,0);
}

void cmd_Z3(void)
{
   rp_set_axis_view(0,0,0);
}

char *GSnames[]={"lin.P","lin.V","arrl","log",NULL};
void cmd_setgs(char **p)
{
   gainscale=p-GSnames;
   mark_gpo_invalid();
   if (rp_index>=0 && rp_index<numneco && neco[rp_index].rp) { 
      extr/=GAINSIZE; 
      process_nec_output(neco+rp_index);
   }
   upd_msg();
   redraw=1;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
   else gtk_widget_grab_focus(gdraw1);
}

void cmd_gainfloor(GtkAdjustment *adj)
{
   gainfloor=adj->value;
   if (gainfloor>-10.0) gainfloor=-10.0;
   if (gainfloor<-60.0) gainfloor=-60.0;
   redraw=1;
   redraw2=1;
   redraw3=1;
   if (gdraw3) gtk_widget_grab_focus(gdraw3);
}

void cmd_peel_zoom_start(GtkAdjustment *adj)
{
   peel_zoom_start=adj->value;
   if (peel_zoom_start<0.5) peel_zoom_start=0.5;
   if (peel_zoom_start>80.0) peel_zoom_start=80.0;
   redraw=1;
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

static void cmd_peel_zoom_enable(GtkWidget *w, gpointer data)
{
   (void)data;
   peel_zoom_enabled = GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   redraw=1;
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

void cmd_setsm(char **p)
{
   surfacemode = p - SMnames;
   redraw = 1;
   gtk_widget_grab_focus(gdraw1);
}

char *GP3DNames[]={"Far Field","Near Field",NULL};
char *GP2DNames[]={"Gain vs Theta","Gain vs Phi",NULL};

static void update_nf_value_control(void);
static void update_radiation_bottom_rows(void)
{
   if (botrow_vgain) {
      if (gainplot==GPopaque) gtk_widget_show(botrow_vgain);
      else gtk_widget_hide(botrow_vgain);
   }
   if (botrow_polar) {
      if (gainplot==GPpolarTheta || gainplot==GPpolarPhi) {
         if (polar_cut_label) {
            if (gainplot==GPpolarTheta) gtk_label_set_text(GTK_LABEL(polar_cut_label), "phi");
            else gtk_label_set_text(GTK_LABEL(polar_cut_label), "theta");
         }
         if (polar_cut_scale) {
            GtkAdjustment *adj = GTK_RANGE(polar_cut_scale)->adjustment;
            if (gainplot==GPpolarTheta) {
               adj->lower = 0.0; adj->upper = 180.0; adj->step_increment = 1.0; adj->page_increment = 10.0;
               if (polar_phi_cut < 0.0) polar_phi_cut = 0.0;
               if (polar_phi_cut > 180.0) polar_phi_cut = 180.0;
               adj->value = polar_phi_cut;
            } else {
               adj->lower = 0.0; adj->upper = 180.0; adj->step_increment = 1.0; adj->page_increment = 10.0;
               if (polar_theta_cut < 0.0) polar_theta_cut = 0.0;
               if (polar_theta_cut > 180.0) polar_theta_cut = 180.0;
               adj->value = polar_theta_cut;
            }
            gtk_adjustment_changed(adj);
            gtk_adjustment_value_changed(adj);
         }
         gtk_widget_show(botrow_polar);
      } else gtk_widget_hide(botrow_polar);
   }
   if (botrow_nf) {
      if (gainplot==GPnearfield || gainplot==GPnearfieldSph) gtk_widget_show(botrow_nf);
      else gtk_widget_hide(botrow_nf);
   }
}

static void apply_gainplot_mode(int new_gainplot)
{
   gainplot=new_gainplot;

   update_radiation_bottom_rows();
   update_nf_value_control();
   upd_msg();
   redraw=1;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) {
      gtk_widget_queue_draw(gdraw3);
      gtk_widget_grab_focus(gdraw3);
   }
}

void cmd_setgp(char **p)
{
   int n=(int)(p-GP3DNames);
   apply_gainplot_mode((n==1)?GPnearfield:GPopaque);
}

void cmd_setgp2d(char **p)
{
   int n=(int)(p-GP2DNames);
   apply_gainplot_mode((n==1)?GPpolarPhi:GPpolarTheta);
}

static void cmd_polar_3db_beamwidth(GtkWidget *w, gpointer data)
{
   (void)data;
   polar_show_3db_beamwidth = GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   redraw3=1;
   if (gdraw3) gtk_widget_grab_focus(gdraw3);
}

void cmd_polar_cut(GtkAdjustment *adj)
{
   if (gainplot==GPpolarTheta) {
      polar_phi_cut=adj->value;
      if (polar_phi_cut<0.0) polar_phi_cut=0.0;
      if (polar_phi_cut>180.0) polar_phi_cut=180.0;
   } else if (gainplot==GPpolarPhi) {
      polar_theta_cut=adj->value;
      if (polar_theta_cut<0.0) polar_theta_cut=0.0;
      if (polar_theta_cut>180.0) polar_theta_cut=180.0;
   }

   /* The 2D Polar slider changes only the RP plot cut.  Do not invalidate
      the main structure or Sim Results windows.  Also avoid queue_draw() here:
      on GTK2/Win32 the slider can generate expose/background-clear events
      faster than the custom redraw loop can rebuild the RP pixmap, producing
      visible flicker in the 2D Polar plot.  Setting redraw3 is enough; the
      main loop coalesces slider motion events and blits the completed
      offscreen RP pixmap once the frame is ready. */
   redraw3=1;
}

char *StructureNames[]={"Wire-grid","Surface Mesh","Wires Elem Nr","Wires Tag Nr","Mesh Elem Nr","Show Mesh Edges Nr","Show Mesh Node Cord","Show Mesh/Wire Info",NULL};
char *CurrentNames[]={"Print Currents","Animate Currents",NULL};

static GtkWidget *show_edges_dialog_widget = NULL;
static GtkWidget *show_edges_entry_widget = NULL;

static GtkWidget *show_nodes_dialog_widget = NULL;
static GtkWidget *show_nodes_entry_widget = NULL;
static GtkWidget *show_nodes_coord_entry[4][3];
static GtkWidget *show_nodes_row_label[4];

static int surface_nodes_for_dialog(Surface *su, Point nodes[4])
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

static Surface *find_surface_for_dialog(int elem)
{
   Surface *su;
   int label;

   if (elem<=0) return NULL;
   for (su=surfaces; su<surfaces+numsurfaces; su++) {
      label = (su->dispnr>0) ? su->dispnr : su->itg;
      if (label==elem) return su;
   }
   return NULL;
}

static void show_nodes_clear_coords(void)
{
   int i,j;
   for (i=0;i<4;i++) {
      if (show_nodes_row_label[i]) gtk_widget_hide(show_nodes_row_label[i]);
      for (j=0;j<3;j++) {
         if (show_nodes_coord_entry[i][j]) {
            gtk_entry_set_text(GTK_ENTRY(show_nodes_coord_entry[i][j]), "");
            gtk_widget_hide(show_nodes_coord_entry[i][j]);
         }
      }
   }
}

static void show_nodes_fill_coords(Surface *su)
{
   Point nodes[4];
   int npts,i;
   char buf[64];

   show_nodes_clear_coords();
   npts=surface_nodes_for_dialog(su,nodes);
   for (i=0;i<npts;i++) {
      if (show_nodes_row_label[i]) gtk_widget_show(show_nodes_row_label[i]);
      snprintf(buf,sizeof(buf),"%.9g",nodes[i].x);
      gtk_entry_set_text(GTK_ENTRY(show_nodes_coord_entry[i][0]),buf);
      snprintf(buf,sizeof(buf),"%.9g",nodes[i].y);
      gtk_entry_set_text(GTK_ENTRY(show_nodes_coord_entry[i][1]),buf);
      snprintf(buf,sizeof(buf),"%.9g",nodes[i].z);
      gtk_entry_set_text(GTK_ENTRY(show_nodes_coord_entry[i][2]),buf);
      gtk_widget_show(show_nodes_coord_entry[i][0]);
      gtk_widget_show(show_nodes_coord_entry[i][1]);
      gtk_widget_show(show_nodes_coord_entry[i][2]);
   }
}

static void show_nodes_do_redraw(void)
{
   redraw = 1;
   if (gdraw1) redraw_main_window();
}

static void show_nodes_dialog_destroy(GtkWidget *w, gpointer data)
{
   (void)w;
   (void)data;
   show_nodes_dialog_widget = NULL;
   show_nodes_entry_widget = NULL;
   show_node_elem = 0;
   show_nodes_do_redraw();
}

static void show_nodes_dialog_response(GtkDialog *dlg, gint response_id, gpointer data)
{
   GtkWidget *entry = GTK_WIDGET(data);

   if (response_id == GTK_RESPONSE_ACCEPT) {
      const char *txt = gtk_entry_get_text(GTK_ENTRY(entry));
      int elem = atoi(txt);
      Surface *su = find_surface_for_dialog(elem);
      show_node_elem = (su && elem > 0) ? elem : 0;
      surfacemode = SMsolidedges;
      if (su) show_nodes_fill_coords(su);
      else show_nodes_clear_coords();
      show_nodes_do_redraw();
      gtk_widget_grab_focus(entry);
      return;
   }

   show_node_elem = 0;
   gtk_widget_destroy(GTK_WIDGET(dlg));
}

static void cmd_show_nodes_dialog(void)
{
   GtkWidget *vbox, *hbox, *label, *table;
   int i,j;
   const char *headers[3] = {"X", "Y", "Z"};

   if (show_nodes_dialog_widget) {
      gtk_window_present(GTK_WINDOW(show_nodes_dialog_widget));
      if (show_nodes_entry_widget) gtk_widget_grab_focus(show_nodes_entry_widget);
      return;
   }

   show_nodes_dialog_widget = gtk_dialog_new_with_buttons("Show Mesh Node Cord",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Show", GTK_RESPONSE_ACCEPT,
      "Cancel", GTK_RESPONSE_CANCEL,
      NULL);

   vbox = gtk_vbox_new(FALSE, 8);
   gtk_container_set_border_width(GTK_CONTAINER(vbox), 8);

   hbox = gtk_hbox_new(FALSE, 8);
   label = gtk_label_new("Elem number");
   show_nodes_entry_widget = gtk_entry_new();
   gtk_entry_set_max_length(GTK_ENTRY(show_nodes_entry_widget), 12);
   if (show_node_elem > 0) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%d", show_node_elem);
      gtk_entry_set_text(GTK_ENTRY(show_nodes_entry_widget), buf);
   }
   gtk_box_pack_start(GTK_BOX(hbox), label, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(hbox), show_nodes_entry_widget, TRUE, TRUE, 0);
   gtk_box_pack_start(GTK_BOX(vbox), hbox, FALSE, FALSE, 0);

   table = gtk_table_new(5, 4, FALSE);
   gtk_table_set_row_spacings(GTK_TABLE(table), 4);
   gtk_table_set_col_spacings(GTK_TABLE(table), 6);
   for (j=0;j<3;j++) {
      label = gtk_label_new(headers[j]);
      gtk_table_attach_defaults(GTK_TABLE(table), label, j+1, j+2, 0, 1);
   }
   for (i=0;i<4;i++) {
      char nbuf[16];
      snprintf(nbuf,sizeof(nbuf),"Node%d",i+1);
      show_nodes_row_label[i] = gtk_label_new(nbuf);
      gtk_table_attach_defaults(GTK_TABLE(table), show_nodes_row_label[i], 0, 1, i+1, i+2);
      for (j=0;j<3;j++) {
         show_nodes_coord_entry[i][j] = gtk_entry_new();
         gtk_entry_set_editable(GTK_ENTRY(show_nodes_coord_entry[i][j]), FALSE);
         gtk_entry_set_width_chars(GTK_ENTRY(show_nodes_coord_entry[i][j]), 12);
         gtk_table_attach_defaults(GTK_TABLE(table), show_nodes_coord_entry[i][j], j+1, j+2, i+1, i+2);
      }
   }
   gtk_box_pack_start(GTK_BOX(vbox), table, TRUE, TRUE, 0);
   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(show_nodes_dialog_widget)->vbox), vbox, TRUE, TRUE, 0);

   g_signal_connect(show_nodes_dialog_widget, "response",
      G_CALLBACK(show_nodes_dialog_response), show_nodes_entry_widget);
   g_signal_connect(show_nodes_dialog_widget, "destroy",
      G_CALLBACK(show_nodes_dialog_destroy), NULL);

   gtk_widget_show_all(show_nodes_dialog_widget);
   show_nodes_clear_coords();
   if (show_node_elem>0) show_nodes_fill_coords(find_surface_for_dialog(show_node_elem));
   gtk_widget_grab_focus(show_nodes_entry_widget);
}


static void show_edges_do_redraw(void)
{
   redraw = 1;
   if (gdraw1) redraw_main_window();
}

static void show_edges_dialog_destroy(GtkWidget *w, gpointer data)
{
   (void)w;
   (void)data;
   show_edges_dialog_widget = NULL;
   show_edges_entry_widget = NULL;
   show_edge_elem = 0;
   show_edges_do_redraw();
}

static void show_edges_dialog_response(GtkDialog *dlg, gint response_id, gpointer data)
{
   GtkWidget *entry = GTK_WIDGET(data);

   if (response_id == GTK_RESPONSE_ACCEPT) {
      const char *txt = gtk_entry_get_text(GTK_ENTRY(entry));
      int elem = atoi(txt);
      show_edge_elem = (elem > 0) ? elem : 0;
      surfacemode = SMsolidedges;
      show_edges_do_redraw();
      gtk_widget_grab_focus(entry);
      return;
   }

   show_edge_elem = 0;
   gtk_widget_destroy(GTK_WIDGET(dlg));
}

static void cmd_show_edges_dialog(void)
{
   GtkWidget *hbox, *label;

   if (show_edges_dialog_widget) {
      gtk_window_present(GTK_WINDOW(show_edges_dialog_widget));
      if (show_edges_entry_widget) gtk_widget_grab_focus(show_edges_entry_widget);
      return;
   }

   show_edges_dialog_widget = gtk_dialog_new_with_buttons("Show edges",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Show", GTK_RESPONSE_ACCEPT,
      "Cancel", GTK_RESPONSE_CANCEL,
      NULL);

   hbox = gtk_hbox_new(FALSE, 8);
   gtk_container_set_border_width(GTK_CONTAINER(hbox), 8);
   label = gtk_label_new("Elem number");
   show_edges_entry_widget = gtk_entry_new();
   gtk_entry_set_max_length(GTK_ENTRY(show_edges_entry_widget), 12);
   if (show_edge_elem > 0) {
      char buf[32];
      snprintf(buf, sizeof(buf), "%d", show_edge_elem);
      gtk_entry_set_text(GTK_ENTRY(show_edges_entry_widget), buf);
   }

   gtk_box_pack_start(GTK_BOX(hbox), label, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(hbox), show_edges_entry_widget, TRUE, TRUE, 0);
   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(show_edges_dialog_widget)->vbox), hbox, TRUE, TRUE, 0);

   g_signal_connect(show_edges_dialog_widget, "response",
      G_CALLBACK(show_edges_dialog_response), show_edges_entry_widget);
   g_signal_connect(show_edges_dialog_widget, "destroy",
      G_CALLBACK(show_edges_dialog_destroy), NULL);

   gtk_widget_show_all(show_edges_dialog_widget);
   gtk_widget_grab_focus(show_edges_entry_widget);
}


static int surface_label_for_info(Surface *su)
{
   if (!su) return 0;
   if (su->nec_elem>0) return su->nec_elem;
   return (su->dispnr>0) ? su->dispnr : su->itg;
}

static int wire_nec_element_number(Wire *wi,int local_elem)
{
   int ns;
   if (!wi) return local_elem;
   ns=(wi->ns>0)?wi->ns:1;
   if (wi->nec_elem>0 && local_elem>=wi->abs && local_elem<wi->abs+ns)
      return wi->nec_elem + (local_elem - wi->abs);
   return local_elem;
}

static int point_in_poly2d(double x,double y,Point2D *poly,int n)
{
   int i,j,inside=0;
   for (i=0,j=n-1;i<n;j=i++) {
      if (((poly[i].y>y)!=(poly[j].y>y)) &&
          (x < (poly[j].x-poly[i].x)*(y-poly[i].y)/(poly[j].y-poly[i].y+1e-30)+poly[i].x))
         inside=!inside;
   }
   return inside;
}

static void mesh_info_project_surface(Surface *su,Point2D poly[4],int *npts)
{
   Point nodes[4];
   double c[2];
   int i,n=surface_nodes_for_dialog(su,nodes);
   if (npts) *npts=n;
   for (i=0;i<n;i++) {
      proj(&nodes[i],c);
      poly[i].x=c[0];
      poly[i].y=c[1];
   }
}

extern double Zx,Zy,Zz; /* from draw.c */

static double mesh_info_surface_depth(Surface *su)
{
   if (!su) return -1.0e300;
   return Zx*su->pc.x + Zy*su->pc.y + Zz*su->pc.z;
}

static void mesh_info_depth_range(double *dmin,double *dmax)
{
   int first=1;
   Wire *wi;
   Surface *su;
   double d;
   Point pc;
   *dmin=0.0;
   *dmax=0.0;
   for (wi=wires; wi<wires+numwires; wi++) {
      pc.x=0.5*(wi->p0.x+wi->p1.x);
      pc.y=0.5*(wi->p0.y+wi->p1.y);
      pc.z=0.5*(wi->p0.z+wi->p1.z);
      d=Zx*pc.x + Zy*pc.y + Zz*pc.z;
      if (first) { *dmin=*dmax=d; first=0; }
      else { if (d<*dmin) *dmin=d; if (d>*dmax) *dmax=d; }
   }
   for (su=surfaces; su<surfaces+numsurfaces; su++) {
      d=mesh_info_surface_depth(su);
      if (first) { *dmin=*dmax=d; first=0; }
      else { if (d<*dmin) *dmin=d; if (d>*dmax) *dmax=d; }
   }
}

static int mesh_info_front_clipped(double depth)
{
   double dmin,dmax,denom,t,plane,peel_zoom_full=80.0;
   if (!(peel_zoom_enabled && numsurfaces>0 && surfacemode!=SMwire && zoom>peel_zoom_start)) return 0;
   mesh_info_depth_range(&dmin,&dmax);
   if (dmax-dmin < 1e-12) return 0;
   if (peel_zoom_full < peel_zoom_start*1.75) peel_zoom_full=peel_zoom_start*1.75;
   denom=log(peel_zoom_full/peel_zoom_start);
   if (denom<=1e-12) return 0;
   t=log(zoom/peel_zoom_start)/denom;
   if (t<0.0) t=0.0;
   if (t>0.92) t=0.92;
   plane=dmax - t*(dmax-dmin);
   return depth > plane;
}

static Surface *pick_surface_at_screen(double sx,double sy)
{
   Surface *su,*best_inside=NULL,*best_near=NULL;
   double best_inside_depth=-1.0e300;
   double best_near_d2=1.0e30;
   double best_near_depth=-1.0e300;

   /* Multiple projected patches can overlap on screen.  The old code returned
      the first polygon hit, which often selected a rear patch.  Match the
      painter ordering and prefer the front-most projected patch under the
      cursor. */
   for (su=surfaces;su<surfaces+numsurfaces;su++) {
      Point2D poly[4];
      double c[2],dx,dy,d2,depth;
      int npts;
      mesh_info_project_surface(su,poly,&npts);
      depth=mesh_info_surface_depth(su);
      if (mesh_info_front_clipped(depth)) continue;
      if (npts>=3 && point_in_poly2d(sx,sy,poly,npts)) {
         if (!best_inside || depth>best_inside_depth) {
            best_inside=su;
            best_inside_depth=depth;
         }
      }
      proj(&su->pc,c);
      dx=sx-c[0]; dy=sy-c[1]; d2=dx*dx+dy*dy;
      if (d2<best_near_d2 || (fabs(d2-best_near_d2)<1e-9 && depth>best_near_depth)) {
         best_near_d2=d2;
         best_near_depth=depth;
         best_near=su;
      }
   }
   if (best_inside) return best_inside;
   if (best_near && best_near_d2<=35.0*35.0) return best_near;
   return NULL;
}

static int pick_wire_segment_at_screen(double sx,double sy,Wire **wire_out,int *seg_out,Point *p0_out,Point *p1_out)
{
   Wire *wi,*bestw=NULL;
   int bestseg=0;
   double bestd2=1.0e30;
   Point bestp0,bestp1;

   for (wi=wires;wi<wires+numwires;wi++) {
      int ns=(wi->ns>0)?wi->ns:1;
      int k;
      for (k=0;k<ns;k++) {
         Point p0,p1;
         double t0=(double)k/(double)ns;
         double t1=(double)(k+1)/(double)ns;
         double a[2],b[2],d2;
         p0.x=wi->p0.x + t0*(wi->p1.x-wi->p0.x);
         p0.y=wi->p0.y + t0*(wi->p1.y-wi->p0.y);
         p0.z=wi->p0.z + t0*(wi->p1.z-wi->p0.z);
         p1.x=wi->p0.x + t1*(wi->p1.x-wi->p0.x);
         p1.y=wi->p0.y + t1*(wi->p1.y-wi->p0.y);
         p1.z=wi->p0.z + t1*(wi->p1.z-wi->p0.z);
         proj(&p0,a); proj(&p1,b);
         d2=point_line_dist2(sx,sy,a[0],a[1],b[0],b[1]);
         if (d2<bestd2) {
            bestd2=d2; bestw=wi; bestseg=wi->abs+k; bestp0=p0; bestp1=p1;
         }
      }
   }
   if (bestw && bestd2<=14.0*14.0) {
      if (wire_out) *wire_out=bestw;
      if (seg_out) *seg_out=bestseg;
      if (p0_out) *p0_out=bestp0;
      if (p1_out) *p1_out=bestp1;
      return 1;
   }
   return 0;
}

static void mesh_info_set_text(const char *txt)
{
   if (mesh_info_text_widget) {
      GtkTextBuffer *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(mesh_info_text_widget));
      gtk_text_buffer_set_text(buf,txt?txt:"",-1);
   }
}

static void mesh_info_select_surface(Surface *su)
{
   Point nodes[4];
   int npts,i,label;
   GString *gs;
   if (!su) return;
   label=surface_label_for_info(su);
   show_edge_elem=label;
   show_node_elem=label;
   mesh_info_wire_elem=0;
   mesh_info_wire_tag=0;
   mesh_info_wire_seg=0;
   surfacemode=SMsolidedges;

   gs=g_string_new("");
   g_string_append_printf(gs,"Patch element: %d\nTag: %d\n",label,su->itg);
   npts=surface_nodes_for_dialog(su,nodes);
   for (i=0;i<npts;i++)
      g_string_append_printf(gs,"Node %d:  X = %.9g   Y = %.9g   Z = %.9g\n",i+1,nodes[i].x,nodes[i].y,nodes[i].z);
   mesh_info_set_text(gs->str);
   g_string_free(gs,TRUE);
   redraw=1;
   if (gdraw1) redraw_main_window();
}

static void mesh_info_select_wire(Wire *wi,int elem,Point p0,Point p1)
{
   char buf[1024];
   show_edge_elem=0;
   show_node_elem=0;
   mesh_info_wire_elem=elem;
   mesh_info_wire_tag=wi ? wi->itg : 0;
   mesh_info_wire_seg=(wi && elem>=wi->abs) ? (elem-wi->abs+1) : 0;
   snprintf(buf,sizeof(buf),
      "Wire segment element: %d\nTag: %d\nSegment: %d\nStart point:  X = %.9g   Y = %.9g   Z = %.9g\nEnd point:    X = %.9g   Y = %.9g   Z = %.9g",
      wire_nec_element_number(wi,elem), mesh_info_wire_tag, mesh_info_wire_seg,
      p0.x,p0.y,p0.z,p1.x,p1.y,p1.z);
   mesh_info_set_text(buf);
   redraw=1;
   if (gdraw1) redraw_main_window();
}

static void mesh_info_select_at_screen(double sx,double sy)
{
   Wire *wi=NULL;
   int elem=0;
   Point p0,p1;
   Surface *su;

   if (pick_wire_segment_at_screen(sx,sy,&wi,&elem,&p0,&p1)) {
      mesh_info_select_wire(wi,elem,p0,p1);
      return;
   }
   su=pick_surface_at_screen(sx,sy);
   if (su) {
      mesh_info_select_surface(su);
      return;
   }
   mesh_info_set_text("No mesh/wire element selected. Click on a wire segment or surface patch.");
}

static void mesh_info_dialog_destroy(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   mesh_info_dialog_widget=NULL;
   mesh_info_text_widget=NULL;
   show_edge_elem=0;
   show_node_elem=0;
   mesh_info_wire_elem=0;
   mesh_info_wire_tag=0;
   mesh_info_wire_seg=0;
   redraw=1;
   if (gdraw1) redraw_main_window();
}

static void cmd_show_mesh_wire_info(void)
{
   GtkWidget *vbox,*scr;
   if (mesh_info_dialog_widget) {
      gtk_window_present(GTK_WINDOW(mesh_info_dialog_widget));
      return;
   }
   mesh_info_dialog_widget=gtk_dialog_new_with_buttons("Show Mesh/Wire Info",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Close",GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_default_size(GTK_WINDOW(mesh_info_dialog_widget),520,260);
   vbox=gtk_vbox_new(FALSE,6);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),8);
   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   mesh_info_text_widget=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(mesh_info_text_widget),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(mesh_info_text_widget),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(mesh_info_text_widget),GTK_WRAP_NONE);
   gtk_container_add(GTK_CONTAINER(scr),mesh_info_text_widget);
   gtk_box_pack_start(GTK_BOX(vbox),scr,TRUE,TRUE,0);
   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(mesh_info_dialog_widget)->vbox),vbox,TRUE,TRUE,0);
   g_signal_connect(mesh_info_dialog_widget,"response",G_CALLBACK(gtk_widget_destroy),NULL);
   g_signal_connect(mesh_info_dialog_widget,"destroy",G_CALLBACK(mesh_info_dialog_destroy),NULL);
   gtk_widget_show_all(mesh_info_dialog_widget);
   mesh_info_set_text("Click on a wire segment or surface patch in the structure window.");
   if (numsurfaces>0) surfacemode=SMsolidedges;
   redraw=1;
   if (gdraw1) redraw_main_window();
}


static void update_peel_row_visibility(void)
{
   int show;

   if (!botrow_peel) return;

   /* The front-peel control only has meaning for filled surface views.
      Hide it when no geometry/surface is loaded, and also in pure wire-grid
      modes (View->Wire-grid and View->Wires Elem Nr / Wires Tag Nr). */
   show = (numsurfaces>0 && surfacemode!=SMwire &&
           (structplot==SPwires || structplot==SPpatchtags || structplot==SPcurrents));

   if (show) gtk_widget_show(botrow_peel);
   else gtk_widget_hide(botrow_peel);
}

static void apply_structplot_selection(int new_structplot,int new_surfacemode)
{
   int o=structplot;

   structplot=new_structplot;
   if (new_surfacemode>=0) surfacemode=new_surfacemode;

   if (structplot==SPcurrents) {
      if (o!=SPcurrents) {
         gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, FALSE, FALSE, 0, GTK_PACK_START);
         gtk_widget_show(botrow_curr);
         gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, TRUE, TRUE, 0, GTK_PACK_START);
      }
   } else if (o==SPcurrents) {
      gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, FALSE, FALSE, 0, GTK_PACK_START);
      gtk_widget_hide(botrow_curr);
      gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, TRUE, TRUE, 0, GTK_PACK_START);
   }
   if (structplot==SPanim) {
      if (o!=SPanim) {
         gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, FALSE, FALSE, 0, GTK_PACK_START);
         gtk_widget_show(botrow_anim);
         gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, TRUE, TRUE, 0, GTK_PACK_START);
      }
   } else if (o==SPanim) {
      gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, FALSE, FALSE, 0, GTK_PACK_START);
      gtk_widget_hide(botrow_anim);
      gtk_box_set_child_packing(GTK_BOX(vbox1), gdraw1, TRUE, TRUE, 0, GTK_PACK_START);
   }
   update_peel_row_visibility();
   redraw=1;
}

void cmd_set_structure(char **p)
{
   int n=(int)(p-StructureNames);
   if (n==0) apply_structplot_selection(SPwires,SMwire);
   else if (n==1) apply_structplot_selection(SPwires,SMsolidedges);
   else if (n==2) apply_structplot_selection(SPwireelem,SMwire);
   else if (n==3) apply_structplot_selection(SPtags,SMwire);
   else if (n==4) apply_structplot_selection(SPpatchtags,SMsolidedges);
   else if (n==5) cmd_show_edges_dialog();
   else if (n==6) cmd_show_nodes_dialog();
   else cmd_show_mesh_wire_info();
}


static NECoutput *current_dialog_output(void);
static GtkWidget *current_table_dialog_widget=NULL;
static GtkWidget *current_table_view_widget=NULL;
static int current_table_selected_idx=-1;

static int element_id_from_current_index(int idx, const char **kind)
{
   NECoutput *ne=current_dialog_output();
   Currents *cu=(ne ? ne->cu : NULL);
   int i, base=0;

   if (kind) *kind="wire";

   /* Prefer the NEC element number stored with the current record.  This
      avoids off-by-one/local-index conversions when NEC5 uses one global
      element sequence for NL patches and GW wire segments. */
   if (cu && idx>=0 && idx<cu->numseg && cu->s[idx].nec_elem>0) {
      if (kind) *kind = (idx < cu->numrealseg) ? "wire" : "patch";
      return cu->s[idx].nec_elem;
   }

   for (i=0;i<numwires;i++) {
      int ns=(wires[i].ns>0)?wires[i].ns:1;
      if (idx>=base && idx<base+ns) {
         int local=wires[i].abs + (idx-base);
         if (kind) *kind="wire";
         return wire_nec_element_number(&wires[i],local);
      }
      base += ns;
   }
   if (kind) *kind="patch";
   if (idx>=base && idx-base<numsurfaces) {
      int pi=idx-base;
      int label=surface_label_for_info(&surfaces[pi]);
      return (label>0)?label:(pi+1);
   }
   return idx+1;
}


static double point_line_dist2(double px,double py,double ax,double ay,double bx,double by)
{
   double vx=bx-ax, vy=by-ay, wx=px-ax, wy=py-ay;
   double c1=vx*vx+vy*vy, t;
   if (c1<=1e-12) {
      double dx=px-ax, dy=py-ay;
      return dx*dx+dy*dy;
   }
   t=(wx*vx+wy*vy)/c1;
   if (t<0.0) t=0.0;
   if (t>1.0) t=1.0;
   ax += t*vx;
   ay += t*vy;
   px -= ax;
   py -= ay;
   return px*px+py*py;
}

static int pick_current_index_at_screen(double sx,double sy)
{
   NECoutput *ne=current_dialog_output();
   Currents *cu;
   int i,best=-1;
   double bestd2=1.0e30;
   if (!ne || !ne->cu) return -1;
   cu=ne->cu;
   for (i=0;i<cu->numseg;i++) {
      double d2;
      if (i<cu->numrealseg) {
         double a[2],b[2];
         proj(&cu->s[i].p0,a);
         proj(&cu->s[i].p1,b);
         d2=point_line_dist2(sx,sy,a[0],a[1],b[0],b[1]);
      } else {
         double c[2],dx,dy;
         proj(&cu->s[i].c,c);
         dx=sx-c[0]; dy=sy-c[1];
         d2=dx*dx+dy*dy;
      }
      if (d2<bestd2) { bestd2=d2; best=i; }
   }
   /* 14 px threshold for wires/patch centers. */
   if (best>=0 && bestd2<=14.0*14.0) return best;
   return -1;
}

static void current_table_select_at_screen(double sx,double sy)
{
   Wire *selw=NULL;
   Point wp0,wp1;
   int wlocal=0;
   int idx=-1;

   /* In currents mode, select real wires using the geometry segments first.
      Picking the drawn current vector alone can select the adjacent segment
      near segment ends on dense models. */
   if (pick_wire_segment_at_screen(sx,sy,&selw,&wlocal,&wp0,&wp1)) {
      int gelem=wire_nec_element_number(selw,wlocal);
      idx=current_index_from_wire_elem(gelem);
   }
   if (idx<0) idx=pick_current_index_at_screen(sx,sy);
   if (idx>=0) {
      const char *kind="";
      int elem;
      current_table_selected_idx=idx;
      elem=element_id_from_current_index(idx,&kind);
      (void)elem;
      if (kind && strcmp(kind,"patch")==0) {
         int wi_base=0, pi;
         for (pi=0; pi<numwires; pi++) wi_base += (wires[pi].ns>0)?wires[pi].ns:1;
         pi = idx - wi_base;
         current_info_surface_elem = (pi>=0 && pi<numsurfaces) ? surface_label_for_info(&surfaces[pi]) : elem;
         current_info_wire_elem=0;
      } else {
         int i, base=0, local=elem;
         for (i=0;i<numwires;i++) {
            int ns=(wires[i].ns>0)?wires[i].ns:1;
            if (idx>=base && idx<base+ns) { local=wires[i].abs + (idx-base); break; }
            base += ns;
         }
         current_info_wire_elem=local;
         current_info_surface_elem=0;
      }
      update_current_table_dialog();
      redraw=1;
      if (gdraw1) redraw_main_window();
   }
}

static void current_table_dialog_destroy(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   current_table_dialog_widget=NULL;
   current_table_view_widget=NULL;
   current_table_selected_idx=-1;
   current_info_wire_elem=0;
   current_info_surface_elem=0;
   redraw=1;
}

static void current_table_set_text(const char *txt)
{
   if (current_table_view_widget) {
      GtkTextBuffer *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(current_table_view_widget));
      gtk_text_buffer_set_text(buf,txt?txt:"",-1);
   }
}


static const char *current_patch_unit_label(const Currents *cu)
{
   return (cu && cu->patch_current_density_units) ? "A/m^2" : "A/m";
}

static void current_patch_jsum_values(const Segcur *se,
                                      double *sum_re,double *sum_im,
                                      double *sum_mag,double *sum_phase,
                                      double *vec_mag)
{
   double re,im,vm;
   if (!se) {
      if (sum_re) *sum_re=0.0;
      if (sum_im) *sum_im=0.0;
      if (sum_mag) *sum_mag=0.0;
      if (sum_phase) *sum_phase=0.0;
      if (vec_mag) *vec_mag=0.0;
      return;
   }
   re = se->re[0] + se->re[1] + se->re[2];
   im = se->im[0] + se->im[1] + se->im[2];
   vm = sqrt(se->re[0]*se->re[0] + se->im[0]*se->im[0] +
             se->re[1]*se->re[1] + se->im[1]*se->im[1] +
             se->re[2]*se->re[2] + se->im[2]*se->im[2]);
   if (sum_re) *sum_re=re;
   if (sum_im) *sum_im=im;
   if (sum_mag) *sum_mag=sqrt(re*re+im*im);
   if (sum_phase) *sum_phase=(re==0.0 && im==0.0) ? 0.0 : atan2(im,re)*180.0/M_PI;
   if (vec_mag) *vec_mag=vm;
}

static int current_index_wire_tag_seg(int idx,int *tag,int *seg,int *elem)
{
   NECoutput *ne=current_dialog_output();
   Currents *cu=(ne ? ne->cu : NULL);
   int i, base=0;
   if (tag) *tag=0;
   if (seg) *seg=0;
   if (elem) *elem=0;
   if (idx<0) return 0;
   if (cu && idx<cu->numseg && cu->s[idx].nec_elem>0) {
      if (elem) *elem=cu->s[idx].nec_elem;
   }
   for (i=0;i<numwires;i++) {
      int ns=(wires[i].ns>0)?wires[i].ns:1;
      if (idx>=base && idx<base+ns) {
         int local=wires[i].abs + (idx-base);
         if (tag) *tag=wires[i].itg;
         if (seg) *seg=local-wires[i].abs+1;
         if (elem && *elem<=0) *elem=wire_nec_element_number(&wires[i],local);
         return 1;
      }
      base += ns;
   }
   return 0;
}

static int current_index_patch_tag_elem(int idx,int *tag,int *elem)
{
   NECoutput *ne=current_dialog_output();
   Currents *cu=(ne ? ne->cu : NULL);
   int i, base=0, pi;
   if (tag) *tag=0;
   if (elem) *elem=0;
   if (idx<0) return 0;
   for (i=0;i<numwires;i++) base += (wires[i].ns>0)?wires[i].ns:1;
   pi=idx-base;
   if (pi<0 || pi>=numsurfaces) return 0;
   if (tag) *tag=surfaces[pi].itg;
   if (elem) {
      if (cu && idx<cu->numseg && cu->s[idx].nec_elem>0) *elem=cu->s[idx].nec_elem;
      else *elem=surface_label_for_info(&surfaces[pi]);
   }
   return 1;
}

static void update_current_table_dialog(void)
{
   NECoutput *base=current_dialog_output();
   Currents *cu;
   GString *gs;
   int i, idx, base_out=-1, selected_elem=-1, found=0;
   const char *kind="";

   if (!current_table_dialog_widget || !current_table_view_widget) return;
   if (!base || !base->cu) {
      current_table_set_text("No simulation data for current design");
      return;
   }

   if (current_table_selected_idx<0 || current_table_selected_idx>=base->cu->numseg) {
      current_table_set_text("Click a wire segment or patch element in the structure window to show its current.\n\nUse Simulation -> Currents -> Show Element Current if you want to type an element id manually.");
      return;
   }

   selected_elem=element_id_from_current_index(current_table_selected_idx,&kind);
   base_out=base->out_index;
   gs=g_string_new("");
   if (kind && strcmp(kind,"wire")==0) {
      int tag=0, seg=0, elem=selected_elem;
      current_index_wire_tag_seg(current_table_selected_idx,&tag,&seg,&elem);
      g_string_append_printf(gs,"Selected element: %d   Type: wire   Tag: %d   Segment: %d\n",elem,tag,seg);
   } else if (kind && strcmp(kind,"patch")==0) {
      int tag=0, elem=selected_elem;
      current_index_patch_tag_elem(current_table_selected_idx,&tag,&elem);
      g_string_append_printf(gs,"Selected element: %d   Type: patch   Tag: %d\n",elem,tag);
   } else {
      g_string_append_printf(gs,"Selected element: %d   Type: %s\n",selected_elem,kind);
   }
   if (kind && strcmp(kind,"patch")==0) {
      const char *unit=current_patch_unit_label(base->cu);
      g_string_append_printf(gs,"Frequency [MHz]    |Jx+Jy+Jz| [%s]     Phase [deg]     Re(Jsum)       Im(Jsum)       |Jvec| [%s]\n",unit,unit);
      g_string_append(gs,"---------------   -------------------   ------------   ------------   ------------   --------------\n");
   } else {
      g_string_append(gs,"Frequency [MHz]        |I| [A]        Phase [deg]        Re(I)          Im(I)\n");
      g_string_append(gs,"---------------   -------------   ------------   -------------  -------------\n");
   }

   for (i=0;i<numneco;i++) {
      NECoutput *ne=&neco[i];
      if (!ne->cu) continue;
      if (base_out>=0 && ne->out_index!=base_out) continue;
      cu=ne->cu;
      idx=current_table_selected_idx;
      if (idx<0 || idx>=cu->numseg) continue;
      if (kind && strcmp(kind,"patch")==0 && idx>=cu->numrealseg) {
         double re,im,mag,phase,vmag;
         current_patch_jsum_values(&cu->s[idx],&re,&im,&mag,&phase,&vmag);
         g_string_append_printf(gs,"%15.9g   %19.6g   %12.6g   %12.6g   %12.6g   %14.6g\n",
            ne->f,mag,phase,re,im,vmag);
         found++;
      } else {
         double ph=cu->s[idx].phase*M_PI/180.0;
         double re=cu->s[idx].a*cos(ph);
         double im=cu->s[idx].a*sin(ph);
         g_string_append_printf(gs,"%15.9g   %13.6g   %12.6g   %13.6g  %13.6g\n",
            ne->f,cu->s[idx].a,cu->s[idx].phase,re,im);
         found++;
      }
   }
   if (!found) g_string_append(gs,"No current records found for this element.\n");
   current_table_set_text(gs->str);
   g_string_free(gs,TRUE);
}

static void show_current_table_dialog(void)
{
   GtkWidget *vbox,*sw,*btn;
   NECoutput *ne=current_dialog_output();

   if (!ne || !ne->cu) return;
   if (current_table_dialog_widget) {
      update_current_table_dialog();
      gtk_window_present(GTK_WINDOW(current_table_dialog_widget));
      return;
   }

   current_table_dialog_widget=gtk_dialog_new_with_buttons("Print Currents Table",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Close", GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_default_size(GTK_WINDOW(current_table_dialog_widget),760,420);
   g_signal_connect(current_table_dialog_widget,"response",G_CALLBACK(gtk_widget_destroy),NULL);
   g_signal_connect(current_table_dialog_widget,"destroy",G_CALLBACK(current_table_dialog_destroy),NULL);

   vbox=gtk_vbox_new(FALSE,6);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),8);
   sw=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   current_table_view_widget=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(current_table_view_widget),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(current_table_view_widget),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(current_table_view_widget),GTK_WRAP_NONE);
   gtk_container_add(GTK_CONTAINER(sw),current_table_view_widget);
   gtk_box_pack_start(GTK_BOX(vbox),sw,TRUE,TRUE,0);

   btn=gtk_button_new_with_label("Refresh");
   g_signal_connect_swapped(G_OBJECT(btn),"clicked",G_CALLBACK(update_current_table_dialog),NULL);
   gtk_box_pack_start(GTK_BOX(vbox),btn,FALSE,FALSE,0);

   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(current_table_dialog_widget)->vbox),vbox,TRUE,TRUE,0);
   update_current_table_dialog();
   gtk_widget_show_all(current_table_dialog_widget);
}

void cmd_set_current(char **p)
{
   int n=(int)(p-CurrentNames);
   /* Entering a current view must start from a clean backing pixmap, especially
      after a Run Sim on a patch/NL design. */
   redraw1_pixmap_dirty=1;
   redraw3_pixmap_dirty=1;
   animbusy=0;
   if (n==0) {
      current_table_selected_idx=-1;
      current_info_wire_elem=0;
      current_info_surface_elem=0;
      apply_structplot_selection(SPcurrents,-1);
      show_current_table_dialog();
   } else {
      animphase=0.0;
      old_animfreq=0.0;
      apply_structplot_selection(SPanim,-1);
   }
}



static GtkWidget *show_current_dialog_widget=NULL;
static GtkWidget *show_current_elem_entry=NULL;
static GtkWidget *show_current_result_view=NULL;

static NECoutput *current_dialog_output(void)
{
   int i;
   if (rp_index>=0 && rp_index<numneco && neco[rp_index].cu) return &neco[rp_index];
   for (i=0;i<numneco;i++) if (neco[i].cu) return &neco[i];
   return NULL;
}

static int current_index_from_wire_elem(int elem)
{
   NECoutput *ne=current_dialog_output();
   Currents *cu=(ne ? ne->cu : NULL);
   int i, idx=0;
   if (elem<=0) return -1;

   /* Best path: match the element id stored with the current records.  NEC5
      prints global wire element numbers in the .out file, and these ids are
      authoritative.  This avoids any tag-local or endpoint off-by-one mapping
      when a GW card follows NL/patch cards. */
   if (cu) {
      for (i=0;i<cu->numrealseg && i<cu->numseg;i++)
         if (cu->s[i].nec_elem==elem) return i;
   }

   for (i=0;i<numwires;i++) {
      int ns=(wires[i].ns>0)?wires[i].ns:1;
      if (wires[i].nec_elem>0 && elem>=wires[i].nec_elem && elem<wires[i].nec_elem+ns)
         return idx + (elem-wires[i].nec_elem);
      if (elem>=wires[i].abs && elem<wires[i].abs+ns)
         return idx + (elem-wires[i].abs);
      idx += ns;
   }
   /* Fallback: if the viewer/current order is simply 1..N, allow it. */
   if (elem>=1 && idx>0 && elem<=idx) return elem-1;
   return -1;
}


static int current_index_from_surface_elem(int elem,Currents *cu)
{
   int i;
   if (!cu || elem<=0) return -1;
   for (i=0;i<numsurfaces;i++) {
      int label=surface_label_for_info(&surfaces[i]);
      if (label==elem) {
         int idx=cu->numrealseg+i;
         if (idx<cu->numseg) return idx;
      }
   }
   return -1;
}

static void show_current_dialog_set_text(const char *txt)
{
   if (show_current_result_view) {
      GtkTextBuffer *buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(show_current_result_view));
      gtk_text_buffer_set_text(buf,txt?txt:"",-1);
   }
}

static void show_current_dialog_response(GtkDialog *dlg,gint response_id,gpointer data)
{
   NECoutput *ne,*base;
   Currents *cu;
   int i, elem, idx=-1, found=0, base_out=-1;
   GString *gs;
   const char *etxt;

   (void)data;
   if (response_id!=GTK_RESPONSE_ACCEPT) {
      gtk_widget_destroy(GTK_WIDGET(dlg));
      return;
   }

   base=current_dialog_output();
   if (!base || !base->cu) {
      GtkWidget *err=gtk_message_dialog_new(win1_widget ? GTK_WINDOW(win1_widget) : NULL,
         GTK_DIALOG_MODAL,GTK_MESSAGE_ERROR,GTK_BUTTONS_OK,"No simulation data for current design");
      gtk_dialog_run(GTK_DIALOG(err));
      gtk_widget_destroy(err);
      return;
   }

   etxt=gtk_entry_get_text(GTK_ENTRY(show_current_elem_entry));
   elem=atoi(etxt?etxt:"");
   if (elem<=0) { show_current_dialog_set_text("Invalid Element id"); return; }

   base_out=base->out_index;
   gs=g_string_new("");
   for (i=0;i<numneco;i++) {
      ne=&neco[i];
      if (!ne->cu) continue;
      if (base_out>=0 && ne->out_index!=base_out) continue;
      cu=ne->cu;
      idx=current_index_from_wire_elem(elem);
      if (idx<0) idx=current_index_from_surface_elem(elem,cu);
      if (idx<0 || idx>=cu->numseg) continue;
      if (idx>=cu->numrealseg) {
         double re,im,mag,phase,vmag;
         const char *unit=current_patch_unit_label(cu);
         current_patch_jsum_values(&cu->s[idx],&re,&im,&mag,&phase,&vmag);
         g_string_append_printf(gs,
            "f = %.9g MHz    |Jx+Jy+Jz| = %.9g %s    phase = %.3g deg    Re = %.9g    Im = %.9g    |Jvec| = %.9g %s\n",
            ne->f,mag,unit,phase,re,im,vmag,unit);
      } else {
         g_string_append_printf(gs,"f = %.9g MHz    |I| = %.9g A    phase = %.3g deg\n",
            ne->f,cu->s[idx].a,cu->s[idx].phase);
      }
      found++;
   }

   if (!found) {
      show_current_dialog_set_text("Current not found for this Element");
   } else {
      if (gs->len>0 && gs->str[gs->len-1]=='\n') g_string_truncate(gs,gs->len-1);
      show_current_dialog_set_text(gs->str);
   }
   g_string_free(gs,TRUE);
   gtk_widget_grab_focus(show_current_elem_entry);
}


static void show_current_dialog_destroy(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_current_dialog_widget=NULL;
   show_current_elem_entry=NULL;
   show_current_result_view=NULL;
}

static void cmd_show_element_current(GtkWidget *w,gpointer data)
{
   GtkWidget *vbox,*row,*label;
   NECoutput *ne;
   (void)w; (void)data;

   ne=current_dialog_output();
   if (!ne || !ne->cu) {
      GtkWidget *err=gtk_message_dialog_new(win1_widget ? GTK_WINDOW(win1_widget) : NULL,
         GTK_DIALOG_MODAL,GTK_MESSAGE_ERROR,GTK_BUTTONS_OK,"No simulation data for current design");
      gtk_dialog_run(GTK_DIALOG(err));
      gtk_widget_destroy(err);
      return;
   }

   if (show_current_dialog_widget) {
      gtk_window_present(GTK_WINDOW(show_current_dialog_widget));
      return;
   }

   show_current_dialog_widget=gtk_dialog_new_with_buttons("Show Element Current",
      win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      "Show", GTK_RESPONSE_ACCEPT,
      "Cancel", GTK_RESPONSE_CANCEL,
      NULL);
   vbox=gtk_vbox_new(FALSE,8);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),8);

   row=gtk_hbox_new(FALSE,8);
   label=gtk_label_new("Element");
   show_current_elem_entry=gtk_entry_new();
   gtk_entry_set_width_chars(GTK_ENTRY(show_current_elem_entry),10);
   gtk_box_pack_start(GTK_BOX(row),label,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(row),show_current_elem_entry,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(vbox),row,FALSE,FALSE,0);

   {
      GtkWidget *sw;
      sw=gtk_scrolled_window_new(NULL,NULL);
      gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
      gtk_widget_set_size_request(sw,460,220);
      show_current_result_view=gtk_text_view_new();
      gtk_text_view_set_editable(GTK_TEXT_VIEW(show_current_result_view),FALSE);
      gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(show_current_result_view),FALSE);
      gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(show_current_result_view),GTK_WRAP_NONE);
      gtk_container_add(GTK_CONTAINER(sw),show_current_result_view);
      gtk_box_pack_start(GTK_BOX(vbox),sw,TRUE,TRUE,8);
   }

   gtk_box_pack_start(GTK_BOX(GTK_DIALOG(show_current_dialog_widget)->vbox),vbox,TRUE,TRUE,0);
   g_signal_connect(show_current_dialog_widget,"response",G_CALLBACK(show_current_dialog_response),NULL);
   g_signal_connect(show_current_dialog_widget,"destroy",G_CALLBACK(show_current_dialog_destroy),NULL);
   gtk_widget_show_all(show_current_dialog_widget);
   gtk_widget_grab_focus(show_current_elem_entry);
}

void cmd_togglelock(GtkWidget *w, gpointer *f)
{
   phasedirlock = GTK_TOGGLE_BUTTON(w)->active;
   if (phasedirlock) {
      phasephi = phi;
      phasetheta = theta;
   } else {
      if (structplot==SPcurrents) {
         calcproj();
         redraw=1;
      }
   }
   gtk_widget_grab_focus(gdraw1);
}


char *POLnames[]={"total","hor.","vert.","lhcp","rhcp","E(theta)","E(phi)",NULL};

void cmd_setpol(char **p)
{
   polarization=p-POLnames;
   mark_gpo_invalid();
   if (rp_index>=0 && rp_index<numneco && neco[rp_index].rp) { 
      extr/=GAINSIZE; 
      process_nec_output(neco+rp_index);
   }
   redraw=1;
   redraw3=1;
   calc_vgain();
   redraw2=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

static void cmd_rp_realized_gain(GtkWidget *w,gpointer data)
{
   (void)data;
   rp_realized_gain_mode=GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   /* Realized gain subtracts a scalar mismatch loss from gain-like RP data.
      The 3D shape is unchanged, but colour scales, labels, markers and polar
      radial values must redraw immediately. */
   redraw3=1;
   calc_vgain();
   redraw2=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}


char *NFFieldNames[]={"auto E/H","E field","H field",NULL};
char *NFCompNames[]={"total","X comp","Y comp","Z comp",NULL};
char *NFStyleNames[]={"surface+vec","surface","vectors",NULL};

static int nf_style_menu_index(void)
{
   if (nearfield_style_mode==0) return 0;
   if (nearfield_style_mode==3) return 2;
   return 1;   /* legacy cells+vec and old heatmap map to surface in the UI */
}

void cmd_set_nf_field(char **p)
{
   nearfield_field_mode=p-NFFieldNames;
   if (nearfield_field_mode<0 || nearfield_field_mode>2) nearfield_field_mode=0;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

void cmd_set_nf_comp(char **p)
{
   nearfield_comp_mode=p-NFCompNames;
   if (nearfield_comp_mode<0 || nearfield_comp_mode>3) nearfield_comp_mode=0;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

void cmd_set_nf_style(char **p)
{
   int idx=p-NFStyleNames;
   if (idx==0) nearfield_style_mode=0;          /* surface + vectors */
   else if (idx==1) nearfield_style_mode=2;     /* surface only */
   else if (idx==2) nearfield_style_mode=3;     /* vectors only */
   else nearfield_style_mode=2;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

void cmd_nearfield_floor(GtkAdjustment *adj)
{
   nearfield_floor_db=adj->value;
   if (nearfield_floor_db>-5.0) nearfield_floor_db=-5.0;
   if (nearfield_floor_db<-80.0) nearfield_floor_db=-80.0;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

void cmd_nearfield_vec_scale(GtkAdjustment *adj)
{
   nearfield_vec_scale=adj->value;
   if (nearfield_vec_scale<0.0) nearfield_vec_scale=0.0;
   if (nearfield_vec_scale>20.0) nearfield_vec_scale=20.0;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}


static double nf_ui_value_tol(double r)
{
   double a=fabs(r);
   if (a<1.0) a=1.0;
   return a*1.0e-7;
}

static int nf_ui_same_value(double a,double b)
{
   double tol=nf_ui_value_tol(fmax(fabs(a),fabs(b)));
   return fabs(a-b)<=tol;
}

static int nf_ui_double_compare(const void *a,const void *b)
{
   double da=*(const double *)a;
   double db=*(const double *)b;
   return (da>db) - (da<db);
}

static int nf_ui_unique_sorted(double *v,int n)
{
   int i,m=0;
   if (n<=0) return 0;
   qsort(v,n,sizeof(double),nf_ui_double_compare);
   for (i=0;i<n;i++) {
      if (m==0 || !nf_ui_same_value(v[i],v[m-1])) v[m++]=v[i];
   }
   return m;
}

static int current_nf_has_coord(int coord)
{
   Nearfield *nf;
   if (rp_index<0 || rp_index>=numneco) return 0;
   for (nf=neco[rp_index].nf; nf; nf=nf->next) if (nf->coord==coord) return 1;
   return 0;
}

static int get_nearfield_selector_values_for_current(double *vals,int maxv,char *axislabel)
{
   Nearfield *nf,*prev=NULL;
   int n=0,i,first=1,ax1=0,ax2=1,ax3=2;
   double minv[3],maxv3[3],rng[3];

   if (axislabel) strcpy(axislabel,"slice");
   if (rp_index<0 || rp_index>=numneco || maxv<=0) return 0;

   if (current_nf_has_coord(0)) {
      for (nf=neco[rp_index].nf; nf; nf=nf->next) {
         double v[3];
         if (nf->coord!=0) continue;
         v[0]=nf->p.x; v[1]=nf->p.y; v[2]=nf->p.z;
         if (first) {
            for (i=0;i<3;i++) minv[i]=maxv3[i]=v[i];
            first=0;
         } else {
            for (i=0;i<3;i++) { if (v[i]<minv[i]) minv[i]=v[i]; if (v[i]>maxv3[i]) maxv3[i]=v[i]; }
         }
         prev=nf;
      }
      (void)prev;
      if (first) return 0;
      rng[0]=maxv3[0]-minv[0]; rng[1]=maxv3[1]-minv[1]; rng[2]=maxv3[2]-minv[2];
      if (rng[ax2]>rng[ax1]) { int t=ax1; ax1=ax2; ax2=t; }
      if (rng[ax3]>rng[ax1]) { int t=ax1; ax1=ax3; ax3=t; }
      if (rng[ax3]>rng[ax2]) { int t=ax2; ax2=ax3; ax3=t; }
      if (axislabel) sprintf(axislabel,"%c",(ax3==0)?'X':((ax3==1)?'Y':'Z'));
      for (nf=neco[rp_index].nf; nf; nf=nf->next) {
         double val;
         int found=0,j;
         if (nf->coord!=0) continue;
         val=(ax3==0)?nf->p.x:((ax3==1)?nf->p.y:nf->p.z);
         for (j=0;j<n;j++) if (nf_ui_same_value(vals[j],val)) { found=1; break; }
         if (!found && n<maxv) vals[n++]=val;
      }
      return nf_ui_unique_sorted(vals,n);
   }

   for (nf=neco[rp_index].nf; nf; nf=nf->next) {
      double r,tol;
      int found=0,j;
      if (nf->coord!=1) continue;
      if (nf->sph[0]>0.0) r=nf->sph[0];
      else r=sqrt(nf->p.x*nf->p.x + nf->p.y*nf->p.y + nf->p.z*nf->p.z);
      tol=fabs(r); if (tol<1.0) tol=1.0; tol*=1.0e-4;
      for (j=0;j<n;j++) if (fabs(vals[j]-r)<=tol) { found=1; break; }
      if (!found && n<maxv) vals[n++]=r;
   }
   if (axislabel) strcpy(axislabel,"r");
   if (n>1) qsort(vals,n,sizeof(double),nf_ui_double_compare);
   return n;
}

void cmd_nearfield_sph_radius_menu(char **p)
{
   nearfield_sph_radius_index=(int)(p-NFValueNames);
   if (nearfield_sph_radius_index<0) nearfield_sph_radius_index=0;
   redraw3=1;
   if (gdraw3 && GTK_WIDGET_VISIBLE(gdraw3)) gtk_widget_grab_focus(gdraw3);
}

static void rebuild_nf_value_menu(void)
{
   GtkWidget *menu,*item;
   double vals[256];
   char axis[16];
   int nr,i;

   if (!nf_nf_value_menu) return;
   nr=get_nearfield_selector_values_for_current(vals,256,axis);
   if (nr<1) { nr=1; vals[0]=0.0; strcpy(axis,"slice"); }
   if (nearfield_sph_radius_index<0) nearfield_sph_radius_index=0;
   if (nearfield_sph_radius_index>=nr) nearfield_sph_radius_index=nr-1;

   menu=gtk_menu_new();
   for (i=0;i<nr && i<256;i++) {
      if (vals[i]!=0.0 && (fabs(vals[i])>=1000.0 || fabs(vals[i])<0.001))
         snprintf(NFValueLabelBuf[i],sizeof(NFValueLabelBuf[i]),"%s %.3e",axis,vals[i]);
      else
         snprintf(NFValueLabelBuf[i],sizeof(NFValueLabelBuf[i]),"%s %.4g",axis,vals[i]);
      NFValueNames[i]=NFValueLabelBuf[i];
      item=gtk_menu_item_new_with_label(NFValueNames[i]);
      gtk_menu_append(GTK_MENU(menu),item);
      gtk_widget_show(item);
      gtk_signal_connect_object(GTK_OBJECT(item),"activate",GTK_SIGNAL_FUNC(cmd_nearfield_sph_radius_menu),(gpointer)(NFValueNames+i));
   }
   NFValueNames[nr]=NULL;
   gtk_menu_set_active(GTK_MENU(menu),nearfield_sph_radius_index);
   gtk_option_menu_set_menu(GTK_OPTION_MENU(nf_nf_value_menu),menu);
   apply_menu_bg_from_button(menu,nf_nf_value_menu);
}

static void update_nf_value_control(void)
{
   int show=(gainplot==GPnearfield || gainplot==GPnearfieldSph);
   if (nf_nf_value_label) {
      if (show) gtk_widget_show(nf_nf_value_label);
      else gtk_widget_hide(nf_nf_value_label);
   }
   if (nf_nf_value_menu) {
      rebuild_nf_value_menu();
      if (show) gtk_widget_show(nf_nf_value_menu);
      else gtk_widget_hide(nf_nf_value_menu);
   }
}

void cmd_setgp_far(GtkWidget *w,gpointer data) { (void)w; (void)data; apply_gainplot_mode(GPopaque); }
void cmd_setgp_nf(GtkWidget *w,gpointer data) { (void)w; (void)data; apply_gainplot_mode(GPnearfield); }


char *DCnames[]={"no","yes",NULL};

void cmd_setdc(char **p)
{
   distcor=p-DCnames;
   redraw=1;
}


void cmd_current_dbfloor(GtkAdjustment *adj)
{
   current_dbfloor=adj->value;
   if (current_dbfloor<20.0) current_dbfloor=20.0;
   if (current_dbfloor>60.0) current_dbfloor=60.0;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_current_gamma(GtkAdjustment *adj)
{
   current_gamma=adj->value;
   if (current_gamma<0.1) current_gamma=0.1;
   if (current_gamma>3.0) current_gamma=3.0;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_phaseoffset(GtkAdjustment *adj)
{
   phaseoffset=adj->value;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_maxthickness(GtkAdjustment *adj)
{
   maxthickness=(int)(adj->value+0.5);
   if (maxthickness<0) maxthickness=0;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_escale(GtkAdjustment *adj)
{
   escale=adj->value;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_hscale(GtkAdjustment *adj)
{
   hscale=adj->value;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_qscale(GtkAdjustment *adj)
{
   qscale=adj->value;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_iscale(GtkAdjustment *adj)
{
   iscale=adj->value;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void cmd_animfreq(GtkAdjustment *adj)
{
   animfreq=adj->value;
   gtk_widget_grab_focus(gdraw1);
}


void cmd_export_eps_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_postscript(s,draw_all,winsizex,winsizey)) fprintf(stderr,"Error writing postscript\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}

#ifdef HAVE_LIBPNG
void cmd_export_png_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_png(1,s)) fprintf(stderr,"Error writing PNG\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}
#endif


int do_animation(void)
{
   int need_main=0, need_rp=0;

   if (animfreq==0) return 1;
   if (animbusy) return 1;

   /* Current animation belongs to the main structure window.  Near-field
      vector phase animation belongs to the RP window.  Keep the redraw targets
      separate; otherwise selecting Near Field in the RP window forces
      repeated main-window redraws during RP rotation, which can appear as a
      brief structure-position flicker on Win32/GTK2. */
   if (structplot==SPanim && window1open && gdraw1) need_main=1;

   /* Near-field animation is needed only for display styles that actually
      contain vectors.  Heatmap is static, so do not keep redrawing the RP/NF
      window in heatmap mode.  This keeps CPU usage low after buildprep71 made
      vector modes draw every NEC sample. */
   if ((gainplot==GPnearfield || gainplot==GPnearfieldSph) && nearfield_style_mode!=2 && nearfield_vec_scale>0.0 &&
       win3_widget && GTK_WIDGET_VISIBLE(win3_widget) && gdraw3)
      need_rp=1;

   if (!need_main && !need_rp) return 1;

   animphase+=0.002*anim_update_interval*M_PI*animfreq;
   if (animphase>2*M_PI) animphase-=2*M_PI;

   if (need_main) redraw=1;
   if (need_rp) redraw3=1;
   animbusy=1;
   return 1;
}


/* -------------------- event handlers (and their supporting code) for window 2 (frequency plot) ---------------------- */


gint expose_event2(GtkWidget *w,GdkEventExpose *ev,gpointer dummy)
{
   if(ev->count != 0) return TRUE;
   if (w && w->window && gbackg2 && ggc2)
      gdk_draw_drawable(w->window,ggc2,gbackg2,ev->area.x,ev->area.y,ev->area.x,ev->area.y,ev->area.width,ev->area.height);
   return TRUE;
}


gint expose_event1(GtkWidget *w,GdkEventExpose *ev,gpointer dummy)
{
   if(ev->count != 0) return TRUE;
   if (w && w->window && gbackg && ggc)
      gdk_draw_drawable(w->window,ggc,gbackg,ev->area.x,ev->area.y,ev->area.x,ev->area.y,ev->area.width,ev->area.height);
   return TRUE;
}


gint expose_event3(GtkWidget *w,GdkEventExpose *ev,gpointer dummy)
{
   if(ev->count != 0) return TRUE;
   if (w && w->window && gbackg3 && ggc3)
      gdk_draw_drawable(w->window,ggc3,gbackg3,ev->area.x,ev->area.y,ev->area.x,ev->area.y,ev->area.width,ev->area.height);
   return TRUE;
}


gint resize_event2(GtkWidget *w,GdkEventConfigure *ev,gpointer dummy)
{
   if (win2sizex==ev->width && win2sizey==ev->height) return FALSE;
   win2sizex=ev->width;
   win2sizey=ev->height;

   /* Do not destroy/recreate gbackg2 inside configure_event.  A fast resize
      can race with draw_all2(); rebuild the backing pixmap safely at the next
      redraw boundary instead. */
   redraw2_pixmap_dirty=1;
   redraw2=1;
   return FALSE;
}



gint buttonpress_event2(GtkWidget *w,GdkEventButton *ev,gpointer dummy)
{
   int i;
   if (sim_results_tab==0 && plot2_nf1d) {
      if (ev->button==3) {
         nf1d_marker_clear();
         redraw2=1;
         return TRUE;
      }
      if (nf1d_select_marker_at_screen(ev->x,ev->y)) {
         redraw2=1;
         return TRUE;
      }
      return TRUE;
   }
   if (sim_results_tab==1 && sparam_load_for_current_design()) {
      if (sparam_select_marker_from_x(xfreq(ev->x))) {
         redraw2=1;
         return TRUE;
      }
   }
   if (freqplot_swap_var && have_sweep_outputs())
      i=freqindex_visible(xfreq(ev->x));
   else
      i=freqindex_preferred(xfreq(ev->x),rp_out_index_pref);
   if (i<0) return TRUE;
   if (rp_index==i) return TRUE;
   rp_index=i;
   if (rp_index>=0 && rp_index<numneco) {
      rp_out_index_pref=neco[rp_index].out_index;
      freqplot_swap_freq=neco[rp_index].f;
   }
   if (freqplot_swap_var && have_sweep_outputs()) {
      setrpfreq();
      redraw2=1;
      return TRUE;
   }
   refresh_swap_controls();
   setrpfreq();
   return TRUE;
}



gint motion_event2(GtkWidget *w,GdkEventMotion *ev,gpointer dummy)
{
   int pos_x,pos_y;
   unsigned int keys_buttons;

   /* Get the pointer position*/
   gdk_window_get_pointer(w->window, &pos_x, &pos_y, &keys_buttons);

   ev->x = pos_x;
   ev->y = pos_y;
   buttonpress_event2(w,(GdkEventButton*)ev,dummy);
   return TRUE;
}


gint keypress_event2(GtkWidget *w,GdkEventKey *ev,gpointer dummy)
{
   int i;

   switch (ev->keyval) {
      case GDK_Page_Down:
      case GDK_KP_Page_Down:
      case GDK_Down:
      case GDK_KP_Down:
      case GDK_Left:
      case GDK_KP_Left:
         i=rp_index;
         do {
            i--;
            if (i<0) return TRUE;
         } while (neco[i].rp==NULL);
         rp_index=i;
         setrpfreq();
         break;
      case GDK_Page_Up:
      case GDK_KP_Page_Up:
      case GDK_Up:
      case GDK_KP_Up:
      case GDK_Right:
      case GDK_KP_Right:
         i=rp_index;
         do {
            i++;
            if (i>=numneco) return TRUE;
         } while (neco[i].rp==NULL);
         rp_index=i;
         setrpfreq();
         break;
      default:
         return FALSE;
   }
   return TRUE;
}



void cmd_export2_eps_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_postscript(s,draw_all2,win2sizex,win2sizey)) fprintf(stderr,"Error writing postscript\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}

#ifdef HAVE_LIBPNG
void cmd_export2_png_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_png(2,s)) fprintf(stderr,"Error writing PNG\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}
#endif

void cmd_export3_eps_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_postscript(s,draw_all3,winsize3x,winsize3y)) fprintf(stderr,"Error writing postscript\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}

#ifdef HAVE_LIBPNG
void cmd_export3_png_ok(GtkWidget *w, GtkFileSelection *fs)
{
   const char *s;
   s=gtk_file_selection_get_filename(fs);
   if (write_png(3,s)) fprintf(stderr,"Error writing PNG\n");
   gtk_widget_destroy(GTK_WIDGET(fs));
}
#endif

void cmd_export(GtkWidget *ww,void(*f)(),char *ext)
{
   GtkWidget *w;
   char *s,*p;

   w=gtk_file_selection_new("Export");
   gtk_signal_connect(GTK_OBJECT(GTK_FILE_SELECTION (w)->ok_button), "clicked",
      (GtkSignalFunc) f, w);
   gtk_signal_connect_object(GTK_OBJECT(GTK_FILE_SELECTION (w)->cancel_button), "clicked",
      (GtkSignalFunc) gtk_widget_destroy, GTK_OBJECT(w));

   if (!inputfilename) inputfilename="gefans";
   s=mymalloc(strlen(inputfilename)+8);
   strcpy(s,inputfilename);
   p=strrchr(s,'.');
   if (!p) p=s+strlen(s);
   strcpy(p,ext);
   gtk_file_selection_set_filename(GTK_FILE_SELECTION(w),s);
   free(s);

   gtk_widget_show(w);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
   if (gdraw3) gtk_widget_grab_focus(gdraw3);
}

void cmd_export_eps(GtkWidget *ww,void(*f)())
{
   cmd_export(ww,f,".eps");
}

#ifdef HAVE_LIBPNG
void cmd_export_png(GtkWidget *ww,void(*f)())
{
   cmd_export(ww,f,".png");
}
#endif



void cmd_setZ0(GtkEntry *w)
{
   double r;
   const char *q,*p;
   char s[20];

   q=gtk_entry_get_text(w);
   p=strchr(q,'=');
   if (p) p++;
   else p=q;
   r=atof(p);
   if (r>0) {
      int i;
      r0=r;
      for (i=0;i<numneco;i++) { calcswr(neco+i); calc_realized_gain(neco+i); }
      /* Z0 affects NEC SWR and impedance scaling, and also S-parameter
         Smith/readout impedance conversion. */
      redraw2=1;
   }
   sprintf(s,"Z0=%g",r0);
   gtk_entry_set_text(w,s);
}

static void cmd_swap_var(GtkWidget *w,gpointer data)
{
   (void)data;
   freqplot_swap_var = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)) ? 1 : 0;
   if (!have_sweep_outputs() && !(sim_results_tab==1 && sparam_load_for_current_design() && sparam_have_sweep_outputs())) freqplot_swap_var=0;
   redraw2=1;
   refresh_nf1d_controls();
   gtk_widget_grab_focus(gdraw2);
}

static void cmd_sim_results_tab_switch(GtkNotebook *nb,GtkNotebookPage *page,guint page_num,gpointer data)
{
   (void)nb; (void)page; (void)data;
   sim_results_tab = (page_num==1) ? 1 : 0;
   plot2_sparam = (sim_results_tab==1);
   if (sim_results_tab==1) sparam_mark_dirty();
   redraw2=1;
   refresh_swap_controls();
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
}

static int samefreq_local(double a,double b)
{
   double sc=fabs(a)+fabs(b)+1.0;
   return fabs(a-b) < 1e-6*sc;
}

static void update_rp_selection_from_controls(void)
{
   double f;
   int i;
   if (numneco<=0) return;
   if (freqplot_swap_freq>=0) f=freqplot_swap_freq;
   else if (rp_index>=0 && rp_index<numneco) f=neco[rp_index].f;
   else f=neco[0].f;
   i=freqindex_preferred(f,rp_out_index_pref);
   if (i>=0 && i!=rp_index) {
      rp_index=i;
      setrpfreq();
   }
}

static void cmd_swap_freq(GtkWidget *w,gpointer data)
{
   (void)w;
   freqplot_swap_freq = *((double*)data);
   update_rp_selection_from_controls();
   redraw2=1;
   gtk_widget_grab_focus(gdraw2);
}

static void cmd_swap_out(GtkWidget *w,gpointer data)
{
   (void)w;
   rp_out_index_pref = GPOINTER_TO_INT(data);
   update_rp_selection_from_controls();
   redraw2=1;
   gtk_widget_grab_focus(gdraw2);
}

static int get_available_output_sets(int *outidxs,char labels[][128],int maxn)
{
   int i,j,n=0,dup;
   for (i=0;i<numneco;i++) {
      int oi=neco[i].out_index;
      if (oi<0) continue;
      dup=0;
      for (j=0;j<n;j++) if (outidxs[j]==oi) { dup=1; break; }
      if (dup) continue;
      if (n<maxn) {
         outidxs[n]=oi;
         if (neco[i].sweep_label[0]) {
            size_t len = strlen(neco[i].sweep_label);
            if (len >= 127) len = 127;
            memcpy(labels[n], neco[i].sweep_label, len);
            labels[n][len] = 0;
         } else snprintf(labels[n],128,"out%d",oi+1);
      }
      n++;
   }
   return n;
}

static char *NF1DNames[] = { "NE-1D", "NH-1D", NULL };

static void cmd_set_nf1d_field(char **p)
{
   nf1d_field_mode = (p && *p && strcmp(*p,"NH-1D")==0) ? 1 : 0;
   redraw2=1;
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
}

static void refresh_nf1d_controls(void)
{
   int have=nf1d_available_any();
   if (nf1d_button_widget) {
      if (have) gtk_widget_show(nf1d_button_widget);
      else {
         plot2_nf1d=0;
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(nf1d_button_widget),FALSE);
         gtk_widget_hide(nf1d_button_widget);
      }
   }
   if (nf1d_field_menu_widget) {
      if (have && plot2_nf1d) gtk_widget_show(nf1d_field_menu_widget);
      else gtk_widget_hide(nf1d_field_menu_widget);
   }
   if (nf1d_log_button_widget) {
      if (have && plot2_nf1d) gtk_widget_show(nf1d_log_button_widget);
      else gtk_widget_hide(nf1d_log_button_widget);
   }
}

static void refresh_swap_controls(void)
{
   double freqs[512];
   int outidxs[256];
   char labels[256][128];
   int n,i,nout,active_hist=0,active_out_hist=0;

   refresh_nf1d_controls();

   if (sim_results_tab==1 && sparam_load_for_current_design() && sparam_have_sweep_outputs()) n=sparam_get_unique_freqs(freqs,512);
   else n=get_unique_freqs(freqs,512);
   nout=get_available_output_sets(outidxs,labels,256);

   if (freqplot_swap_freq<0 && n>0) freqplot_swap_freq=freqs[0];
   if (rp_out_index_pref<0) {
      if (rp_index>=0 && rp_index<numneco) rp_out_index_pref=neco[rp_index].out_index;
      else if (nout>0) rp_out_index_pref=outidxs[0];
   }

   {
      int have_sweep = (sim_results_tab==0 ? have_sweep_outputs() : (sparam_load_for_current_design() && sparam_have_sweep_outputs()));

      if (swap_var_button) {
         if (have_sweep) gtk_widget_show(swap_var_button);
         else {
            freqplot_swap_var=0;
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(swap_var_button),FALSE);
            gtk_widget_hide(swap_var_button);
         }
      }

      if (swap_freq_menu) {
         GtkWidget *m=gtk_menu_new();
         if (have_sweep) gtk_widget_show(swap_freq_menu);
         else gtk_widget_hide(swap_freq_menu);
         for (i=0;i<n && i<512;i++) {
            GtkWidget *mi;
            char label[64];
            double *pv=(double*)mymalloc(sizeof(double));
            *pv=freqs[i];
            snprintf(label,sizeof(label),"%g MHz",freqs[i]);
            mi=gtk_menu_item_new_with_label(label);
            gtk_menu_append(GTK_MENU(m),mi);
            gtk_widget_show(mi);
            gtk_signal_connect(GTK_OBJECT(mi),"activate",GTK_SIGNAL_FUNC(cmd_swap_freq),(gpointer)pv);
            if (samefreq_local(freqs[i],freqplot_swap_freq)) active_hist=i;
         }
         gtk_option_menu_set_menu(GTK_OPTION_MENU(swap_freq_menu),m);
         if (n>0) gtk_option_menu_set_history(GTK_OPTION_MENU(swap_freq_menu),active_hist);
      }

      if (swap_out_menu) {
         GtkWidget *m=gtk_menu_new();
         if (have_sweep_outputs()) gtk_widget_show(swap_out_menu);
         else gtk_widget_hide(swap_out_menu);
         for (i=0;i<nout && i<256;i++) {
            GtkWidget *mi;
            mi=gtk_menu_item_new_with_label(labels[i]);
            gtk_menu_append(GTK_MENU(m),mi);
            gtk_widget_show(mi);
            gtk_signal_connect(GTK_OBJECT(mi),"activate",GTK_SIGNAL_FUNC(cmd_swap_out),GINT_TO_POINTER(outidxs[i]));
            if (outidxs[i]==rp_out_index_pref) active_out_hist=i;
         }
         gtk_option_menu_set_menu(GTK_OPTION_MENU(swap_out_menu),m);
         if (nout>0) gtk_option_menu_set_history(GTK_OPTION_MENU(swap_out_menu),active_out_hist);
      }

      if (have_sweep && !freqplot_swap_var && have_sweep_outputs()) update_rp_selection_from_controls();
   }
   rebuild_vi_source_menu();

}
static int get_available_vi_sources(void)
{
   int i, n=0;
   for (i=0;i<numneco;i++) if (neco[i].num_vi_sources>n) n=neco[i].num_vi_sources;
   if (n<1) n=1;
   if (n>MAX_VI_SOURCES) n=MAX_VI_SOURCES;
   return n;
}

static void rebuild_vi_source_menu(void)
{
   GtkWidget *m,*w;
   int i, nsrc=get_available_vi_sources();
   char label[32];

   if (!vi_source_button) return;
   m=gtk_menu_new();
   for (i=0;i<nsrc;i++) {
      sprintf(label,"Source %d",i+1);
      w=gtk_menu_item_new_with_label(label);
      gtk_menu_append(GTK_MENU(m),w);
      gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_setvisource_idx), GINT_TO_POINTER(i));
   }
   vi_source_menu=m;
   gtk_menu_attach_to_widget(GTK_MENU(vi_source_menu), vi_source_button, NULL);
   apply_menu_bg_from_button(vi_source_menu,vi_source_button);
}

void cmd_setvisource_idx(GtkWidget *w, gpointer data)
{
   (void)w;
   vi_source_sel = GPOINTER_TO_INT(data);
   update_vi_source_selection();
   redraw2=1;
   gtk_widget_grab_focus(gdraw2);
}


/* -------------------- X and GTK initialisation ------------------------------------------------ */

void getcolor(char *name,GdkColor *xc)
{
   if (depth==1) {          /* on 1bpp displays, choose black for everything except the background */
      if (strcmp(name,C_BG)) name="black";
      else name="white";
   }
   gdk_color_parse(name,xc);
   if (!gdk_colormap_alloc_color(gcm,xc,TRUE,FALSE)) {
      /* if allocation failed, use black */
      gdk_color_black(gcm,xc);
   }
}


/* Function for conversion from hue/lightness/saturation to red/green/blue.
   This function has been copied literally from GTK+ (gtkstyle.c).
   However, I doubt that this has the property of "perceptual uniformity";
   see e.g. Poynton's Color FAQ at
   http://www.inforamp.net/~poynton/notes/colour_and_gamma/ColorFAQ.html .
*/
static void
hls_to_rgb (gdouble *h,
            gdouble *l,
            gdouble *s)
{
  gdouble hue;
  gdouble lightness;
  gdouble saturation;
  gdouble m1, m2;
  gdouble r, g, b;
  
  lightness = *l;
  saturation = *s;
  
  if (lightness <= 0.5)
    m2 = lightness * (1 + saturation);
  else
    m2 = lightness + saturation - lightness * saturation;
  m1 = 2 * lightness - m2;
  
  if (saturation == 0)
    {
      *h = lightness;
      *l = lightness;
      *s = lightness;
    }
  else
    {
      hue = *h + 120;
      while (hue > 360)
        hue -= 360;
      while (hue < 0)
        hue += 360;
      
      if (hue < 60)
        r = m1 + (m2 - m1) * hue / 60;
      else if (hue < 180)
        r = m2;
      else if (hue < 240)
        r = m1 + (m2 - m1) * (240 - hue) / 60;
      else
        r = m1;
      
      hue = *h;
      while (hue > 360)
        hue -= 360;
      while (hue < 0)
        hue += 360;
      
      if (hue < 60)
        g = m1 + (m2 - m1) * hue / 60;
      else if (hue < 180)
        g = m2;
      else if (hue < 240)
        g = m1 + (m2 - m1) * (240 - hue) / 60;
      else
        g = m1;
      
      hue = *h - 120;
      while (hue > 360)
        hue -= 360;
      while (hue < 0)
        hue += 360;
      
      if (hue < 60)
        b = m1 + (m2 - m1) * hue / 60;
      else if (hue < 180)
        b = m2;
      else if (hue < 240)
        b = m1 + (m2 - m1) * (240 - hue) / 60;
      else
        b = m1;
      
      *h = r;
      *l = g;
      *s = b;
    }
}

void get_currents_colors(void)
{
   int i;
   double r,g,b;

   for (i=0;i<NC_phase;i++) {
      r=i*360./NC_phase;
      g=0.5;
      b=1;
      hls_to_rgb(&r,&g,&b);
      c_currents[i].red=r*65535;
      c_currents[i].green=g*65535;
      c_currents[i].blue=b*65535;
      gdk_colormap_alloc_color(gcm,c_currents+i,TRUE,TRUE);
   }
}

static void gain_palette_rgb(double t,double *r,double *g,double *b)
{
   static const struct { double t,r,g,b; } stop[] = {
      {0.00, 0.00, 0.00, 0.55},   /* deep blue */
      {0.12, 0.00, 0.15, 1.00},   /* blue */
      {0.30, 0.00, 0.85, 1.00},   /* cyan */
      {0.48, 0.00, 1.00, 0.25},   /* green */
      {0.66, 1.00, 1.00, 0.00},   /* yellow */
      {0.80, 1.00, 0.55, 0.00},   /* orange */
      {0.92, 1.00, 0.00, 0.05},   /* red */
      {1.00, 1.00, 0.00, 1.00}    /* magenta */
   };
   int i;

   if (t<=0) { *r=stop[0].r; *g=stop[0].g; *b=stop[0].b; return; }
   if (t>=1) { *r=stop[7].r; *g=stop[7].g; *b=stop[7].b; return; }

   for (i=1;i<8;i++) if (t<=stop[i].t) {
      double u=(t-stop[i-1].t)/(stop[i].t-stop[i-1].t);
      *r=stop[i-1].r + u*(stop[i].r-stop[i-1].r);
      *g=stop[i-1].g + u*(stop[i].g-stop[i-1].g);
      *b=stop[i-1].b + u*(stop[i].b-stop[i-1].b);
      return;
   }

   *r=stop[7].r; *g=stop[7].g; *b=stop[7].b;
}

void get_gain_colors(void)
{
   int i;
   for (i=0;i<NC_gain;i++) {
      double t=(NC_gain<=1)?1.0:((double)i/(NC_gain-1));
      double r,g,b;
      gain_palette_rgb(t,&r,&g,&b);
      c_gaingrad[i].red=r*65535;
      c_gaingrad[i].green=g*65535;
      c_gaingrad[i].blue=b*65535;
      gdk_colormap_alloc_color(gcm,c_gaingrad+i,TRUE,TRUE);
   }
}




static char *settings_ini_filename(void)
{
   char *self,*dir,*p;
   self=self_exe_path_dup();
   dir=dir_name_dup(self);
   p=mymalloc(strlen(dir)+32);
   sprintf(p,"%s/settings.ini",dir);
   free(self);
   free(dir);
   return p;
}

static int parse_bool_value(const char *s,int fallback)
{
   if (!s) return fallback;
   while (*s && isspace((unsigned char)*s)) s++;
   if (!*s) return fallback;
   if (!strcasecmp(s,"1") || !strcasecmp(s,"yes") || !strcasecmp(s,"true") || !strcasecmp(s,"on")) return 1;
   if (!strcasecmp(s,"0") || !strcasecmp(s,"no") || !strcasecmp(s,"false") || !strcasecmp(s,"off")) return 0;
   return atoi(s)!=0;
}

static void apply_settings_key_value(const char *key,const char *value)
{
   if (!key || !value) return;
   if (!strcasecmp(key,"dark_background")) darkbg=parse_bool_value(value,darkbg);
   else if (!strcasecmp(key,"extended_menu")) extended_menu=parse_bool_value(value,extended_menu);
   else if (!strcasecmp(key,"free_3d_trackball_rotation")) free_3d_trackball_rotation=parse_bool_value(value,free_3d_trackball_rotation);
   else if (!strcasecmp(key,"front_peel_zoom_enabled")) peel_zoom_enabled=parse_bool_value(value,peel_zoom_enabled);
   else if (!strcasecmp(key,"front_peel_zoom_start")) {
      double v=atof(value);
      if (v>=0.5 && v<=80.0) peel_zoom_start=v;
   } else if (!strcasecmp(key,"mouse_wheel_zoom_step")) {
      double v=atof(value);
      if (v>=0.80 && v<=1.50) mouse_wheel_zoom_step=v;
   } else if (!strcasecmp(key,"sim_results_font_scale")) {
      double v=atof(value);
      if (v>=0.8 && v<=1.6) sim_font_scale=v;
   } else if (!strcasecmp(key,"large_model_fast_threshold")) {
      int v=atoi(value);
      if (v>=0 && v<=200000) large_model_fast_threshold=v;
   } else if (!strcasecmp(key,"main_window_width")) {
      int v=atoi(value);
      if (v>=400 && v<=5000) winsizex=v;
   } else if (!strcasecmp(key,"main_window_height")) {
      int v=atoi(value);
      if (v>=300 && v<=5000) winsizey=v;
   } else if (!strcasecmp(key,"sim_results_width")) {
      int v=atoi(value);
      if (v>=500 && v<=6000) win2sizex=v;
   } else if (!strcasecmp(key,"sim_results_height")) {
      int v=atoi(value);
      if (v>=300 && v<=5000) win2sizey=v;
   } else if (!strcasecmp(key,"rp_window_width")) {
      int v=atoi(value);
      if (v>=300 && v<=5000) winsize3x=v;
   } else if (!strcasecmp(key,"rp_window_height")) {
      int v=atoi(value);
      if (v>=300 && v<=5000) winsize3y=v;
   }
}

static void load_settings_ini_if_present(void)
{
   char *path=settings_ini_filename();
   FILE *f=fopen(path,"r");
   char line[1024];
   if (!f) { free(path); return; }
   while (fgets(line,sizeof(line),f)) {
      char *eq,*key,*value,*comment;
      comment=strchr(line,'#'); if (comment) *comment=0;
      comment=strchr(line,';'); if (comment) *comment=0;
      trim_line(line);
      if (!line[0] || line[0]=='[') continue;
      eq=strchr(line,'=');
      if (!eq) continue;
      *eq=0;
      key=line; value=eq+1;
      trim_line(key); trim_line(value);
      apply_settings_key_value(key,value);
   }
   fclose(f);
   free(path);
}

static void cmd_save_settings_ini(GtkWidget *w,gpointer data)
{
   char *path=settings_ini_filename();
   FILE *f=fopen(path,"w");
   (void)w; (void)data;
   if (!f) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
         "Could not write settings.ini:\n%s", path);
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
      free(path);
      return;
   }
   if (win1_widget) gtk_window_get_size(GTK_WINDOW(win1_widget),&winsizex,&winsizey);
   if (win2_widget) gtk_window_get_size(GTK_WINDOW(win2_widget),&win2sizex,&win2sizey);
   if (win3_widget) gtk_window_get_size(GTK_WINDOW(win3_widget),&winsize3x,&winsize3y);
   fprintf(f,"# GEFANS settings.ini written by %s\n",VERSION);
   fprintf(f,"# Delete this file to use built-in defaults.\n\n");
   fprintf(f,"dark_background=%d\n",darkbg?1:0);
   fprintf(f,"extended_menu=%d\n",extended_menu?1:0);
   fprintf(f,"free_3d_trackball_rotation=%d\n",free_3d_trackball_rotation?1:0);
   fprintf(f,"front_peel_zoom_enabled=%d\n",peel_zoom_enabled?1:0);
   fprintf(f,"front_peel_zoom_start=%.6g\n",peel_zoom_start);
   fprintf(f,"mouse_wheel_zoom_step=%.6g\n",mouse_wheel_zoom_step);
   fprintf(f,"sim_results_font_scale=%.6g\n",sim_font_scale);
   fprintf(f,"large_model_fast_threshold=%d\n",large_model_fast_threshold);
   fprintf(f,"main_window_width=%d\n",winsizex);
   fprintf(f,"main_window_height=%d\n",winsizey);
   fprintf(f,"sim_results_width=%d\n",win2sizex);
   fprintf(f,"sim_results_height=%d\n",win2sizey);
   fprintf(f,"rp_window_width=%d\n",winsize3x);
   fprintf(f,"rp_window_height=%d\n",winsize3y);
   fclose(f);
   {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
         "Settings saved to:\n%s", path);
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
   }
   free(path);
}

void apply_bgmode_colors(void)
{
   if (darkbg) {
      getcolor("black",&c_bg);
      getcolor("white",&c_axis);
      getcolor("gray85",&c_scale);
   } else {
      getcolor("white",&c_bg);
      getcolor(C_AXIS,&c_axis);
      getcolor(C_SCALE,&c_scale);
   }
}

static void sync_settings_dialog_controls(void)
{
   if (settings_bg_black_radio && GTK_TOGGLE_BUTTON(settings_bg_black_radio)->active!=(darkbg ? TRUE : FALSE))
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_bg_black_radio), darkbg ? TRUE : FALSE);
   if (settings_bg_white_radio && GTK_TOGGLE_BUTTON(settings_bg_white_radio)->active!=(darkbg ? FALSE : TRUE))
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_bg_white_radio), darkbg ? FALSE : TRUE);
   if (settings_extended_menu_check && GTK_TOGGLE_BUTTON(settings_extended_menu_check)->active!=(extended_menu ? TRUE : FALSE))
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_extended_menu_check), extended_menu ? TRUE : FALSE);
   if (settings_peel_enable_check && GTK_TOGGLE_BUTTON(settings_peel_enable_check)->active!=(peel_zoom_enabled ? TRUE : FALSE))
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_peel_enable_check), peel_zoom_enabled ? TRUE : FALSE);
   if (settings_free_trackball_check && GTK_TOGGLE_BUTTON(settings_free_trackball_check)->active!=(free_3d_trackball_rotation ? TRUE : FALSE))
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(settings_free_trackball_check), free_3d_trackball_rotation ? TRUE : FALSE);
   if (peel_zoom_adj_global && fabs(peel_zoom_adj_global->value-peel_zoom_start)>1e-9)
      gtk_adjustment_set_value(peel_zoom_adj_global, peel_zoom_start);
   if (wheel_zoom_adj_global && fabs(wheel_zoom_adj_global->value-mouse_wheel_zoom_step)>1e-9)
      gtk_adjustment_set_value(wheel_zoom_adj_global, mouse_wheel_zoom_step);
   if (sim_font_scale_adj_global && fabs(sim_font_scale_adj_global->value-sim_font_scale)>1e-9)
      gtk_adjustment_set_value(sim_font_scale_adj_global, sim_font_scale);
   if (large_fast_threshold_adj_global && fabs(large_fast_threshold_adj_global->value-large_model_fast_threshold)>1e-9)
      gtk_adjustment_set_value(large_fast_threshold_adj_global, large_model_fast_threshold);
}

static void cmd_settings_bg_radio(GtkWidget *w, gpointer data)
{
   if (!GTK_TOGGLE_BUTTON(w)->active) return;
   darkbg = GPOINTER_TO_INT(data) ? 1 : 0;
   apply_bgmode_colors();
   redraw=1;
   redraw2=1;
   redraw3=1;
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

static void cmd_settings_extended_menu(GtkWidget *w, gpointer data)
{
   (void)data;
   extended_menu = GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   update_extended_menu_visibility();
}

static void cmd_settings_free_trackball(GtkWidget *w, gpointer data)
{
   (void)data;
   free_3d_trackball_rotation = GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

static void update_extended_menu_visibility(void)
{
   int i;
   for (i=0;i<5;i++) if (view_extended_items[i]) {
      if (extended_menu) gtk_widget_show(view_extended_items[i]);
      else gtk_widget_hide(view_extended_items[i]);
   }
   if (current_extended_item) {
      if (extended_menu) gtk_widget_show(current_extended_item);
      else gtk_widget_hide(current_extended_item);
   }
}

void cmd_mouse_wheel_zoom_step(GtkAdjustment *adj)
{
   mouse_wheel_zoom_step=adj->value;
   if (mouse_wheel_zoom_step<0.80) mouse_wheel_zoom_step=0.80;
   if (mouse_wheel_zoom_step>1.50) mouse_wheel_zoom_step=1.50;
   /* no redraw is needed: the value is used by the next wheel event */
}

static double snap_sim_font_scale(double v)
{
   static const double vals[]={0.8,1.0,1.2,1.4,1.6};
   int i,ib=0;
   double db=fabs(v-vals[0]);
   for (i=1;i<5;i++) {
      double d=fabs(v-vals[i]);
      if (d<db) { db=d; ib=i; }
   }
   return vals[ib];
}

void cmd_sim_results_font_scale(GtkAdjustment *adj)
{
   double v=snap_sim_font_scale(adj->value);
   sim_font_scale=v;
   if (fabs(adj->value-v)>1e-9)
      gtk_adjustment_set_value(adj,v);
   redraw2=1;
}

void cmd_large_model_fast_threshold(GtkAdjustment *adj)
{
   int v=(int)(adj->value+0.5);
   if (v<0) v=0;
   if (v>200000) v=200000;
   large_model_fast_threshold=v;
   if (fabs(adj->value-v)>1e-9)
      gtk_adjustment_set_value(adj,v);
}

static gint settings_dialog_delete_event(GtkWidget *w,GdkEvent *ev,gpointer data)
{
   gtk_widget_hide(w);
   return TRUE;
}

static void settings_dialog_response(GtkDialog *dialog,gint response,gpointer data)
{
   if (response==GTK_RESPONSE_HELP) {
      cmd_help_settings_window(GTK_WIDGET(dialog),data);
      return;
   }
   gtk_widget_hide(GTK_WIDGET(dialog));
}

static GtkWidget *create_settings_dialog(void)
{
   GtkWidget *dialog,*content,*section,*inner,*row,*w;
   GtkObject *adj;

   dialog=gtk_dialog_new_with_buttons("Settings", win1_widget?GTK_WINDOW(win1_widget):NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_STOCK_HELP, GTK_RESPONSE_HELP,
      GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);
   g_signal_connect(G_OBJECT(dialog), "delete_event", G_CALLBACK(settings_dialog_delete_event), NULL);
   g_signal_connect(G_OBJECT(dialog), "response", G_CALLBACK(settings_dialog_response), NULL);

   content=GTK_DIALOG(dialog)->vbox;
   gtk_container_set_border_width(GTK_CONTAINER(content), 8);

   section=gtk_frame_new("Background");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_vbox_new(FALSE, 6);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   row=gtk_hbox_new(FALSE, 16);
   gtk_box_pack_start(GTK_BOX(inner), row, FALSE, FALSE, 0);
   settings_bg_black_radio=gtk_radio_button_new_with_label(NULL, "Black");
   gtk_box_pack_start(GTK_BOX(row), settings_bg_black_radio, FALSE, FALSE, 0);
   settings_bg_white_radio=gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(settings_bg_black_radio), "White");
   gtk_box_pack_start(GTK_BOX(row), settings_bg_white_radio, FALSE, FALSE, 0);
   g_signal_connect(G_OBJECT(settings_bg_black_radio), "toggled", G_CALLBACK(cmd_settings_bg_radio), GINT_TO_POINTER(1));
   g_signal_connect(G_OBJECT(settings_bg_white_radio), "toggled", G_CALLBACK(cmd_settings_bg_radio), GINT_TO_POINTER(0));

   section=gtk_frame_new("Menu");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_vbox_new(FALSE, 6);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   settings_extended_menu_check=gtk_check_button_new_with_label("Extended menu");
   gtk_box_pack_start(GTK_BOX(inner), settings_extended_menu_check, FALSE, FALSE, 0);
   g_signal_connect(G_OBJECT(settings_extended_menu_check), "toggled", G_CALLBACK(cmd_settings_extended_menu), NULL);

   section=gtk_frame_new("Rotation");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_vbox_new(FALSE, 6);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   settings_free_trackball_check=gtk_check_button_new_with_label("Free 3D trackball rotation");
   gtk_box_pack_start(GTK_BOX(inner), settings_free_trackball_check, FALSE, FALSE, 0);
   g_signal_connect(G_OBJECT(settings_free_trackball_check), "toggled", G_CALLBACK(cmd_settings_free_trackball), NULL);

   section=gtk_frame_new("Front Peel Zoom");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_vbox_new(FALSE, 6);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   settings_peel_enable_check=gtk_check_button_new_with_label("enable");
   gtk_box_pack_start(GTK_BOX(inner), settings_peel_enable_check, FALSE, FALSE, 0);
   g_signal_connect(G_OBJECT(settings_peel_enable_check), "toggled", G_CALLBACK(cmd_peel_zoom_enable), NULL);
   adj = gtk_adjustment_new( peel_zoom_start, 0.5, 80.0, 0.25, 1.0, 0.0 );
   peel_zoom_adj_global = GTK_ADJUSTMENT(adj);
   gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_peel_zoom_start), (gpointer)NULL);
   w = gtk_hscale_new(GTK_ADJUSTMENT(adj));
   gtk_scale_set_digits(GTK_SCALE(w), 2);
   gtk_scale_set_draw_value(GTK_SCALE(w), TRUE);
   gtk_range_set_update_policy(GTK_RANGE(w), GTK_UPDATE_CONTINUOUS);
   gtk_box_pack_start(GTK_BOX(inner), w, TRUE, TRUE, 0);

   section=gtk_frame_new("Mouse Wheel Zoom Speed");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_vbox_new(FALSE, 6);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   adj = gtk_adjustment_new( mouse_wheel_zoom_step, 0.8, 1.5, 0.01, 0.05, 0.0 );
   wheel_zoom_adj_global = GTK_ADJUSTMENT(adj);
   gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_mouse_wheel_zoom_step), (gpointer)NULL);
   w = gtk_hscale_new(GTK_ADJUSTMENT(adj));
   gtk_scale_set_digits(GTK_SCALE(w), 2);
   gtk_scale_set_draw_value(GTK_SCALE(w), TRUE);
   gtk_range_set_update_policy(GTK_RANGE(w), GTK_UPDATE_CONTINUOUS);
   gtk_box_pack_start(GTK_BOX(inner), w, TRUE, TRUE, 0);

   section=gtk_frame_new("Sim Results Font Size");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_hbox_new(FALSE, 8);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   gtk_box_pack_start(GTK_BOX(inner), gtk_label_new("Scale"), FALSE, FALSE, 0);
   sim_font_scale=snap_sim_font_scale(sim_font_scale);
   adj = gtk_adjustment_new( sim_font_scale, 0.8, 1.6, 0.2, 0.2, 0.0 );
   sim_font_scale_adj_global = GTK_ADJUSTMENT(adj);
   gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_sim_results_font_scale), (gpointer)NULL);
   w = gtk_spin_button_new(GTK_ADJUSTMENT(adj), 0.2, 1);
   gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(w), TRUE);
   gtk_spin_button_set_snap_to_ticks(GTK_SPIN_BUTTON(w), TRUE);
   gtk_spin_button_set_update_policy(GTK_SPIN_BUTTON(w), GTK_UPDATE_IF_VALID);
   gtk_box_pack_start(GTK_BOX(inner), w, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(inner), gtk_label_new("(0.8, 1.0, 1.2, 1.4, 1.6)"), FALSE, FALSE, 0);


#ifdef _WIN32
   section=gtk_frame_new("Windows Large Model Fast Rotate");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_hbox_new(FALSE, 8);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   gtk_box_pack_start(GTK_BOX(inner), gtk_label_new("Threshold (segments+patches)"), FALSE, FALSE, 0);
   adj = gtk_adjustment_new( large_model_fast_threshold, 0.0, 200000.0, 1000.0, 10000.0, 0.0 );
   large_fast_threshold_adj_global = GTK_ADJUSTMENT(adj);
   gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_large_model_fast_threshold), (gpointer)NULL);
   w = gtk_spin_button_new(GTK_ADJUSTMENT(adj), 1000.0, 0);
   gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(w), TRUE);
   gtk_spin_button_set_update_policy(GTK_SPIN_BUTTON(w), GTK_UPDATE_IF_VALID);
   gtk_box_pack_start(GTK_BOX(inner), w, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(inner), gtk_label_new("0 disables fast preview"), FALSE, FALSE, 0);
#endif

   section=gtk_frame_new("Settings File");
   gtk_box_pack_start(GTK_BOX(content), section, FALSE, FALSE, 6);
   inner=gtk_hbox_new(FALSE, 8);
   gtk_container_set_border_width(GTK_CONTAINER(inner), 8);
   gtk_container_add(GTK_CONTAINER(section), inner);
   w=gtk_button_new_with_label("Save settings.ini");
   gtk_box_pack_start(GTK_BOX(inner), w, FALSE, FALSE, 0);
   g_signal_connect(G_OBJECT(w), "clicked", G_CALLBACK(cmd_save_settings_ini), NULL);
   gtk_box_pack_start(GTK_BOX(inner), gtk_label_new("Loaded automatically from the GEFANS executable folder if present."), FALSE, FALSE, 0);

   sync_settings_dialog_controls();
   return dialog;
}

static void cmd_open_settings(GtkWidget *w,gpointer *dummy)
{
   char title[256];
   if (!settings_dialog_widget) settings_dialog_widget=create_settings_dialog();
   sync_settings_dialog_controls();
   if (design_title_name() && *design_title_name()) snprintf(title,sizeof(title),"GEFANS %s - Settings - %s",VERSION,design_title_name());
   else snprintf(title,sizeof(title),"GEFANS %s - Settings",VERSION);
   gtk_window_set_title(GTK_WINDOW(settings_dialog_widget), title);
   gtk_widget_show_all(settings_dialog_widget);
   gtk_widget_realize(settings_dialog_widget);
   set_gefans_window_icon(settings_dialog_widget);
   gtk_window_present(GTK_WINDOW(settings_dialog_widget));
}


static const char *solver_entry_keys[3][3]={
   {"nec2_sequential","nec2_multithread","nec2_gpu"},
   {"nec4_sequential","nec4_multithread","nec4_gpu"},
   {"nec5_sequential","nec5_multithread","nec5_gpu"}
};

static char *solvers_init_filename(void)
{
   char *self,*dir,*p;
   self=self_exe_path_dup();
   dir=dir_name_dup(self);
   p=mymalloc(strlen(dir)+32);
   sprintf(p,"%s/solvers.init",dir);
   free(self);
   free(dir);
   return p;
}

static void trim_line(char *s)
{
   char *p=s;
   size_t n;
   while (*p && isspace((unsigned char)*p)) p++;
   if (p!=s) memmove(s,p,strlen(p)+1);
   n=strlen(s);
   while (n>0 && isspace((unsigned char)s[n-1])) s[--n]=0;
}

static void set_entry_text_safe(GtkWidget *entry,const char *value)
{
   if (entry && GTK_IS_ENTRY(entry)) gtk_entry_set_text(GTK_ENTRY(entry), value?value:"");
}

static const char *entry_text_safe(GtkWidget *entry)
{
   if (entry && GTK_IS_ENTRY(entry)) return gtk_entry_get_text(GTK_ENTRY(entry));
   return "";
}

static int use_internal_nec2_solver(void)
{
   return internal_nec2_check && GTK_TOGGLE_BUTTON(internal_nec2_check)->active;
}

static int text_is_empty(const char *s)
{
   return (!s || !*s);
}

static int file_exists_for_solver(const char *dir,const char *exe)
{
   char path[4096];
   if (text_is_empty(exe)) return 0;
   /* Absolute paths or paths with separators are checked as typed. */
   if (exe[0]=='/' || strchr(exe,'/') || strchr(exe,'\\')) return access(exe,F_OK)==0;
   if (!text_is_empty(dir)) snprintf(path,sizeof(path),"%s/%s",dir,exe);
   else snprintf(path,sizeof(path),"%s",exe);
   return access(path,F_OK)==0;
}

static int validate_solvers_init_entries(int show_error)
{
   const char *dir=entry_text_safe(solver_dir_entry);
   char missing[4096];
   int i,j, any=0;
   missing[0]=0;
   for (i=0;i<4;i++) sim_solver_available[i]=0;
   for (i=0;i<3;i++) {
      if (i==0 && use_internal_nec2_solver()) {
         for (j=0;j<3;j++) sim_solver_mode_available[i][j]=0;
         continue;
      }
      for (j=0;j<3;j++) {
         const char *exe=entry_text_safe(solver_entries[i][j]);
         sim_solver_mode_available[i][j]=0;
         if (text_is_empty(exe)) continue;
         if (file_exists_for_solver(dir,exe)) { sim_solver_available[i]=1; sim_solver_mode_available[i][j]=1; any=1; }
         else if (strlen(missing)<sizeof(missing)-512) {
            char line[512];
            snprintf(line,sizeof(line),"  %s/%s\n", text_is_empty(dir)?".":dir, exe);
            strncat(missing,line,sizeof(missing)-strlen(missing)-1);
         }
      }
   }
   if (use_internal_nec2_solver()) {
      sim_solver_available[0]=1;
      sim_solver_mode_available[0][0]=1;
      sim_solver_mode_available[0][1]=gefans_nec2c_lapack_enabled() ? 1 : 0;
      any=1;
   }
   {
      const char *exe=entry_text_safe(server_solver_entry);
      if (!text_is_empty(exe)) {
         if (file_exists_for_solver(dir,exe)) { sim_solver_available[3]=1; any=1; }
         else if (strlen(missing)<sizeof(missing)-512) {
            char line[512];
            snprintf(line,sizeof(line),"  %s/%s\n", text_is_empty(dir)?".":dir, exe);
            strncat(missing,line,sizeof(missing)-strlen(missing)-1);
         }
      }
   }
   if (show_error && missing[0]) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
         "Some solvers from solvers.init were not found in the solvers directory:\n%s", missing);
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
   }
   if (!any && show_error) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
         "solvers.init was loaded, but no valid solver executable was found.");
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
   }
   return any;
}

static void select_first_available_solver_radio(void)
{
   int order[4]={2,0,1,3}; /* Prefer NEC5 when present. */
   int k,i;
   for (k=0;k<4;k++) {
      i=order[k];
      if (sim_solver_available[i] && sim_solver_radio[i]) {
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_solver_radio[i]), TRUE);
         return;
      }
   }
}

static int load_solvers_init_file(int show_error)
{
   char *path=solvers_init_filename();
   FILE *f=fopen(path,"r");
   char line[1024];
   int i,j;

   solvers_init_loaded=0;
   { int k,j; for (k=0;k<4;k++) sim_solver_available[k]=0; for (k=0;k<3;k++) for (j=0;j<3;j++) sim_solver_mode_available[k][j]=0; }
   if (!f) {
      /* No solvers.init is not an error when the embedded NEC2 solver is
         enabled by default.  In that case GEFANS can still run NEC2 using
         itself as the solver executable, while external NEC4/NEC5/Server
         entries simply remain unavailable until the user saves a solvers.init. */
      solvers_init_loaded=validate_solvers_init_entries(0);
      if (!solvers_init_loaded && show_error) {
         GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
            GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
            "solvers.init was not found in the GEFANS executable folder:\n%s", path);
         gtk_dialog_run(GTK_DIALOG(dlg));
         gtk_widget_destroy(dlg);
      }
      free(path);
      return solvers_init_loaded;
   }

   while (fgets(line,sizeof(line),f)) {
      char *eq;
      trim_line(line);
      if (!line[0] || line[0]=='#') continue;
      eq=strchr(line,'=');
      if (!eq) continue;
      *eq++=0;
      trim_line(line);
      trim_line(eq);
      if (!strcmp(line,"solvers_directory")) set_entry_text_safe(solver_dir_entry,eq);
      else if (!strcmp(line,"use_internal_nec2")) { if (internal_nec2_check) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(internal_nec2_check), atoi(eq)!=0); }
      else if (!strcmp(line,"internal_nec2_threads")) set_entry_text_safe(internal_nec2_threads_entry,eq);
      else if (!strcmp(line,"server")) set_entry_text_safe(server_solver_entry,eq);
      else {
         for (i=0;i<3;i++) for (j=0;j<3;j++)
            if (!strcmp(line,solver_entry_keys[i][j])) set_entry_text_safe(solver_entries[i][j],eq);
      }
   }
   fclose(f);
   free(path);
   solvers_init_loaded=validate_solvers_init_entries(show_error);
   return solvers_init_loaded;
}

static void save_solvers_init_file(GtkWidget *w,gpointer data)
{
   char *path=solvers_init_filename();
   FILE *f=fopen(path,"w");
   int i,j;
   if (!f) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
         "Could not write solvers.init:\n%s", path);
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
      free(path);
      return;
   }

   fprintf(f,"# GEFANS solvers init file\n");
   fprintf(f,"solvers_directory=%s\n",entry_text_safe(solver_dir_entry));
   fprintf(f,"use_internal_nec2=%d\n",use_internal_nec2_solver()?1:0);
   fprintf(f,"internal_nec2_threads=%s\n",entry_text_safe(internal_nec2_threads_entry));
   for (i=0;i<3;i++) for (j=0;j<3;j++)
      fprintf(f,"%s=%s\n",solver_entry_keys[i][j],entry_text_safe(solver_entries[i][j]));
   fprintf(f,"server=%s\n",entry_text_safe(server_solver_entry));
   fclose(f);
   solvers_init_loaded=validate_solvers_init_entries(1);
   update_simulation_sensitivity();

   {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget?GTK_WINDOW(win1_widget):NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
         "Saved solvers.init:\n%s", path);
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
   }
   free(path);
}


static void sim_log_clear(void)
{
   if (sim_log_textview) {
      GtkTextBuffer *b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(sim_log_textview));
      gtk_text_buffer_set_text(b,"",-1);
   }
}

static void sim_log_append(const char *text)
{
   if (sim_log_textview && text) {
      GtkTextBuffer *b=gtk_text_view_get_buffer(GTK_TEXT_VIEW(sim_log_textview));
      GtkTextIter end;
      gtk_text_buffer_get_end_iter(b,&end);
      gtk_text_buffer_insert(b,&end,text,-1);
   }
}

static void sim_log_append_simulation_time(time_t t0)
{
   time_t t1;
   long sec;
   char buf[64];
   if (!t0) return;
   t1=time(NULL);
   sec=(long)difftime(t1,t0);
   if (sec<0) sec=0;
   snprintf(buf,sizeof(buf),"\nSimulation Time: %02ld:%02ld:%02ld\n",
      sec/3600,(sec/60)%60,sec%60);
   sim_log_append(buf);
}

static char *shell_quote_dup(const char *s)
{
   const char *p;
   char *q,*r;
#ifdef _WIN32
   /* Command line arguments are ultimately passed to cmd.exe /C via
      CreateProcessA.  Do not backslash-escape Windows path separators
      here: C:\dir must remain C:\dir, not C:\\dir.  We only quote the
      argument and preserve embedded quotes as best as possible. */
   size_t n=3;
   if (!s) s="";
   for (p=s; *p; p++) n += (*p=='"') ? 2 : 1;
   r=q=mymalloc(n);
   *q++='"';
   for (p=s; *p; p++) {
      if (*p=='"') *q++='\\';
      *q++=*p;
   }
   *q++='"';
   *q=0;
   return r;
#else
   size_t n=3;
   if (!s) s="";
   for (p=s; *p; p++) n += (*p=='\'') ? 4 : 1;
   r=q=mymalloc(n);
   *q++='\'';
   for (p=s; *p; p++) {
      if (*p=='\'') { memcpy(q,"'\\''",4); q+=4; }
      else *q++=*p;
   }
   *q++='\'';
   *q=0;
   return r;
#endif
}

#ifdef _WIN32
static char *cmd_quote_dup(const char *s)
{
   const char *p;
   char *q,*r;
   size_t n=3;
   if (!s) s="";
   for (p=s; *p; p++) n += (*p=='"') ? 2 : 1;
   r=q=mymalloc(n);
   *q++='"';
   for (p=s; *p; p++) {
      if (*p=='"') *q++='\\';
      *q++=*p;
   }
   *q++='"';
   *q=0;
   return r;
}
#endif

static char *path_join_dup(const char *dir,const char *exe)
{
   char *p;
   if (text_is_empty(exe)) return NULL;
   if (exe[0]=='/' || strchr(exe,'/') || strchr(exe,'\\') || text_is_empty(dir)) {
      p=mymalloc(strlen(exe)+1); strcpy(p,exe); return p;
   }
   p=mymalloc(strlen(dir)+strlen(exe)+2);
   sprintf(p,"%s/%s",dir,exe);
   return p;
}

static char *solver_path_dup_from_dir(const char *dir,const char *exe)
{
   return path_join_dup(dir,exe);
}

static char *out_name_from_nec_dup(const char *nec)
{
   char *p,*dot;
   if (!nec) return NULL;
   p=mymalloc(strlen(nec)+8);
   strcpy(p,nec);
   dot=strrchr(p,'.');
   if (dot && !strcasecmp(dot,".nec")) strcpy(dot,".out");
   else strcat(p,".out");
   return p;
}

static char *dir_name_dup(const char *path)
{
   char *p,*s1,*s2,*slash;
   if (!path || !*path) { p=mymalloc(2); strcpy(p,"."); return p; }
   p=mymalloc(strlen(path)+1);
   strcpy(p,path);
   s1=strrchr(p,'/');
   s2=strrchr(p,'\\');
   slash = (s1 && s2) ? ((s1>s2)?s1:s2) : (s1?s1:s2);
   if (!slash) { strcpy(p,"."); return p; }
   if (slash==p) { slash[1]=0; return p; }
   *slash=0;
   return p;
}

static char *base_name_dup(const char *path)
{
   const char *b,*s1,*s2;
   char *p;
   if (!path || !*path) { p=mymalloc(1); p[0]=0; return p; }
   s1=strrchr(path,'/');
   s2=strrchr(path,'\\');
   b = (s1 && s2) ? ((s1>s2)?s1:s2) : (s1?s1:s2);
   b = b ? b+1 : path;
   p=mymalloc(strlen(b)+1);
   strcpy(p,b);
   return p;
}

static char *self_exe_path_dup(void)
{
   char buf[4096];
#ifdef _WIN32
   DWORD n=GetModuleFileNameA(NULL,buf,sizeof(buf)-1);
   if (n>0 && n<sizeof(buf)-1) {
      buf[n]=0;
      return strdup(buf);
   }
#else
   ssize_t n;
#ifdef __linux__
   n=readlink("/proc/self/exe",buf,sizeof(buf)-1);
   if (n>0) {
      buf[n]=0;
      return strdup(buf);
   }
#endif
#endif
   if (g_argv && g_argc>0 && g_argv[0] && strchr(g_argv[0],'/'))
      return strdup(g_argv[0]);
   if (g_argv && g_argc>0 && g_argv[0]) {
      char cwd[4096];
#ifdef _WIN32
      if (!_getcwd(cwd,sizeof(cwd)-1)) strcpy(cwd,".");
#else
      if (!getcwd(cwd,sizeof(cwd)-1)) strcpy(cwd,".");
#endif
      cwd[sizeof(cwd)-1]=0;
      return path_join_dup(cwd,g_argv[0]);
   }
   return strdup("./gefans");
}

static int selected_solver_family(void)
{
   int i;
   for (i=0;i<4;i++) if (sim_solver_radio[i] && GTK_TOGGLE_BUTTON(sim_solver_radio[i])->active) return i;
   return 2;
}

static char *selected_solver_path_dup(void)
{
   int fam=selected_solver_family();
   int col=0;
   if (fam==0 && use_internal_nec2_solver()) return self_exe_path_dup();
   const char *dir=entry_text_safe(solver_dir_entry);
   const char *exe="";
   if (fam==3) exe=entry_text_safe(server_solver_entry);
   else {
      if (sim_gpu_radio && GTK_TOGGLE_BUTTON(sim_gpu_radio)->active) col=2;
      else if (sim_multithread_radio && GTK_TOGGLE_BUTTON(sim_multithread_radio)->active) col=1;
      else col=0;
      exe=entry_text_safe(solver_entries[fam][col]);
   }
   return solver_path_dup_from_dir(dir,exe);
}

static int gefans_default_thread_count(void)
{
#ifdef _WIN32
   SYSTEM_INFO si;
   GetSystemInfo(&si);
   return si.dwNumberOfProcessors > 0 ? (int)si.dwNumberOfProcessors : 2;
#else
   long n = sysconf(_SC_NPROCESSORS_ONLN);
   return n > 0 ? (int)n : 2;
#endif
}

static int gefans_internal_nec2_thread_count(void)
{
   const char *txt=entry_text_safe(internal_nec2_threads_entry);
   char *endp=NULL;
   long n;
   if (!txt || !*txt) return gefans_default_thread_count();
   n=strtol(txt,&endp,10);
   if (endp==txt || n<=0) return gefans_default_thread_count();
   if (n>256) n=256;
   return (int)n;
}

static char *solver_dir_for_path_env_dup(void)
{
   const char *dir=entry_text_safe(solver_dir_entry);
   char cwd[4096];
   char *p;
   if (dir && *dir) {
      p=mymalloc(strlen(dir)+1);
      strcpy(p,dir);
      return p;
   }
   if (!getcwd(cwd,sizeof(cwd)-1)) strcpy(cwd,".");
   cwd[sizeof(cwd)-1]=0;
   p=mymalloc(strlen(cwd)+1);
   strcpy(p,cwd);
   return p;
}


static int count_frequency_sections_in_file(const char *path)
{
   FILE *f;
   char buf[1024];
   int n=0;
   struct stat st;
   if (!path || !*path) return 0;
   if (stat(path,&st)!=0) return 0;
   if (sim_progress_start_time && st.st_mtime < sim_progress_start_time) return 0;
   f=fopen(path,"r");
   if (!f) return 0;
   /* Count completed result blocks, not just FREQUENCY headers.  Some NEC
      solvers write headers early, while ANTENNA INPUT PARAMETERS appears only
      after the frequency solution has actually completed. */
   while (fgets(buf,sizeof(buf),f)) {
      if (strstr(buf,"ANTENNA INPUT PARAMETERS")) n++;
   }
   fclose(f);
   return n;
}

static int estimate_total_fr_steps_from_nec(const char *path)
{
   FILE *f;
   char buf[1024];
   int total=0;
   if (!path || !*path) return 0;
   f=fopen(path,"r");
   if (!f) return 0;
   while (fgets(buf,sizeof(buf),f)) {
      char card[16];
      int i1=0,i2=0;
      const char *p=buf;
      while (*p && isspace((unsigned char)*p)) p++;
      if (toupper((unsigned char)p[0])!='F' || toupper((unsigned char)p[1])!='R') continue;
      if (sscanf(p,"%15s %d %d",card,&i1,&i2)==3) {
         if (i2>0) total += i2;
         else total += 1;
      }
   }
   fclose(f);
   return total;
}


static int estimate_ex_ports_from_nec(const char *path)
{
   FILE *f;
   char buf[1024];
   int n=0;
   if (!path || !*path) return 0;
   f=fopen(path,"r");
   if (!f) return 0;
   while (fgets(buf,sizeof(buf),f)) {
      const char *p=buf;
      while (*p && isspace((unsigned char)*p)) p++;
      if (toupper((unsigned char)p[0])=='E' && toupper((unsigned char)p[1])=='X' &&
          (!p[2] || isspace((unsigned char)p[2]))) n++;
   }
   fclose(f);
   return n;
}

static char *snp_temp_dir_from_nec_dup(const char *nec)
{
   char *dir,*tmp;
   dir=dir_name_dup(nec);
   tmp=join_path_dup(dir,"temp");
   free(dir);
   return tmp;
}

static int count_snp_finished_units(void)
{
   int k, done=0;
   int frsteps = sim_progress_snp_frsteps>0 ? sim_progress_snp_frsteps : 1;
   int active_parallel_added=0;
   if (!sim_progress_snp_tempdir || sim_progress_snp_ports<=0) return 0;

   for (k=1;k<=sim_progress_snp_ports;k++) {
      char name[64];
      char *outp;
      int odone=0, unit_done=0;

      snprintf(name,sizeof(name),"output.src%d",k);
      outp=join_path_dup(sim_progress_snp_tempdir,name);
      odone=count_frequency_sections_in_file(outp);
      free(outp);

      if (odone>=frsteps) {
         unit_done=frsteps;
      } else if (sim_progress_snp_parallel && !active_parallel_added) {
         int pdone=0;
         /* During a parallel SnP port, the embedded parallel helper writes
            sim_results/frN under the current solver working directory, i.e.
            beside the temporary NEC deck used to launch SnP, not beside
            temp/input.srcN.  Count it only for the first not-yet-complete
            port so progress advances 31/150, 32/150, ... rather than only
            after each output.srcN merge. */
         if (sim_progress_nec_path) pdone=count_parallel_finished_jobs(sim_progress_nec_path);
         if (pdone<odone) pdone=odone;
         if (pdone>frsteps) pdone=frsteps;
         unit_done=pdone;
         active_parallel_added=1;
      } else {
         unit_done=odone;
      }

      if (unit_done>frsteps) unit_done=frsteps;
      done += unit_done;
   }
   return done;
}

static char *join_path_dup(const char *a,const char *b)
{
   char *p;
   size_t la,lb;
   if (!a || !*a) a=".";
   if (!b) b="";
   la=strlen(a); lb=strlen(b);
   p=mymalloc(la+lb+3);
   strcpy(p,a);
   if (la>0 && a[la-1]!='/') strcat(p,"/");
   strcat(p,b);
   return p;
}

static int completed_output_file(const char *path)
{
   struct stat st;
   if (!path || stat(path,&st)!=0) return 0;
   if (sim_progress_start_time && st.st_mtime < sim_progress_start_time) return 0;
   return count_frequency_sections_in_file(path)>0;
}

static int count_parallel_finished_jobs(const char *nec)
{
   char *dir=NULL,*sr=NULL;
   DIR *d=NULL;
   struct dirent *de;
   int done=0;
   if (!nec) return 0;
   dir=dir_name_dup(nec);
   sr=join_path_dup(dir,"sim_results");
   d=opendir(sr);
   if (!d) { free(dir); free(sr); return 0; }
   while ((de=readdir(d))!=NULL) {
      char *frdir,*outpath;
      const char *name=de->d_name;
      if (strncmp(name,"fr",2)!=0) continue;
      frdir=join_path_dup(sr,name);
      outpath=join_path_dup(frdir,"fr.out");
      if (completed_output_file(outpath)) done++;
      else {
         free(outpath);
         outpath=join_path_dup(frdir,"fr1.out");
         if (completed_output_file(outpath)) done++;
         else {
            DIR *fd=opendir(frdir);
            struct dirent *fde;
            if (fd) {
               while ((fde=readdir(fd))!=NULL) {
                  size_t l=strlen(fde->d_name);
                  if (l>4 && !strcasecmp(fde->d_name+l-4,".out")) {
                     char *fp=join_path_dup(frdir,fde->d_name);
                     int ok=completed_output_file(fp);
                     free(fp);
                     if (ok) { done++; break; }
                  }
               }
               closedir(fd);
            }
         }
      }
      free(outpath);
      free(frdir);
   }
   closedir(d);
   free(dir); free(sr);
   return done;
}

static void sim_progress_set(double frac,const char *text)
{
   if (!sim_progress_bar) return;
   if (frac<0.0) frac=0.0;
   if (frac>1.0) frac=1.0;
   gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(sim_progress_bar), frac);
   if (text) gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar), text);
}

static void sim_progress_param_begin(int total_units)
{
   sim_progress_param_mode=1;
   sim_progress_param_total_units=total_units>0 ? total_units : 1;
   sim_progress_param_base_units=0;
   sim_progress_param_current_units=0;
   sim_progress_set(0.0,"Param 0%");
}

static void sim_progress_param_end(void)
{
   sim_progress_param_mode=0;
   sim_progress_param_total_units=0;
   sim_progress_param_base_units=0;
   sim_progress_param_current_units=0;
}

static void sim_progress_param_set_current_units(int units)
{
   if (!sim_progress_param_mode) return;
   if (units<1) units=1;
   sim_progress_param_current_units=units;
}

static void sim_progress_param_display(int current_done,int current_total)
{
   double rel=0.0, done_units, frac;
   char txt[96];
   if (!sim_progress_param_mode || sim_progress_param_total_units<=0) return;
   if (current_total>0) rel=(double)current_done/(double)current_total;
   if (rel<0.0) rel=0.0;
   if (rel>1.0) rel=1.0;
   done_units = sim_progress_param_base_units + rel*(double)sim_progress_param_current_units;
   if (done_units<0.0) done_units=0.0;
   if (done_units>sim_progress_param_total_units) done_units=sim_progress_param_total_units;
   frac=done_units/(double)sim_progress_param_total_units;
   snprintf(txt,sizeof(txt),"Param %.0f%%",100.0*frac);
   sim_progress_set(frac,txt);
}

static void sim_progress_param_advance_current(void)
{
   if (!sim_progress_param_mode) return;
   sim_progress_param_base_units += sim_progress_param_current_units>0 ? sim_progress_param_current_units : 1;
   if (sim_progress_param_base_units>sim_progress_param_total_units) sim_progress_param_base_units=sim_progress_param_total_units;
   sim_progress_param_display(0,1);
}

static void sim_progress_begin(const char *nec,const char *out,const char *alt_out,int total,int parallel_mode)
{
   if (sim_progress_out_path) { free(sim_progress_out_path); sim_progress_out_path=NULL; }
   if (sim_progress_alt_out_path) { free(sim_progress_alt_out_path); sim_progress_alt_out_path=NULL; }
   if (sim_progress_nec_path) { free(sim_progress_nec_path); sim_progress_nec_path=NULL; }
   if (sim_progress_snp_tempdir) { free(sim_progress_snp_tempdir); sim_progress_snp_tempdir=NULL; }
   sim_progress_total_steps=total;
   sim_progress_last_done=0;
   sim_progress_parallel_mode=parallel_mode;
   sim_progress_unsupported=0;
   sim_progress_snp_mode=0;
   sim_progress_snp_ports=0;
   sim_progress_snp_frsteps=0;
   sim_progress_snp_parallel=0;
   sim_progress_start_time=time(NULL);
   sim_stop_kill_ticks=0;
   if (out) { sim_progress_out_path=mymalloc(strlen(out)+1); strcpy(sim_progress_out_path,out); }
   if (alt_out) { sim_progress_alt_out_path=mymalloc(strlen(alt_out)+1); strcpy(sim_progress_alt_out_path,alt_out); }
   if (nec) { sim_progress_nec_path=mymalloc(strlen(nec)+1); strcpy(sim_progress_nec_path,nec); }
   sim_progress_set(0.0,total>0?"0%":"running");
}

static void sim_progress_begin_unsupported(const char *text)
{
   if (sim_progress_out_path) { free(sim_progress_out_path); sim_progress_out_path=NULL; }
   if (sim_progress_alt_out_path) { free(sim_progress_alt_out_path); sim_progress_alt_out_path=NULL; }
   if (sim_progress_nec_path) { free(sim_progress_nec_path); sim_progress_nec_path=NULL; }
   if (sim_progress_snp_tempdir) { free(sim_progress_snp_tempdir); sim_progress_snp_tempdir=NULL; }
   sim_progress_total_steps=0;
   sim_progress_last_done=0;
   sim_progress_parallel_mode=0;
   sim_progress_unsupported=1;
   sim_progress_snp_mode=0;
   sim_progress_snp_ports=0;
   sim_progress_snp_frsteps=0;
   sim_progress_snp_parallel=0;
   sim_progress_set(0.0,text?text:"progress not supported");
}


static void sim_progress_begin_snp(const char *nec,int ports,int frsteps,int parallel_mode)
{
   int total;
   if (sim_progress_out_path) { free(sim_progress_out_path); sim_progress_out_path=NULL; }
   if (sim_progress_alt_out_path) { free(sim_progress_alt_out_path); sim_progress_alt_out_path=NULL; }
   if (sim_progress_nec_path) { free(sim_progress_nec_path); sim_progress_nec_path=NULL; }
   if (sim_progress_snp_tempdir) { free(sim_progress_snp_tempdir); sim_progress_snp_tempdir=NULL; }
   if (ports<1) ports=1;
   if (frsteps<1) frsteps=1;
   /* SnP progress is frequency-based for both serial and parallel.  For
      serial we poll temp/output.srcN; for parallel we poll temp/sim_results. */
   total=ports * frsteps;
   sim_progress_total_steps=total;
   sim_progress_last_done=0;
   sim_progress_parallel_mode=0;
   sim_progress_unsupported=0;
   sim_progress_snp_mode=1;
   sim_progress_snp_ports=ports;
   sim_progress_snp_frsteps=frsteps;
   sim_progress_snp_parallel=parallel_mode;
   sim_progress_start_time=time(NULL);
   sim_stop_kill_ticks=0;
   if (nec) {
      sim_progress_nec_path=mymalloc(strlen(nec)+1);
      strcpy(sim_progress_nec_path,nec);
      sim_progress_snp_tempdir=snp_temp_dir_from_nec_dup(nec);
   }
   sim_progress_set(0.0,"SnP 0%");
}

static void sim_progress_update(void)
{
   int done=0,total=sim_progress_total_steps;
   char txt[64];
   if (!sim_progress_bar) return;
   if (sim_progress_unsupported) return;
   if (sim_stop_requested) {
      gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"stopping");
      return;
   }
   if (total<=0) return;
   if (sim_progress_snp_mode) {
      done=count_snp_finished_units();
   } else if (sim_progress_parallel_mode && sim_progress_nec_path) {
      done=count_parallel_finished_jobs(sim_progress_nec_path);
   } else {
      /* Prefer the requested/final .out when the solver writes it directly.
         Some NEC2/aegnec2-style solvers write <temporary-input-prefix>.out
         during the run and rename/copy it to the requested output only at the
         end; in that case use the temporary .out as the progress source. */
      int d1=0,d2=0;
      if (sim_progress_out_path) d1=count_frequency_sections_in_file(sim_progress_out_path);
      if (d1>0) done=d1;
      else {
         if (sim_progress_alt_out_path) d2=count_frequency_sections_in_file(sim_progress_alt_out_path);
         done=d2;
      }
   }
   if (done>total) done=total;
   /* Some wrappers/solvers clean or move their temporary progress files just
      before exit.  A final poll in that small window can otherwise make the
      UI jump back to 0/N before sim_progress_finish() sets 100%.  Progress
      must be monotonic within a run. */
   if (done<sim_progress_last_done) done=sim_progress_last_done;
   else sim_progress_last_done=done;
   if (sim_progress_param_mode) {
      sim_progress_param_display(done,total);
      return;
   }
   snprintf(txt,sizeof(txt),"%d/%d  %.0f%%",done,total,100.0*((double)done/(double)total));
   sim_progress_set((double)done/(double)total,txt);
}

static void sim_progress_finish(int rc)
{
   if (!sim_progress_bar) return;
   if (sim_progress_unsupported) {
      if (sim_stop_requested) gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"stopped");
      else if (rc==0) gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"progress not supported");
      else gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"error");
      return;
   }
   if (sim_progress_param_mode) {
      if (rc==0) sim_progress_param_display(1,1);
      else if (sim_stop_requested) gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"stopped");
      else gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"error");
      return;
   }
   if (rc==0) { sim_progress_last_done=sim_progress_total_steps; sim_progress_set(1.0,"100%"); }
   else if (sim_stop_requested) gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"stopped");
   else gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"error");
}

static void stop_simulation_clicked(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   sim_stop_requested=1;
#ifdef _WIN32
   if (sim_win_job_handle) {
      TerminateJobObject(sim_win_job_handle,130);
   } else if (sim_win_process_handle) {
      TerminateProcess(sim_win_process_handle,130);
   }
#else
   if (sim_current_pid>0) {
      kill(-sim_current_pid,SIGTERM);
   }
#endif
   sim_log_append("\nStop Sim requested.\n");
   /* Stop Sim must invalidate the current run immediately.  Some files may
      still be locked by the solver for a moment, so the same cleanup is also
      repeated when the command loop actually exits. */
   delete_old_simulation_files_for_nec(inputfilename);
}

#ifdef _WIN32
static const char *
gefans_windows_cmd_exe(void)
{
   static char cmdexe[MAX_PATH+16];
   UINT n;

   /* Use WinAPI to locate cmd.exe.  Do not rely on GLib spawn helpers,
      COMSPEC, PATH, or shell parsing to find it. */
   n=GetSystemDirectoryA(cmdexe,MAX_PATH);
   if (n>0 && n<MAX_PATH) {
      size_t len=strlen(cmdexe);
      if (len && cmdexe[len-1]!='\\' && cmdexe[len-1]!='/')
         strcat(cmdexe,"\\");
      strcat(cmdexe,"cmd.exe");
      return cmdexe;
   }

   return "C:\\Windows\\System32\\cmd.exe";
}

static void
gefans_read_pipe_to_log(HANDLE h)
{
   char buf[4096+1];
   DWORD avail,rd,toread;

   for (;;) {
      avail=0;
      if (!PeekNamedPipe(h,NULL,0,NULL,&avail,NULL))
         break;
      if (avail==0)
         break;
      toread = avail > 4096 ? 4096 : avail;
      rd=0;
      if (!ReadFile(h,buf,toread,&rd,NULL) || rd==0)
         break;
      buf[rd]=0;
      sim_log_append(buf);
   }
}

static int
gefans_createprocess_windows_cmd(const char *cmdline, gint *status, char **errmsg)
{
   SECURITY_ATTRIBUTES sa;
   STARTUPINFOA si;
   PROCESS_INFORMATION pi;
   HANDLE out_rd=NULL,out_wr=NULL,err_rd=NULL,err_wr=NULL;
   HANDLE job=NULL;
   char *fullcmd;
   const char *cmdexe;
   DWORD wait_rc,exit_code;
   int ok=0;

   if (errmsg) *errmsg=NULL;
   if (status) *status=-1;

   cmdexe=gefans_windows_cmd_exe();

   /* lpApplicationName is the full cmd.exe path; lpCommandLine carries
      argv[0] plus /S /C and the actual command.  The /C payload is not
      wrapped in another quote layer, because it already contains quoted
      Windows paths and CMD handles the remainder of the line after /C. */
   fullcmd=mymalloc(strlen(cmdexe)+strlen(cmdline ? cmdline : "")+32);
   sprintf(fullcmd,"\"%s\" /S /C %s",cmdexe,cmdline ? cmdline : "");

   memset(&sa,0,sizeof(sa));
   sa.nLength=sizeof(sa);
   sa.bInheritHandle=TRUE;

   if (!CreatePipe(&out_rd,&out_wr,&sa,0)) {
      if (errmsg) *errmsg=g_strdup("CreatePipe(stdout) failed");
      free(fullcmd);
      return 0;
   }
   if (!CreatePipe(&err_rd,&err_wr,&sa,0)) {
      if (errmsg) *errmsg=g_strdup("CreatePipe(stderr) failed");
      CloseHandle(out_rd); CloseHandle(out_wr);
      free(fullcmd);
      return 0;
   }

   SetHandleInformation(out_rd,HANDLE_FLAG_INHERIT,0);
   SetHandleInformation(err_rd,HANDLE_FLAG_INHERIT,0);

   memset(&si,0,sizeof(si));
   si.cb=sizeof(si);
   si.dwFlags=STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
   si.wShowWindow=SW_HIDE;
   si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
   si.hStdOutput=out_wr;
   si.hStdError=err_wr;

   memset(&pi,0,sizeof(pi));

   if (!CreateProcessA(cmdexe,fullcmd,NULL,NULL,TRUE,
                       CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | CREATE_SUSPENDED,
                       NULL,NULL,&si,&pi)) {
      DWORD e=GetLastError();
      char tmp[256];
      sprintf(tmp,"CreateProcessA(%s) failed, GetLastError=%lu",cmdexe,(unsigned long)e);
      if (errmsg) *errmsg=g_strdup(tmp);
      CloseHandle(out_rd); CloseHandle(out_wr);
      CloseHandle(err_rd); CloseHandle(err_wr);
      free(fullcmd);
      return 0;
   }

   job=CreateJobObjectA(NULL,NULL);
   if (job) {
      JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli;
      memset(&jeli,0,sizeof(jeli));
      jeli.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
      SetInformationJobObject(job,JobObjectExtendedLimitInformation,&jeli,sizeof(jeli));
      AssignProcessToJobObject(job,pi.hProcess);
   }

   sim_win_process_handle=pi.hProcess;
   sim_win_job_handle=job;
   ResumeThread(pi.hThread);

   CloseHandle(out_wr); out_wr=NULL;
   CloseHandle(err_wr); err_wr=NULL;

   for (;;) {
      wait_rc=WaitForSingleObject(pi.hProcess,50);
      gefans_read_pipe_to_log(out_rd);
      gefans_read_pipe_to_log(err_rd);
      sim_progress_update();
      while (gtk_events_pending()) gtk_main_iteration();
      if (sim_stop_requested) {
         if (job) TerminateJobObject(job,130);
         else TerminateProcess(pi.hProcess,130);
      }
      if (wait_rc==WAIT_OBJECT_0)
         break;
      if (wait_rc!=WAIT_TIMEOUT)
         break;
   }

   gefans_read_pipe_to_log(out_rd);
   gefans_read_pipe_to_log(err_rd);
   sim_progress_update();

   exit_code=0;
   if (GetExitCodeProcess(pi.hProcess,&exit_code)) {
      if (status) *status=(gint)exit_code;
      ok=1;
   }

   sim_win_process_handle=NULL;
   sim_win_job_handle=NULL;
   CloseHandle(pi.hThread);
   CloseHandle(pi.hProcess);
   if (job) CloseHandle(job);
   CloseHandle(out_rd);
   CloseHandle(err_rd);
   free(fullcmd);
   return ok;
}
#endif

static int run_command_to_log(const char *cmd)
{
#ifdef _WIN32
   gint exit_status=0;
   int rc=0;
   char line[128];
   char *errmsg=NULL;

   sim_log_append("$ ");
   sim_log_append(cmd);
   sim_log_append("\n");
   sim_stop_requested=0;
   if (sim_stop_button) gtk_widget_set_sensitive(sim_stop_button,TRUE);
   if (sim_run_button) gtk_widget_set_sensitive(sim_run_button,FALSE);

   if (!gefans_createprocess_windows_cmd(cmd,&exit_status,&errmsg)) {
      sim_log_append("ERROR: CreateProcessA(cmd.exe /C) failed: ");
      sim_log_append(errmsg ? errmsg : "unknown error");
      sim_log_append("\n");
      if (errmsg) g_free(errmsg);
      rc=-1;
   } else {
      rc=exit_status;
      if (sim_stop_requested && rc==130) rc=130;
   }
   if (sim_stop_requested) delete_old_simulation_files_for_nec(inputfilename);
   if (sim_stop_button) gtk_widget_set_sensitive(sim_stop_button,FALSE);
   if (sim_run_button) gtk_widget_set_sensitive(sim_run_button,TRUE);
   sim_progress_finish(rc);
   snprintf(line,sizeof(line),"\nCommand exit status: %d\n",rc);
   sim_log_append(line);
   return rc;
#else
   int pipefd[2];
   pid_t pid;
   int status=0, done=0;
   char buf[1024];

   sim_log_append("$ ");
   sim_log_append(cmd);
   sim_log_append("\n");

   if (pipe(pipefd)!=0) {
      sim_log_append("ERROR: pipe() failed.\n");
      return -1;
   }

   pid=fork();
   if (pid<0) {
      close(pipefd[0]);
      close(pipefd[1]);
      sim_log_append("ERROR: fork() failed.\n");
      return -1;
   }

   if (pid==0) {
      setpgid(0,0);
      close(pipefd[0]);
      dup2(pipefd[1],STDOUT_FILENO);
      dup2(pipefd[1],STDERR_FILENO);
      close(pipefd[1]);
      execl("/bin/sh","sh","-c",cmd,(char*)NULL);
      _exit(127);
   }

   setpgid(pid,pid);
   sim_current_pid=pid;
   sim_stop_requested=0;
   if (sim_stop_button) gtk_widget_set_sensitive(sim_stop_button,TRUE);
   if (sim_run_button) gtk_widget_set_sensitive(sim_run_button,FALSE);

   close(pipefd[1]);
   fcntl(pipefd[0],F_SETFL,fcntl(pipefd[0],F_GETFL,0)|O_NONBLOCK);

   while (!done) {
      ssize_t n;
      while ((n=read(pipefd[0],buf,sizeof(buf)-1))>0) {
         buf[n]=0;
         sim_log_append(buf);
      }
      if (n<0 && errno!=EAGAIN && errno!=EWOULDBLOCK) break;

      sim_progress_update();
      while (gtk_events_pending()) gtk_main_iteration();

      if (sim_stop_requested && sim_current_pid>0) {
         if (sim_stop_kill_ticks<10) kill(-sim_current_pid,SIGTERM);
         else kill(-sim_current_pid,SIGKILL);
         sim_stop_kill_ticks++;
      }

      if (waitpid(pid,&status,WNOHANG)==pid) {
         done=1;
         while ((n=read(pipefd[0],buf,sizeof(buf)-1))>0) {
            buf[n]=0;
            sim_log_append(buf);
         }
      } else {
         usleep(50000);
      }
   }

   close(pipefd[0]);
   sim_current_pid=0;
   if (sim_stop_requested) delete_old_simulation_files_for_nec(inputfilename);
   if (sim_stop_button) gtk_widget_set_sensitive(sim_stop_button,FALSE);
   if (sim_run_button) gtk_widget_set_sensitive(sim_run_button,TRUE);
   {
      char line[128];
      int rc;
      if (WIFEXITED(status)) rc=WEXITSTATUS(status);
      else if (WIFSIGNALED(status)) rc=128+WTERMSIG(status);
      else rc=status;
      if (sim_stop_requested && rc==143) rc=130;
      sim_progress_finish(rc);
      snprintf(line,sizeof(line),"\nCommand exit status: %d\n",rc);
      sim_log_append(line);
      return rc;
   }
#endif
}



typedef struct {
   char name[64];
   char original_value[128];
   int line_index;
   int val_start;
   int val_end;
} ParamVar;

typedef struct {
   char name[64];
   double value;
} ExprVar;

static char **read_text_lines(const char *path,int *nlines)
{
   FILE *f;
   char **arr=NULL;
   int n=0, cap=0;
   char buf[4096];
   *nlines=0;
   f=fopen(path,"r");
   if (!f) return NULL;
   while (fgets(buf,sizeof(buf),f)) {
      size_t len=strlen(buf);
      if (n>=cap) {
         cap=cap?cap*2:64;
         arr=realloc(arr,cap*sizeof(char*));
         if (!arr) { fclose(f); return NULL; }
      }
      arr[n]=mymalloc(len+1);
      strcpy(arr[n],buf);
      n++;
   }
   fclose(f);
   *nlines=n;
   return arr;
}

static void free_text_lines(char **lines,int nlines)
{
   int i;
   if (!lines) return;
   for (i=0;i<nlines;i++) free(lines[i]);
   free(lines);
}

static int write_text_lines(const char *path,char **lines,int nlines)
{
   FILE *f=fopen(path,"w");
   int i;
   if (!f) return 0;
   for (i=0;i<nlines;i++) fputs(lines[i],f);
   fclose(f);
   return 1;
}

static const char *param_value_end_4nec2(const char *p)
{
   const char *start=p;
   int depth=0;
   while (*p && *p!='\r' && *p!='\n') {
      if (*p=='(') depth++;
      else if (*p==')' && depth>0) depth--;
      else if (depth==0 && (*p==',' || *p=='#' || *p=='!' || *p=='\'')) break;
      p++;
   }
   while (p>start && isspace((unsigned char)p[-1])) p--;
   return p;
}

static int parse_param_line_for_vars(const char *line,int idx,ParamVar *out,int maxout)
{
   const char *p=line;
   int count=0;

   while (*p && isspace((unsigned char)*p)) p++;
   if (!((!strncasecmp(p,"SY",2) || !strncasecmp(p,"PA",2)) && isspace((unsigned char)p[2]))) return 0;
   p+=2;

   while (*p && *p!='\r' && *p!='\n') {
      const char *name,*ne,*val,*vend;
      int ns,nes,vs,ve;

      while (*p && (isspace((unsigned char)*p) || *p==',')) p++;
      if (!*p || *p=='\r' || *p=='\n' || *p=='#' || *p=='!' || *p=='\'') break;

      name=p;
      while (*p && *p!='=' && *p!=',' && !isspace((unsigned char)*p) && *p!='#' && *p!='!' && *p!='\'') p++;
      ne=p;
      while (ne>name && isspace((unsigned char)ne[-1])) ne--;
      while (*p && isspace((unsigned char)*p)) p++;

      if (*p=='=') {
         p++;
         while (*p && isspace((unsigned char)*p)) p++;
         val=p;
         vend=param_value_end_4nec2(val);
         p=vend;
      } else {
         /* Older whitespace form: PA/SY NAME VALUE.  This normally carries
            a single definition, but supporting it here keeps the old behavior. */
         while (*p && (*p==',' || isspace((unsigned char)*p))) p++;
         val=p;
         vend=param_value_end_4nec2(val);
         p=vend;
      }

      if (ne>name && vend>val && count<maxout) {
         ns=(int)(name-line); nes=(int)(ne-line);
         vs=(int)(val-line); ve=(int)(vend-line);
         memset(&out[count],0,sizeof(out[count]));
         snprintf(out[count].name,sizeof(out[count].name),"%.*s",nes-ns,line+ns);
         snprintf(out[count].original_value,sizeof(out[count].original_value),"%.*s",ve-vs,line+vs);
         out[count].line_index=idx; out[count].val_start=vs; out[count].val_end=ve;
         count++;
      }

      while (*p && isspace((unsigned char)*p)) p++;
      if (*p==',') { p++; continue; }
      if (*p=='#' || *p=='!' || *p=='\'' || *p=='\r' || *p=='\n' || !*p) break;
   }
   return count;
}

static int find_param_var_in_lines(char **lines,int nlines,const char *name,ParamVar *pv)
{
   int i;
   char want[64];
   snprintf(want,sizeof(want),"%s",name?name:"");
   for (i=0;want[i];i++) want[i]=(char)toupper((unsigned char)want[i]);
   for (i=0;i<nlines;i++) {
      ParamVar vars[32];
      int n=parse_param_line_for_vars(lines[i],i,vars,(int)(sizeof(vars)/sizeof(vars[0])));
      int j;
      for (j=0;j<n;j++) {
         char got[128]; int k;
         snprintf(got,sizeof(got),"%.*s",(int)sizeof(got)-1,vars[j].name);
         for (k=0;got[k];k++) got[k]=(char)toupper((unsigned char)got[k]);
         if (!strcmp(got,want)) { *pv=vars[j]; return 1; }
      }
   }
   return 0;
}

static int replace_line_value(char **linep,int start,int end,const char *value)
{
   const char *old=*linep;
   int oldlen=strlen(old), vlen=strlen(value);
   char *n;
   if (start<0 || end<start || end>oldlen) return 0;
   n=mymalloc(oldlen-(end-start)+vlen+1);
   memcpy(n,old,start);
   memcpy(n+start,value,vlen);
   strcpy(n+start+vlen,old+end);
   free(*linep);
   *linep=n;
   return 1;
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

   /* 4nec2 examples often use engineering/unit suffixes directly in
      numeric fields or SY/PA values, for example 36.82pF on an LD
      capacitance field.  Convert the value to the raw NEC number and
      consume the suffix so the normal expression parser can finish. */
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
      /* Accept optional trailing physical unit letters such as F, H,
         OHM/OHMS after the engineering prefix. */
      for (i=1;i<n;i++) {
         if (!isalpha((unsigned char)suf[i])) return 0;
      }
   }
   *vp *= mul;
   *ep=p;
   return 1;
}

static const char *expr_p;
static ExprVar *expr_vars;
static int expr_nvars;

static void expr_skip(void) { while (*expr_p && isspace((unsigned char)*expr_p)) expr_p++; }
static double expr_parse_sum(int *ok);
static double expr_parse_power(int *ok);

static double expr_lookup_name(const char *name,int *ok)
{
   int i,j;
   char uname[64];
   snprintf(uname,sizeof(uname),"%s",name?name:"");
   for (j=0;uname[j];j++) uname[j]=(char)toupper((unsigned char)uname[j]);
   if (!strcmp(uname,"PI")) return M_PI;
   /* 4nec2 predefined unit constants used by many example decks.
      Values are in metres, so Scal=ft makes wavelength output in feet
      because the original expressions divide by FT=0.3048. */
   if (!strcmp(uname,"M")) return 1.0;
   if (!strcmp(uname,"CM")) return 0.01;
   if (!strcmp(uname,"MM")) return 0.001;
   if (!strcmp(uname,"IN")) return 0.0254;
   if (!strcmp(uname,"FT")) return 0.3048;
   for (i=0;i<expr_nvars;i++) if (!strcmp(expr_vars[i].name,uname)) return expr_vars[i].value;
   *ok=0; return 0.0;
}

static double expr_apply_function(const char *name,int *ok)
{
   double args[16],v;
   int nargs=0,i;
   expr_skip();
   if (*expr_p!='(') { *ok=0; return 0.0; }
   expr_p++;
   expr_skip();
   if (*expr_p==')') expr_p++;
   else {
      for (;;) {
         if (nargs>=(int)(sizeof(args)/sizeof(args[0]))) { *ok=0; return 0.0; }
         args[nargs++]=expr_parse_sum(ok);
         if (!*ok) return 0.0;
         expr_skip();
         if (*expr_p==',') { expr_p++; continue; }
         if (*expr_p==')') { expr_p++; break; }
         *ok=0; return 0.0;
      }
   }
   if (!strcmp(name,"ABS")) { if (nargs!=1) { *ok=0; return 0.0; } return fabs(args[0]); }
   if (!strcmp(name,"SQRT")) { if (nargs!=1) { *ok=0; return 0.0; } return sqrt(args[0]); }
   if (!strcmp(name,"SQR")) { if (nargs!=1) { *ok=0; return 0.0; } return args[0]*args[0]; }
   if (!strcmp(name,"MIN")) { if (nargs<1) { *ok=0; return 0.0; } v=args[0]; for (i=1;i<nargs;i++) if (args[i]<v) v=args[i]; return v; }
   if (!strcmp(name,"MAX")) { if (nargs<1) { *ok=0; return 0.0; } v=args[0]; for (i=1;i<nargs;i++) if (args[i]>v) v=args[i]; return v; }
   if (!strcmp(name,"ATN") || !strcmp(name,"ATAN")) { if (nargs!=1) { *ok=0; return 0.0; } return atan(args[0])*180.0/M_PI; }
   if (!strcmp(name,"SIN")) { if (nargs!=1) { *ok=0; return 0.0; } return sin(args[0]*M_PI/180.0); }
   if (!strcmp(name,"COS")) { if (nargs!=1) { *ok=0; return 0.0; } return cos(args[0]*M_PI/180.0); }
   if (!strcmp(name,"TAN")) { if (nargs!=1) { *ok=0; return 0.0; } return tan(args[0]*M_PI/180.0); }
   if (!strcmp(name,"LOG") || !strcmp(name,"LN")) { if (nargs!=1) { *ok=0; return 0.0; } return log(args[0]); }
   if (!strcmp(name,"LOG10")) { if (nargs!=1) { *ok=0; return 0.0; } return log10(args[0]); }
   if (!strcmp(name,"EXP")) { if (nargs!=1) { *ok=0; return 0.0; } return exp(args[0]); }
   if (!strcmp(name,"POW")) { if (nargs!=2) { *ok=0; return 0.0; } return pow(args[0],args[1]); }
   *ok=0; return 0.0;
}

static double expr_parse_primary(int *ok)
{
   double v;
   expr_skip();
   if (*expr_p=='(') {
      expr_p++;
      v=expr_parse_sum(ok);
      expr_skip();
      if (*expr_p==')') expr_p++; else *ok=0;
      return v;
   }
   if (*expr_p=='+' || *expr_p=='-') {
      int neg=(*expr_p=='-'); expr_p++;
      v=expr_parse_primary(ok);
      return neg ? -v : v;
   }
   if (isalpha((unsigned char)*expr_p) || *expr_p=='_') {
      char name[64], uname[64]; int n=0,j;
      while ((isalnum((unsigned char)*expr_p) || *expr_p=='_') && n<(int)sizeof(name)-1) name[n++]=*expr_p++;
      name[n]=0;
      snprintf(uname,sizeof(uname),"%s",name);
      for (j=0;uname[j];j++) uname[j]=(char)toupper((unsigned char)uname[j]);
      expr_skip();
      if (*expr_p=='(') return expr_apply_function(uname,ok);
      return expr_lookup_name(uname,ok);
   }
   {
      char *e;
      const char *p2;
      v=strtod(expr_p,&e);
      if (e==expr_p) { *ok=0; return 0.0; }
      p2=e;
      if (!apply_4nec2_number_suffix(&p2,&v)) { *ok=0; return 0.0; }
      expr_p=p2;
      return v;
   }
}

static double expr_parse_power(int *ok)
{
   double v=expr_parse_primary(ok);
   expr_skip();
   if (*ok && *expr_p=='^') {
      expr_p++;
      v=pow(v,expr_parse_power(ok));
   }
   return v;
}

static double expr_parse_term(int *ok)
{
   double v=expr_parse_power(ok);
   while (*ok) {
      expr_skip();
      if (*expr_p=='*') { expr_p++; v*=expr_parse_power(ok); }
      else if (*expr_p=='/') { double d; expr_p++; d=expr_parse_power(ok); if (d==0.0) *ok=0; else v/=d; }
      else break;
   }
   return v;
}

static double expr_parse_sum(int *ok)
{
   double v=expr_parse_term(ok);
   while (*ok) {
      expr_skip();
      if (*expr_p=='+') { expr_p++; v+=expr_parse_term(ok); }
      else if (*expr_p=='-') { expr_p++; v-=expr_parse_term(ok); }
      else break;
   }
   return v;
}

static int eval_expression_token(const char *token,ExprVar *vars,int nvars,double *out)
{
   int ok=1;
   double v;
   expr_p=token;
   expr_vars=vars;
   expr_nvars=nvars;
   v=expr_parse_sum(&ok);
   expr_skip();
   if (!ok || *expr_p) return 0;
   *out=v;
   return 1;
}

static int collect_expr_vars(char **lines,int nlines,ExprVar *vars,int maxvars)
{
   int i,n=0,changed,pass;
   ParamVar pv;
   for (pass=0; pass<8; pass++) {
      changed=0;
      for (i=0;i<nlines;i++) {
         ParamVar pvs[32];
         int npv=parse_param_line_for_vars(lines[i],i,pvs,(int)(sizeof(pvs)/sizeof(pvs[0])));
         int ip;
         for (ip=0; ip<npv; ip++) {
            int j,seen=0; double val;
            char pv_name_uc[64];
            pv=pvs[ip];
            snprintf(pv_name_uc,sizeof(pv_name_uc),"%s",pv.name);
            for (j=0;pv_name_uc[j];j++) pv_name_uc[j]=(char)toupper((unsigned char)pv_name_uc[j]);
            for (j=0;j<n;j++) if (!strcmp(vars[j].name,pv_name_uc)) { seen=1; break; }
            if (seen) continue;
            if (!eval_expression_token(pv.original_value,vars,n,&val)) continue;
            if (n<maxvars) {
               int k;
               memset(&vars[n],0,sizeof(vars[n]));
               snprintf(vars[n].name,sizeof(vars[n].name),"%.*s",(int)sizeof(vars[n].name)-1,pv.name);
               for (k=0;vars[n].name[k];k++) vars[n].name[k]=(char)toupper((unsigned char)vars[n].name[k]);
               vars[n].value=val;
               n++; changed=1;
            }
         }
      }
      if (!changed) break;
   }
   return n;
}

static int line_starts_with_card2(const char *line,char a,char b)
{
   while (*line && isspace((unsigned char)*line)) line++;
   return (toupper((unsigned char)line[0])==a && toupper((unsigned char)line[1])==b);
}

static int line_is_comment_like(const char *line)
{
   char c1,c2;
   while (*line && isspace((unsigned char)*line)) line++;
   c1=toupper((unsigned char)line[0]); c2=toupper((unsigned char)line[1]);
   return ((c1=='C'&&c2=='M') || (c1=='C'&&c2=='E') || (c1=='E'&&c2=='N') || (c1=='P'&&c2=='A') || (c1=='S'&&c2=='Y'));
}

static int line_is_4nec2_comment_only(const char *line)
{
   while (*line && isspace((unsigned char)*line)) line++;
   return (*line=='#' || *line=='!' || *line=='\'');
}

static char *strip_4nec2_inline_comment_dup(const char *line)
{
   const char *p=line;
   const char *end=line+strlen(line);
   const char *cut=NULL;
   int had_nl=0;
   size_t len;
   char *r;

   if (end>line && end[-1]=='\n') { had_nl=1; end--; if (end>line && end[-1]=='\r') end--; }

   /* Preserve normal NEC comment cards.  They may contain arbitrary text,
      including apostrophes or exclamation marks, and external solvers already
      understand CM/CE.  The 4nec2-style markers are stripped from executable
      cards before writing the temporary solver deck. */
   if (line_starts_with_card2(line,'C','M') || line_starts_with_card2(line,'C','E')) {
      r=mymalloc(strlen(line)+1);
      strcpy(r,line);
      return r;
   }

   while (p<end) {
      if (*p=='#' || *p=='!' || *p=='\'') { cut=p; break; }
      p++;
   }
   if (!cut) {
      r=mymalloc(strlen(line)+1);
      strcpy(r,line);
      return r;
   }
   while (cut>line && isspace((unsigned char)cut[-1]) && cut[-1]!='\n' && cut[-1]!='\r') cut--;
   len=(size_t)(cut-line);
   r=mymalloc(len+(had_nl?2:1));
   memcpy(r,line,len);
   if (had_nl) { r[len++]='\n'; }
   r[len]=0;
   return r;
}

static char *normalize_solver_spaces_dup(const char *line)
{
   const char *p=line;
   char out[8192];
   int pos=0;
   int need_space=0;
   int had_nl=0;
   size_t len;

   if (!line) line="";
   len=strlen(line);
   if (len>0 && line[len-1]=='\n') had_nl=1;

   while (*p && *p!='\n' && *p!='\r') {
      if (isspace((unsigned char)*p)) {
         need_space = (pos>0);
         p++;
         continue;
      }
      if (need_space && pos<(int)sizeof(out)-2) {
         out[pos++]=' ';
         need_space=0;
      }
      if (pos<(int)sizeof(out)-2) out[pos++]=*p;
      p++;
   }

   while (pos>0 && out[pos-1]==' ') pos--;
   if (had_nl && pos<(int)sizeof(out)-1) out[pos++]='\n';
   out[pos]=0;
   { char *r=mymalloc(strlen(out)+1); strcpy(r,out); return r; }
}

static char *numericize_line_dup(const char *line,ExprVar *vars,int nvars)
{
   char out[8192];
   char *clean_line=NULL;
   const char *p=line;
   int pos=0;

   if (line_starts_with_card2(line,'C','M') || line_starts_with_card2(line,'C','E')) {
      return normalize_solver_spaces_dup(line);
   }

   clean_line=strip_4nec2_inline_comment_dup(line);
   p=clean_line;
   if (line_is_comment_like(clean_line)) {
      char *r=normalize_solver_spaces_dup(clean_line);
      free(clean_line);
      return r;
   }

   /* Preserve the actual two-character NEC card mnemonic and only
      numericize the fields after it.  4nec2 decks may define symbols
      such as FR, LD, GE, EX, etc.; if we evaluate the first token too,
      a normal card like "FR 0 1 ..." can be rewritten as
      "14.175 0 1 ...", which makes the solver helper fail before NEC
      even sees a valid input deck.  This mirrors the geometry parser
      behavior in parse_input.c. */
   while (*p && isspace((unsigned char)*p) && pos<(int)sizeof(out)-2) {
      out[pos++]=*p++;
   }
   if (isalpha((unsigned char)p[0]) && isalpha((unsigned char)p[1])) {
      out[pos++]=p[0];
      out[pos++]=p[1];
      p+=2;
   }

   while (*p && pos<(int)sizeof(out)-2) {
      if (isspace((unsigned char)*p) || *p==',') {
         out[pos++]=*p++;
      } else {
         char tok[256]; int n=0; double val;
         while (*p && !isspace((unsigned char)*p) && *p!=',' && n<(int)sizeof(tok)-1) tok[n++]=*p++;
         tok[n]=0;
         if (eval_expression_token(tok,vars,nvars,&val)) {
            pos += snprintf(out+pos,sizeof(out)-pos,"%.12g",val);
         } else {
            pos += snprintf(out+pos,sizeof(out)-pos,"%s",tok);
         }
      }
   }
   out[pos]=0;
   { char *r=normalize_solver_spaces_dup(out); if (clean_line) free(clean_line); return r; }
}

static int line_is_parameter_definition(const char *line)
{
   char c1,c2;
   while (*line && isspace((unsigned char)*line)) line++;
   c1=toupper((unsigned char)line[0]);
   c2=toupper((unsigned char)line[1]);
   return ((c1=='P' && c2=='A') || (c1=='S' && c2=='Y'));
}

static int numericized_deck_has_rp_or_xq(char **lines,int nlines)
{
   int i,after_ge=0,seen_ge=0;
   for (i=0;i<nlines;i++) {
      const char *p=lines[i];
      while (*p && isspace((unsigned char)*p)) p++;
      if (!*p) continue;
      if (line_starts_with_card2(p,'G','E')) { after_ge=1; seen_ge=1; continue; }
      if ((after_ge || !seen_ge) && (line_starts_with_card2(p,'R','P') || line_starts_with_card2(p,'X','Q'))) return 1;
   }
   return 0;
}

static void insert_auto_xq_before_en(char ***linesp,int *nlinesp)
{
   char **lines=*linesp;
   int n=*nlinesp;
   int i,pos=n;
   char **nlines;
   if (numericized_deck_has_rp_or_xq(lines,n)) return;
   for (i=0;i<n;i++) {
      if (line_starts_with_card2(lines[i],'E','N')) { pos=i; break; }
   }
   nlines=mymalloc(sizeof(char*)*(n+1));
   for (i=0;i<pos;i++) nlines[i]=lines[i];
   nlines[pos]=mymalloc(6);
   strcpy(nlines[pos],"XQ 0\n");
   for (i=pos;i<n;i++) nlines[i+1]=lines[i];
   free(lines);
   *linesp=nlines;
   *nlinesp=n+1;
}

static int solver_temp_line_is_blank(const char *line)
{
   const char *p=line;
   while (*p) {
      if (*p!=' ' && *p!='\t' && *p!='\r' && *p!='\n') return 0;
      p++;
   }
   return 1;
}

static int write_numericized_nec(const char *path,char **lines,int nlines)
{
   ExprVar vars[256];
   char **outlines;
   int i,nv,ok,outn=0;
   int strip_params_for_solver = 1;
   nv=collect_expr_vars(lines,nlines,vars,256);
   outlines=mymalloc(sizeof(char*)*(nlines+2));
   for (i=0;i<nlines;i++) {
      char *nl;
      if (line_is_4nec2_comment_only(lines[i])) continue;
      if (strip_params_for_solver && line_is_parameter_definition(lines[i])) continue;
      nl=numericize_line_dup(lines[i],vars,nv);
      /* NEC4/NEC5 command-line solvers are stricter than the internal
         reader and many 4nec2 examples contain decorative blank lines.
         Do not write empty records to the temporary solver deck.  This
         also removes executable lines that became empty after stripping
         4nec2 inline comments. */
      if (solver_temp_line_is_blank(nl)) { free(nl); continue; }
      outlines[outn++]=nl;
   }
   insert_auto_xq_before_en(&outlines,&outn);
   ok=write_text_lines(path,outlines,outn);
   free_text_lines(outlines,outn);
   return ok;
}

static char *temp_param_nec_name_dup(const char *nec)
{
   char *p,*dot;
   p=mymalloc(strlen(nec)+32);
   strcpy(p,nec);
   dot=strrchr(p,'.');
   if (dot && !strcasecmp(dot,".nec")) strcpy(dot,"_gefans_param_tmp.nec");
   else strcat(p,"_gefans_param_tmp.nec");
   return p;
}

static char *out_name_from_nec_value_dup(const char *nec,const char *var,const char *value)
{
   char *p,*dot,*safe;
   int i;
   safe=mymalloc(strlen(value)+1);
   strcpy(safe,value);
   for (i=0; safe[i]; i++) if (safe[i]=='/' || safe[i]=='\\' || isspace((unsigned char)safe[i])) safe[i]='_';
   p=mymalloc(strlen(nec)+strlen(var)+strlen(safe)+16);
   strcpy(p,nec);
   dot=strrchr(p,'.');
   if (dot && !strcasecmp(dot,".nec")) *dot=0;
   sprintf(p+strlen(p),"$%s=%s.out",var,safe);
   free(safe);
   return p;
}

static void remove_tree_once_if_exists(const char *path)
{
   DIR *d;
   struct dirent *de;
   struct stat st;
   if (!path || lstat(path,&st)!=0) return;
#ifdef _WIN32
   {
      DWORD a=GetFileAttributesA(path);
      if (a!=INVALID_FILE_ATTRIBUTES) SetFileAttributesA(path,a & ~FILE_ATTRIBUTE_READONLY);
   }
#endif
   if (!S_ISDIR(st.st_mode)) {
#ifdef _WIN32
      SetFileAttributesA(path,FILE_ATTRIBUTE_NORMAL);
#endif
      unlink(path);
      return;
   }
   d=opendir(path);
   if (!d) return;
   while ((de=readdir(d))!=NULL) {
      char *child;
      if (!strcmp(de->d_name,".") || !strcmp(de->d_name,"..")) continue;
      child=join_path_dup(path,de->d_name);
      remove_tree_once_if_exists(child);
      free(child);
   }
   closedir(d);
#ifdef _WIN32
   SetFileAttributesA(path,FILE_ATTRIBUTE_NORMAL);
#endif
   rmdir(path);
}

static void remove_tree_if_exists(const char *path)
{
   int tries;
   for (tries=0; tries<3; tries++) {
      struct stat st;
      if (!path || lstat(path,&st)!=0) return;
      remove_tree_once_if_exists(path);
#ifdef _WIN32
      if (lstat(path,&st)==0) Sleep(150);
#else
      (void)st;
#endif
   }
}



static int touchstone_ext_matches(const char *ext)
{
   const char *p;
   int ndig=0;
   if (!ext || ext[0]!='.') return 0;
   p=ext+1;
   if (tolower((unsigned char)*p)!='s') return 0;
   p++;
   while (*p && isdigit((unsigned char)*p)) { ndig++; p++; }
   if (ndig<=0) return 0;
   if (tolower((unsigned char)*p)!='p') return 0;
   p++;
   return *p==0;
}

static int name_has_sim_result_ext(const char *name)
{
   const char *dot;
   size_t nlen;
   if (!name) return 0;
   nlen=strlen(name);
   if (nlen>=4 && (!strcasecmp(name+nlen-4,".out") || !strcasecmp(name+nlen-4,".inp") ||
                   !strcasecmp(name+nlen-4,".nec"))) return 1;
   if (nlen>=3 && !strcasecmp(name+nlen-3,".nl")) return 1;
   dot=strrchr(name,'.');
   if (touchstone_ext_matches(dot)) return 1;
   return 0;
}

static int cleanup_delete_path_if_exists(const char *path)
{
   struct stat st;
   if (!path || lstat(path,&st)!=0) return 0;
   if (S_ISDIR(st.st_mode)) {
      remove_tree_if_exists(path);
      return 1;
   }
   return unlink(path)==0 ? 1 : 0;
}

static void delete_old_simulation_files_for_nec(const char *nec)
{
   char *prefix,*dir,*base,*slash,*dot;
   DIR *d;
   struct dirent *de;
   size_t blen;
   int deleted=0;

   if (!nec || !*nec) return;

   /* Work from the currently opened input filename.  Accept both .nec and
      generated/numeric .inp inputs, but keep the prefix literal otherwise. */
   prefix=mymalloc(strlen(nec)+1);
   strcpy(prefix,nec);
   dot=strrchr(prefix,'.');
   if (dot && (!strcasecmp(dot,".nec") || !strcasecmp(dot,".inp"))) *dot=0;

   slash=strrchr(prefix,'/');
#ifdef _WIN32
   {
      char *bslash=strrchr(prefix,'\\');
      if (!slash || (bslash && bslash>slash)) slash=bslash;
   }
#endif
   if (slash) {
      *slash=0;
      dir=prefix;
      base=slash+1;
   } else {
      dir=".";
      base=prefix;
   }

   blen=strlen(base);
   d=opendir(dir);
   if (d) {
      while ((de=readdir(d))!=NULL) {
         const char *name=de->d_name;
         const char *tail;
         char *path;
         int match=0;

         if (!strcmp(name,".") || !strcmp(name,"..")) continue;
         if (strncasecmp(name,base,blen)!=0) continue;
         tail=name+blen;

         /* Exact normal outputs: <prefix>.out, <prefix>.inp, <prefix>.sNp,
            <prefix>_inter.sNp.  Also remove parametric outputs and the
            numericized temp deck/sidecars produced by GEFANS. */
         if (tail[0]=='.') {
            if (!strcasecmp(tail,".out") || !strcasecmp(tail,".inp") ||
                touchstone_ext_matches(tail)) match=1;
         } else if (!strncasecmp(tail,"_inter.",7)) {
            if (touchstone_ext_matches(tail+6)) match=1; /* points at .sNp */
         } else if (tail[0]=='$' || tail[0]=='&') {
            if (name_has_sim_result_ext(name)) match=1;
         } else if (!strncasecmp(tail,"_gefans_param_tmp",17)) {
            if (name_has_sim_result_ext(name) || strstr(name,".segnum_tmp")) match=1;
         } else if (strstr(name,"_gefans_param_tmp")) {
            /* Covers uppercase NL sidecars such as PREFIX_GEFANS_PARAM_TMP.NL. */
            if (name_has_sim_result_ext(name) || strstr(name,".segnum_tmp")) match=1;
         }

         if (!match) continue;
         path=join_path_dup(dir,name);
         deleted += cleanup_delete_path_if_exists(path);
         free(path);
      }
      closedir(d);
   }

   {
      char *sr=join_path_dup(dir,"sim_results");
      char *tmp=join_path_dup(dir,"temp");
      deleted += cleanup_delete_path_if_exists(sr);
      deleted += cleanup_delete_path_if_exists(tmp);
      free(sr);
      free(tmp);
   }

   if (sim_log_textview) {
      char msg[192];
      snprintf(msg,sizeof(msg),"Cleanup: deleted %d previous simulation output/temp item(s).\n",deleted);
      sim_log_append(msg);
   }

   sparam_mark_dirty();
   free(prefix);
}

static char *inp_name_from_out_dup(const char *out)
{
   char *p,*dot;
   p=mymalloc(strlen(out)+8);
   strcpy(p,out);
   dot=strrchr(p,'.');
   if (dot && (!strcasecmp(dot,".out") || !strcasecmp(dot,".nec"))) strcpy(dot,".inp");
   else strcat(p,".inp");
   return p;
}

static int keep_numeric_inp_enabled(void)
{
   return (param_keep_inp_check && GTK_TOGGLE_BUTTON(param_keep_inp_check)->active) ? 1 : 0;
}

static int seg_rule_enabled(void)
{
   return (seg_rule_check && GTK_TOGGLE_BUTTON(seg_rule_check)->active) ? 1 : 0;
}

static double seg_rule_value(void)
{
   double v=0.0;
   if (seg_rule_entry) v=atof(entry_text_safe(seg_rule_entry));
   return v;
}

static void update_seg_rule_sensitivity(void)
{
   int en = seg_rule_enabled();
   if (seg_rule_entry) gtk_widget_set_sensitive(seg_rule_entry, en ? TRUE : FALSE);
}

static void cmd_seg_rule_toggled(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   update_seg_rule_sensitivity();
}

#define GEFANS_SEG_MAX_LINE 4096
#define GEFANS_SEG_MAX_TAGS 100000
#define GEFANS_C_M_PER_S 299792458.0

static int seg_starts_with_card(const char *line,const char *card)
{
   while (*line && isspace((unsigned char)*line)) line++;
   return (toupper((unsigned char)line[0])==toupper((unsigned char)card[0]) &&
           toupper((unsigned char)line[1])==toupper((unsigned char)card[1]));
}

static int seg_is_comment_or_blank(const char *line)
{
   const char *p=line;
   while (*p && isspace((unsigned char)*p)) p++;
   if (*p=='\0' || *p=='\n' || *p=='\r') return 1;
   if (toupper((unsigned char)p[0])=='C' && toupper((unsigned char)p[1])=='M' &&
       (p[2]=='\0' || isspace((unsigned char)p[2]))) return 1;
   return 0;
}

static int seg_tokenize(const char *line,char tokens[][128],int max_tokens)
{
   int count=0;
   const char *p=line;
   while (*p && count<max_tokens) {
      int j=0;
      while (*p && (isspace((unsigned char)*p) || *p==',')) p++;
      if (!*p || *p=='\n' || *p=='\r') break;
      while (*p && !isspace((unsigned char)*p) && *p!=',' && *p!='\n' && *p!='\r') {
         if (j<127) tokens[count][j++]=*p;
         p++;
      }
      tokens[count][j]=0;
      count++;
   }
   return count;
}

static int seg_parse_int(const char *s,int *out)
{
   char *end=NULL; long v=strtol(s,&end,10);
   if (s==end) return 0;
   while (*end) { if (!isspace((unsigned char)*end)) return 0; end++; }
   *out=(int)v; return 1;
}

static int seg_parse_double(const char *s,double *out)
{
   char *end=NULL; double v=strtod(s,&end);
   if (s==end) return 0;
   while (*end) { if (!isspace((unsigned char)*end)) return 0; end++; }
   *out=v; return 1;
}

static int seg_parse_fr_line(const char *line,double *fmax_line_mhz)
{
   char tok[16][128]; int n=seg_tokenize(line,tok,16);
   int i1=0,i2=0,i3=0,i4=0,nfreq; double f1=0.0,f2=0.0,fmax;
   if (n<7 || toupper((unsigned char)tok[0][0])!='F' || toupper((unsigned char)tok[0][1])!='R') return 0;
   if (!seg_parse_int(tok[1],&i1) || !seg_parse_int(tok[2],&i2) || !seg_parse_int(tok[3],&i3) || !seg_parse_int(tok[4],&i4)) return 0;
   if (!seg_parse_double(tok[5],&f1) || !seg_parse_double(tok[6],&f2)) return 0;
   (void)i3; (void)i4;
   nfreq=(i2<=0)?1:i2; fmax=f1;
   if (nfreq>1) {
      if (i1==0) fmax=f1+(nfreq-1)*f2;
      else if (i1==1) fmax=f1*pow(f2,(double)(nfreq-1));
      else fmax=(f2>f1)?f2:f1;
   }
   if (fmax<f1) fmax=f1;
   *fmax_line_mhz=fmax;
   return 1;
}

static int seg_parse_gw_line(const char *line,int *tag,int *nseg,double *x1,double *y1,double *z1,double *x2,double *y2,double *z2,double *rad)
{
   char tok[16][128]; int n=seg_tokenize(line,tok,16);
   if (n<10 || toupper((unsigned char)tok[0][0])!='G' || toupper((unsigned char)tok[0][1])!='W') return 0;
   return seg_parse_int(tok[1],tag) && seg_parse_int(tok[2],nseg) &&
          seg_parse_double(tok[3],x1) && seg_parse_double(tok[4],y1) && seg_parse_double(tok[5],z1) &&
          seg_parse_double(tok[6],x2) && seg_parse_double(tok[7],y2) && seg_parse_double(tok[8],z2) &&
          seg_parse_double(tok[9],rad);
}

static int seg_parse_ld_line(const char *line,int *tag,int *all_wires)
{
   char tok[16][128]; int n=seg_tokenize(line,tok,16); int ldtyp=0,ldtag=0,ldtagf=0,ldtagt=0;
   if (n<5 || toupper((unsigned char)tok[0][0])!='L' || toupper((unsigned char)tok[0][1])!='D') return 0;
   if (!seg_parse_int(tok[1],&ldtyp) || !seg_parse_int(tok[2],&ldtag) || !seg_parse_int(tok[3],&ldtagf) || !seg_parse_int(tok[4],&ldtagt)) return 0;
   (void)ldtyp; (void)ldtagf; (void)ldtagt;
   if (ldtag==0) *all_wires=1; else *tag=ldtag;
   return 1;
}

static int seg_parse_ex_line(const char *line,int *tag,int *all_wires)
{
   char tok[16][128]; int n=seg_tokenize(line,tok,16); int extype=0,extag=0,exseg=0;
   if (n<4 || toupper((unsigned char)tok[0][0])!='E' || toupper((unsigned char)tok[0][1])!='X') return 0;
   if (!seg_parse_int(tok[1],&extype) || !seg_parse_int(tok[2],&extag) || !seg_parse_int(tok[3],&exseg)) return 0;
   (void)extype; (void)exseg;
   if (extag==0) *all_wires=1; else *tag=extag;
   return 1;
}

static int apply_wire_seg_rule_to_file(const char *path,double seg_per_wl)
{
   int *protected_tags=NULL;
   FILE *fin=NULL,*fout=NULL;
   char line[GEFANS_SEG_MAX_LINE],tmp_path[4096];
   double fmax_mhz=-1.0,lambda_m;
   int protect_all_gw=0,gw_changed=0,gw_skipped=0;

   if (!path || seg_per_wl<=0.0) return 0;
   protected_tags=(int*)calloc(GEFANS_SEG_MAX_TAGS,sizeof(int));
   if (!protected_tags) return 0;
   fin=fopen(path,"r");
   if (!fin) { free(protected_tags); return 0; }
   while (fgets(line,sizeof(line),fin)) {
      if (seg_is_comment_or_blank(line)) continue;
      if (seg_starts_with_card(line,"FR")) {
         double fl=0.0; if (seg_parse_fr_line(line,&fl) && fl>fmax_mhz) fmax_mhz=fl;
      } else if (seg_starts_with_card(line,"LD")) {
         int tag=0,allw=0; if (seg_parse_ld_line(line,&tag,&allw)) { if (allw) protect_all_gw=1; else if (tag>0 && tag<GEFANS_SEG_MAX_TAGS) protected_tags[tag]=1; }
      } else if (seg_starts_with_card(line,"EX")) {
         int tag=0,allw=0; if (seg_parse_ex_line(line,&tag,&allw)) { if (allw) protect_all_gw=1; else if (tag>0 && tag<GEFANS_SEG_MAX_TAGS) protected_tags[tag]=1; }
      }
   }
   fclose(fin); fin=NULL;
   if (fmax_mhz<=0.0) { free(protected_tags); return 0; }
   lambda_m=GEFANS_C_M_PER_S/(fmax_mhz*1.0e6);
   snprintf(tmp_path,sizeof(tmp_path),"%s.segnum_tmp",path);
   fin=fopen(path,"r");
   fout=fopen(tmp_path,"w");
   if (!fin || !fout) { if (fin) fclose(fin); if (fout) fclose(fout); free(protected_tags); unlink(tmp_path); return 0; }
   while (fgets(line,sizeof(line),fin)) {
      int tag,nseg_old; double x1,y1,z1,x2,y2,z2,rad;
      if (seg_parse_gw_line(line,&tag,&nseg_old,&x1,&y1,&z1,&x2,&y2,&z2,&rad)) {
         int protect_this = protect_all_gw || (tag>0 && tag<GEFANS_SEG_MAX_TAGS && protected_tags[tag]);
         if (protect_this) {
            fputs(line,fout); gw_skipped++;
         } else {
            double dx=x2-x1,dy=y2-y1,dz=z2-z1;
            double len=sqrt(dx*dx+dy*dy+dz*dz);
            int nseg_new=(int)ceil(seg_per_wl*(len/lambda_m));
            if (nseg_new<1) nseg_new=1;
            fprintf(fout,"GW %d %d %.15g %.15g %.15g %.15g %.15g %.15g %.15g\n",tag,nseg_new,x1,y1,z1,x2,y2,z2,rad);
            if (nseg_new!=nseg_old) gw_changed++;
         }
      } else fputs(line,fout);
   }
   fclose(fin); fclose(fout);
   /* On POSIX rename(tmp,path) replaces an existing file.  On Windows it
      fails if the destination exists, which made the Wires Nr Seg rule fail
      after successfully writing the .segnum_tmp file.  Remove the generated
      numeric temp deck first, then install the segmented one. */
#ifdef _WIN32
   unlink(path);
#endif
   if (rename(tmp_path,path)!=0) { unlink(tmp_path); free(protected_tags); return 0; }
   if (sim_log_textview) {
      char msg[256];
      snprintf(msg,sizeof(msg),"Wire segment rule: %.10g seg/wavelength, GW changed %d, skipped %d.\n",seg_per_wl,gw_changed,gw_skipped);
      sim_log_append(msg);
   }
   free(protected_tags);
   return 1;
}

static int maybe_apply_wire_seg_rule(const char *path)
{
   double v;
   if (!seg_rule_enabled()) return 1;
   v=seg_rule_value();
   if (v<=0.0) { sim_log_append("ERROR: Wires Nr Seg rule value must be > 0.\n"); return 0; }
   if (!apply_wire_seg_rule_to_file(path,v)) { sim_log_append("ERROR: failed to apply Wires Nr Seg rule.\n"); return 0; }
   return 1;
}

static int copy_file_path(const char *src,const char *dst)
{
   FILE *in=fopen(src,"rb"),*out;
   char buf[8192]; size_t n;
   if (!in) return 0;
   out=fopen(dst,"wb");
   if (!out) { fclose(in); return 0; }
   while ((n=fread(buf,1,sizeof(buf),in))>0) if (fwrite(buf,1,n,out)!=n) { fclose(in); fclose(out); return 0; }
   fclose(in); fclose(out); return 1;
}

static char *replace_ext_dup(const char *path,const char *newext)
{
   char *p,*dot;
   p=mymalloc(strlen(path)+strlen(newext)+2);
   strcpy(p,path);
   dot=strrchr(p,'.');
   if (dot) strcpy(dot,newext);
   else strcat(p,newext);
   return p;
}

static char *temp_nl_upper_path_dup(const char *tmpnec)
{
   char *dir,*base,*dot,*out;
   size_t i;
   dir=dir_name_dup(tmpnec);
   base=base_name_dup(tmpnec);
   dot=strrchr(base,'.');
   if (dot) *dot=0;
   for (i=0;base[i];i++) base[i]=(char)toupper((unsigned char)base[i]);
   out=mymalloc(strlen(dir)+strlen(base)+8);
   sprintf(out,"%s/%s.NL",dir,base);
   free(dir);
   free(base);
   return out;
}

static char *find_file_case_insensitive_dup(const char *dir,const char *name)
{
   char *p;
   DIR *d;
   struct dirent *de;
   if (!dir || !*dir) dir=".";
   if (!name || !*name) return NULL;
   p=join_path_dup(dir,name);
   if (access(p,F_OK)==0) return p;
   free(p);
   d=opendir(dir);
   if (!d) return NULL;
   while ((de=readdir(d))!=NULL) {
      if (!strcasecmp(de->d_name,name)) {
         p=join_path_dup(dir,de->d_name);
         closedir(d);
         return p;
      }
   }
   closedir(d);
   return NULL;
}

static char *nl_source_path_dup(const char *orig_nec,const char *nl_token)
{
   char *dir,*bn,*src=NULL,*tokdir=NULL;
   const char *slash;
   if (!nl_token || !*nl_token) return NULL;
   if (nl_token[0]=='/' || (strlen(nl_token)>2 && nl_token[1]==':')) {
      if (access(nl_token,F_OK)==0) { src=mymalloc(strlen(nl_token)+1); strcpy(src,nl_token); }
      return src;
   }
   dir=dir_name_dup(orig_nec);
   slash=strrchr(nl_token,'/');
   if (!slash) slash=strrchr(nl_token,'\\');
   if (slash) {
      size_t n=(size_t)(slash-nl_token);
      tokdir=mymalloc(n+1);
      memcpy(tokdir,nl_token,n);
      tokdir[n]=0;
      bn=mymalloc(strlen(slash+1)+1);
      strcpy(bn,slash+1);
      { char *fulldir=join_path_dup(dir,tokdir); src=find_file_case_insensitive_dup(fulldir,bn); free(fulldir); }
      free(tokdir); free(bn); free(dir);
      return src;
   }
   src=find_file_case_insensitive_dup(dir,nl_token);
   free(dir);
   return src;
}

/* Server wrappers generally upload a same-prefix .NL sidecar derived from the
   input .nec name.  GEFANS normally runs a numericized temp deck such as
   antenna_gefans_param_tmp.nec, while the deck may still contain e.g.
   `NL ANTENNA.NL`.  Locally this works because the original NL file exists in
   the project folder, but the server wrapper uploads only the temp input and
   its derived sidecar.  For server mode, copy the referenced NL file to the
   temp prefix and rewrite the temp deck NL line accordingly. */
static int prepare_server_temp_nl_file(const char *tmpnec,const char *orig_nec)
{
   char **lines;
   int nlines=0,i,changed=0,ok=1;
   char *dstnl_upper=NULL,*dstnl_mixed=NULL,*dstnl_lower=NULL,*dstbn=NULL;
   if (!tmpnec || !orig_nec) return 1;
   lines=read_text_lines(tmpnec,&nlines);
   if (!lines) return 0;
   for (i=0;i<nlines;i++) {
      char *l=lines[i], *p0=l, *p, *start, *end;
      char save, *tok, *src;
      while (*p0 && isspace((unsigned char)*p0)) p0++;
      if (toupper((unsigned char)p0[0])!='N' || toupper((unsigned char)p0[1])!='L') continue;
      p=p0+2;
      if (*p && !isspace((unsigned char)*p)) continue;
      while (*p && isspace((unsigned char)*p)) p++;
      if (!*p) continue;
      start=p;
      while (*p && !isspace((unsigned char)*p)) p++;
      end=p;
      save=*end; *end=0;
      tok=mymalloc(strlen(start)+1);
      strcpy(tok,start);
      *end=save;
      src=nl_source_path_dup(orig_nec,tok);
      if (!src) {
         sim_log_append("ERROR: NL file referenced by input deck was not found locally.\n");
         free(tok); ok=0; break;
      }
      if (!dstnl_upper) {
         dstnl_upper=temp_nl_upper_path_dup(tmpnec);       /* e.g. NO_MORE_HORN_GEFANS_PARAM_TMP.NL */
         dstnl_mixed=replace_ext_dup(tmpnec,".NL");      /* e.g. No_more_horn_gefans_param_tmp.NL */
         dstnl_lower=replace_ext_dup(tmpnec,".nl");
         dstbn=base_name_dup(dstnl_upper);
      }
      /* Create all common local sidecar spellings.  Server wrappers often
         derive/upload the sidecar from the input basename and may use uppercase
         names, while NEC5 reads exactly the filename written in the NL card. */
      if (!copy_file_path(src,dstnl_upper) || !copy_file_path(src,dstnl_mixed) || !copy_file_path(src,dstnl_lower)) {
         sim_log_append("ERROR: could not create temporary NL sidecar for server run.\n");
         free(tok); free(src); ok=0; break;
      }
      {
         char *newline=mymalloc(strlen(dstbn)+8);
         sprintf(newline,"NL %s\n",dstbn);
         free(lines[i]);
         lines[i]=newline;
      }
      changed=1;
      free(tok); free(src);
   }
   if (ok && changed) ok=write_text_lines(tmpnec,lines,nlines);
   free_text_lines(lines,nlines);
   if (dstnl_upper) free(dstnl_upper);
   if (dstnl_mixed) free(dstnl_mixed);
   if (dstnl_lower) free(dstnl_lower);
   if (dstbn) free(dstbn);
   return ok;
}


static char *build_simulation_command_for(const char *nec,const char *out,int force_out_mode)
{
   char *solver=NULL,*qsolver=NULL,*qnec=NULL,*qout=NULL,*cmd=NULL,*qself=NULL,*solver_arg=NULL,*qsolver_arg=NULL;
   int parallel_mode, sparam_mode, log_mode, old_nec_snp_mode, server_mode, gpu_mode;
   size_t len;
   solver=selected_solver_path_dup();
   if (!solver || !*solver || access(solver,F_OK)!=0) { if (solver) free(solver); return NULL; }
   parallel_mode = sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active;
   if (force_out_mode==1) sparam_mode = 0;
   else if (force_out_mode==2) sparam_mode = 1;
   else sparam_mode = (sim_sparam_radio && GTK_TOGGLE_BUTTON(sim_sparam_radio)->active);
   log_mode = sim_log_check && GTK_TOGGLE_BUTTON(sim_log_check)->active;
   server_mode = (selected_solver_family()==3);
   gpu_mode = sim_gpu_radio && GTK_TOGGLE_BUTTON(sim_gpu_radio)->active;
   old_nec_snp_mode = (selected_solver_family()!=2);
   qnec=shell_quote_dup(nec); qsolver=shell_quote_dup(solver);
   { char *self=self_exe_path_dup(); qself=shell_quote_dup(self); free(self); }

   if (selected_solver_family()==0 && use_internal_nec2_solver()) {
      int mt_mode = sim_multithread_radio && GTK_TOGGLE_BUTTON(sim_multithread_radio)->active;
      int lapack_enabled = gefans_nec2c_lapack_enabled();
      char *internal_cmd = NULL;
      char *internal_parallel_cmd = NULL;
      char *qinternal_builtin_cmd = NULL;
      char *qnec_exe_cmd = NULL;
      int nth = gefans_internal_nec2_thread_count();

      if (gpu_mode) {
         sim_log_append("ERROR: internal NEC2 solver is CPU-only.\n");
         if (solver) free(solver);
         if (qsolver) free(qsolver);
         if (qnec) free(qnec);
         if (qself) free(qself);
         return NULL;
      }
      if (mt_mode && !lapack_enabled) {
         sim_log_append("WARNING: internal NEC2 was built without LAPACK/OpenBLAS; using built-in serial solver.\n");
         mt_mode = 0;
      }

      /* Command used for direct/internal non-parallel runs.  The default helper
         deliberately uses the original NEC2C built-in factr/factrs path even
         when GEFANS was linked with OpenBLAS.  Only the explicit -lapack helper
         enables ZGETRF/ZGETRS, and only for non-parallel Multithread mode. */
      {
         const char *helper = (mt_mode && lapack_enabled) ? " --gefans-nec2c-helper-lapack" : " --gefans-nec2c-helper";
         size_t plen;
#ifdef _WIN32
         if (mt_mode && lapack_enabled) {
            plen=strlen("set \"OPENBLAS_NUM_THREADS=123456\" && set \"GOTO_NUM_THREADS=123456\" && set \"OMP_NUM_THREADS=123456\" && set \"GEFANS_INTERNAL_NEC2_THREADS=123456\" && ")+strlen(qself)+strlen(helper)+96;
            internal_cmd=mymalloc(plen);
            snprintf(internal_cmd,plen,"set \"OPENBLAS_NUM_THREADS=%d\" && set \"GOTO_NUM_THREADS=%d\" && set \"OMP_NUM_THREADS=%d\" && set \"GEFANS_INTERNAL_NEC2_THREADS=%d\" && %s%s",nth,nth,nth,nth,qself,helper);
         } else
#endif
#ifndef _WIN32
         if (mt_mode && lapack_enabled) {
            plen=strlen("OPENBLAS_NUM_THREADS=123456 GOTO_NUM_THREADS=123456 OMP_NUM_THREADS=123456 GEFANS_INTERNAL_NEC2_THREADS=123456 ")+strlen(qself)+strlen(helper)+96;
            internal_cmd=mymalloc(plen);
            snprintf(internal_cmd,plen,"OPENBLAS_NUM_THREADS=%d GOTO_NUM_THREADS=%d OMP_NUM_THREADS=%d GEFANS_INTERNAL_NEC2_THREADS=%d %s%s",nth,nth,nth,nth,qself,helper);
         } else
#endif
         {
            plen=strlen(qself)+strlen(helper)+1;
            internal_cmd=mymalloc(plen);
            snprintf(internal_cmd,plen,"%s%s",qself,helper);
         }
      }
      /* Frequency-parallel NEC2 always uses the original built-in NEC2C matrix
         solver in each split job.  This avoids OpenBLAS state/nested-threading
         crashes seen when ZGETRF/ZGETRS is combined with process parallelism. */
      internal_parallel_cmd = mymalloc(strlen(qself)+strlen(" --gefans-nec2c-helper")+1);
      sprintf(internal_parallel_cmd,"%s --gefans-nec2c-helper",qself);
      qinternal_builtin_cmd = shell_quote_dup(internal_parallel_cmd);

      if (!sparam_mode) {
         qout=shell_quote_dup(out);
         if (!parallel_mode) {
            len=strlen(internal_cmd)+strlen(" ")+strlen(qnec)+strlen(" ")+strlen(qout)+1;
            cmd=mymalloc(len);
            snprintf(cmd,len,"%s %s %s",internal_cmd,qnec,qout);
         } else {
            /* Use the parallel helper's internal_nec2 marker instead of a
               nested nec_exe_cmd.  This avoids fragile Windows quoting and lets
               the helper launch the embedded NEC2 directly. */
            const char *pmode = (mt_mode && lapack_enabled) ? "internal_nec2_lapack" : "internal_nec2";
            char pbuf[64];
            if (mt_mode && lapack_enabled) snprintf(pbuf,sizeof(pbuf),"%s=%d",pmode,nth);
            else snprintf(pbuf,sizeof(pbuf),"%s",pmode);
            len=strlen(qself)+strlen(" --gefans-parallel-helper ")+strlen(pbuf)+strlen(" ")+strlen(qnec)+strlen(" ")+strlen(qout)+strlen(" debug")+16;
            cmd=mymalloc(len);
            snprintf(cmd,len,"%s --gefans-parallel-helper %s %s%s %s",qself,pbuf,log_mode?"debug ":"",qnec,qout);
         }
      } else {
         char z0arg[64];
         snprintf(z0arg,sizeof(z0arg),"1e-9 %.12g",r0);
         if (!parallel_mode) {
            /* S-parameter extraction repeatedly calls the solver per source.
               Use the stable built-in factr/factrs internal NEC2 path here,
               even when the GUI is in Multithread mode, to avoid OpenBLAS
               state/threading issues inside the SnP helper workflow. */
            const char *smarker = (mt_mode && lapack_enabled) ? "__GEFANS_SNP_INTERNAL_NEC2_LAPACK__" : "__GEFANS_SNP_INTERNAL_NEC2__";
            const char *prefix = "";
#ifdef _WIN32
            char envprefix[256];
            if (mt_mode && lapack_enabled) { snprintf(envprefix,sizeof(envprefix),"set \"OPENBLAS_NUM_THREADS=%d\" && set \"GOTO_NUM_THREADS=%d\" && set \"OMP_NUM_THREADS=%d\" && set \"GEFANS_INTERNAL_NEC2_THREADS=%d\" && ",nth,nth,nth,nth); prefix=envprefix; }
#else
            char envprefix[256];
            if (mt_mode && lapack_enabled) { snprintf(envprefix,sizeof(envprefix),"OPENBLAS_NUM_THREADS=%d GOTO_NUM_THREADS=%d OMP_NUM_THREADS=%d GEFANS_INTERNAL_NEC2_THREADS=%d ",nth,nth,nth,nth); prefix=envprefix; }
#endif
            len=strlen(prefix)+strlen(qself)+strlen(" --gefans-snp-helper ")+strlen(smarker)+strlen(" ")+strlen(qnec)+strlen(" ")+strlen(z0arg)+strlen(" -nec4")+16;
            cmd=mymalloc(len);
            snprintf(cmd,len,"%s%s --gefans-snp-helper %s %s %s -nec4",prefix,qself,smarker,qnec,z0arg);
         } else {
            const char *smarker = (mt_mode && lapack_enabled) ? "__GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK__" : "__GEFANS_SNP_INTERNAL_NEC2_PARALLEL__";
            const char *prefix = "";
#ifdef _WIN32
            char envprefix[256];
            if (mt_mode && lapack_enabled) { snprintf(envprefix,sizeof(envprefix),"set \"OPENBLAS_NUM_THREADS=%d\" && set \"GOTO_NUM_THREADS=%d\" && set \"OMP_NUM_THREADS=%d\" && set \"GEFANS_INTERNAL_NEC2_THREADS=%d\" && ",nth,nth,nth,nth); prefix=envprefix; }
#else
            char envprefix[256];
            if (mt_mode && lapack_enabled) { snprintf(envprefix,sizeof(envprefix),"OPENBLAS_NUM_THREADS=%d GOTO_NUM_THREADS=%d OMP_NUM_THREADS=%d GEFANS_INTERNAL_NEC2_THREADS=%d ",nth,nth,nth,nth); prefix=envprefix; }
#endif
            len=strlen(prefix)+strlen(qself)+strlen(" --gefans-snp-helper ")+strlen(smarker)+strlen(" ")+strlen(qnec)+strlen(z0arg)+strlen(" -nec4")+16;
            cmd=mymalloc(len);
            snprintf(cmd,len,"%s%s --gefans-snp-helper %s %s %s -nec4",prefix,qself,smarker,qnec,z0arg);
         }
      }

      if (parallel_mode) {
         char tbuf[160];
         if (mt_mode && lapack_enabled) snprintf(tbuf,sizeof(tbuf),"Using internal NEC2 LAPACK/OpenBLAS solver for frequency-parallel split jobs (%d thread%s per job).\n",nth,nth==1?"":"s");
         else snprintf(tbuf,sizeof(tbuf),"Using internal NEC2 built-in solver for frequency-parallel split jobs.\n");
         sim_log_append(tbuf);
      }
      if (sparam_mode) {
         char tbuf[160];
         if (mt_mode && lapack_enabled) snprintf(tbuf,sizeof(tbuf),"Using internal NEC2 LAPACK/OpenBLAS solver for S-parameter extraction (%d thread%s).\n",nth,nth==1?"":"s");
         else snprintf(tbuf,sizeof(tbuf),"Using internal NEC2 built-in solver for S-parameter extraction.\n");
         sim_log_append(tbuf);
      }

      if (mt_mode && lapack_enabled && !sparam_mode) {
         char tbuf[128];
         snprintf(tbuf,sizeof(tbuf),"Using internal NEC2 solver with LAPACK/OpenBLAS multithread mode (%d thread%s).\n", nth, nth==1?"":"s");
         sim_log_append(tbuf);
      } else if (mt_mode && lapack_enabled && sparam_mode)
         sim_log_append("Using internal NEC2 solver with LAPACK/OpenBLAS ZGETRF/ZGETRS for S-parameter runs.\n");
      else if (parallel_mode)
         sim_log_append("Using internal NEC2 solver in frequency-parallel mode.\n");
      else
         sim_log_append("Using internal NEC2 solver with built-in NEC2C factor/solve.\n");
      if (internal_cmd) free(internal_cmd);
      if (internal_parallel_cmd) free(internal_parallel_cmd);
      if (qinternal_builtin_cmd) free(qinternal_builtin_cmd);
      if (qnec_exe_cmd) free(qnec_exe_cmd);
      if (solver) free(solver);
      if (qsolver) free(qsolver);
      if (qnec) free(qnec);
      if (qout) free(qout);
      if (qself) free(qself);
      return cmd;
   }

   if (server_mode) {
      char *bn_nec=base_name_dup(nec);
      char *bn_out=out ? base_name_dup(out) : NULL;
      char *qbn_nec=shell_quote_dup(bn_nec);
      char *qbn_out=bn_out ? shell_quote_dup(bn_out) : NULL;

      /* Server wrappers upload/download files themselves.  They expect names
         relative to the current project directory, not absolute local paths,
         because the remote machine cannot see paths like /home/.../project.
         run_command_in_nec_dir() already cd's to the NEC directory, so pass
         only basenames here. */
      if (!sparam_mode) {
         len=strlen(qsolver)+strlen(qbn_nec)+strlen(qbn_out)+strlen(" -par_gpu")+8;
         cmd=mymalloc(len);
         snprintf(cmd,len,"%s %s %s %s",qsolver,qbn_nec,qbn_out,gpu_mode?"-par_gpu":"-par_cpu");
      } else {
         len=strlen(qsolver)+strlen(qbn_nec)+strlen(" -SnP -par_gpu")+8;
         cmd=mymalloc(len);
         snprintf(cmd,len,"%s %s -SnP %s",qsolver,qbn_nec,gpu_mode?"-par_gpu":"-par_cpu");
      }
      free(bn_nec);
      if (bn_out) free(bn_out);
      free(qbn_nec);
      if (qbn_out) free(qbn_out);
   } else if (!sparam_mode) {
      qout=shell_quote_dup(out);
      if (!parallel_mode) {
         len=strlen(qsolver)+strlen(qnec)+strlen(qout)+8;
         cmd=mymalloc(len); snprintf(cmd,len,"%s %s %s",qsolver,qnec,qout);
      } else {
         char *necarg=mymalloc(strlen("nec_exe=")+strlen(solver)+1);
         sprintf(necarg,"nec_exe=%s",solver);
         qsolver_arg=shell_quote_dup(necarg); free(necarg);
         len=strlen(qself)+strlen(" --gefans-parallel-helper ")+strlen(qsolver_arg)+strlen(qnec)+strlen(qout)+48;
         cmd=mymalloc(len); snprintf(cmd,len,"%s --gefans-parallel-helper %s %s%s%s %s",qself,qsolver_arg,gpu_mode?"gpu ":"",log_mode?"debug ":"",qnec,qout);
      }
   } else {
      if (!parallel_mode) {
         char z0arg[64]; snprintf(z0arg,sizeof(z0arg),"1e-9 %.12g",r0);
         len=strlen(qself)+strlen(" --gefans-snp-helper ")+strlen(qsolver)+strlen(qnec)+strlen(z0arg)+(old_nec_snp_mode?strlen(" -nec4"):0)+12;
         cmd=mymalloc(len); snprintf(cmd,len,"%s --gefans-snp-helper %s %s %s%s",qself,qsolver,qnec,z0arg,old_nec_snp_mode?" -nec4":"");
      } else {
         char *self=self_exe_path_dup(); char *qself_inner=shell_quote_dup(self);
         size_t slen=strlen(qself_inner)+strlen(" --gefans-parallel-helper nec_exe=")+strlen(solver)+32;
         solver_arg=mymalloc(slen);
         snprintf(solver_arg,slen,"%s --gefans-parallel-helper nec_exe=%s%s%s",qself_inner,solver,gpu_mode?" gpu":"",log_mode?" debug":"");
         free(self); free(qself_inner); qsolver_arg=shell_quote_dup(solver_arg);
         { char z0arg[64]; snprintf(z0arg,sizeof(z0arg),"1e-9 %.12g",r0);
         len=strlen(qself)+strlen(" --gefans-snp-helper ")+strlen(qsolver_arg)+strlen(qnec)+strlen(z0arg)+(old_nec_snp_mode?strlen(" -nec4"):0)+12;
         cmd=mymalloc(len); snprintf(cmd,len,"%s --gefans-snp-helper %s %s %s%s",qself,qsolver_arg,qnec,z0arg,old_nec_snp_mode?" -nec4":""); }
      }
   }
   if (solver) free(solver);
   if (qsolver) free(qsolver);
   if (qnec) free(qnec);
   if (qout) free(qout);
   if (qself) free(qself);
   if (solver_arg) free(solver_arg);
   if (qsolver_arg) free(qsolver_arg);
   return cmd;
}

static int run_command_in_nec_dir(const char *nec,const char *cmd)
{
   int rc;
   struct stat st;
   char *workdir=dir_name_dup(nec);
   char *solver=selected_solver_path_dup();
   char *sdir=solver ? dir_name_dup(solver) : solver_dir_for_path_env_dup();
   char *libdir=mymalloc(strlen(sdir)+strlen("/lib")+1);
   char *wrapped;
   int have_libdir;

   /* Put the selected solver directory in the child PATH, and if a sibling
      lib directory exists, put it before PATH as well.  On Windows this is
      required for solver DLLs such as libopenblas.dll: the loader searches
      the child process PATH, not GEFANS' project directory. */
   sprintf(libdir,"%s/lib",sdir);
   have_libdir = (stat(libdir,&st)==0 && S_ISDIR(st.st_mode));

#ifdef _WIN32
   {
      char *qwork=cmd_quote_dup(workdir);
      /* run_command_to_log() passes this string as argv[3] to
         cmd.exe /S /C using CreateProcessA().  Do not prepend cmd.exe here;
         otherwise GLib command-line parsing breaks on Windows paths/quotes. */
      if (have_libdir) {
         wrapped=mymalloc(strlen("cd /d ")+strlen(qwork)+strlen(" && set \"PATH=")+strlen(sdir)+1+strlen(libdir)+strlen(";%PATH%\" && ")+strlen(cmd)+1);
         sprintf(wrapped,"cd /d %s && set \"PATH=%s;%s;%%PATH%%\" && %s",qwork,sdir,libdir,cmd);
      } else {
         wrapped=mymalloc(strlen("cd /d ")+strlen(qwork)+strlen(" && set \"PATH=")+strlen(sdir)+strlen(";%PATH%\" && ")+strlen(cmd)+1);
         sprintf(wrapped,"cd /d %s && set \"PATH=%s;%%PATH%%\" && %s",qwork,sdir,cmd);
      }
      free(qwork);
   }
#else
   {
      char *qwork=shell_quote_dup(workdir);
      char *qsdir=shell_quote_dup(sdir);
      char *qlibdir=NULL;
      if (have_libdir) {
         qlibdir=shell_quote_dup(libdir);
         wrapped=mymalloc(strlen("cd ")+strlen(qwork)+strlen(" && PATH=")+strlen(qsdir)+strlen(":$PATH LD_LIBRARY_PATH=")+strlen(qlibdir)+strlen(":$LD_LIBRARY_PATH ")+strlen(cmd)+1);
         sprintf(wrapped,"cd %s && PATH=%s:$PATH LD_LIBRARY_PATH=%s:$LD_LIBRARY_PATH %s",qwork,qsdir,qlibdir,cmd);
      } else {
         wrapped=mymalloc(strlen("cd ")+strlen(qwork)+strlen(" && PATH=")+strlen(qsdir)+strlen(":$PATH ")+strlen(cmd)+1);
         sprintf(wrapped,"cd %s && PATH=%s:$PATH %s",qwork,qsdir,cmd);
      }
      free(qwork); free(qsdir); if (qlibdir) free(qlibdir);
   }
#endif

   rc=run_command_to_log(wrapped);
   free(workdir); if (solver) free(solver); free(sdir); free(libdir);
   free(wrapped);
   return rc;
}

static void update_parametric_sensitivity(void)
{
   int active = param_combo ? gtk_combo_box_get_active(GTK_COMBO_BOX(param_combo)) : 0;
   int en = (active>0);
   if (param_start_entry) gtk_widget_set_sensitive(param_start_entry,en);
   if (param_stop_entry) gtk_widget_set_sensitive(param_stop_entry,en);
   if (param_step_entry) gtk_widget_set_sensitive(param_step_entry,en);
   if (param_run_button) gtk_widget_set_sensitive(param_run_button,en);

   /* Parametric sweep supports NEC .out, S-parameters, and Both. */
   if (sim_sparam_radio) gtk_widget_set_sensitive(sim_sparam_radio,TRUE);
   if (sim_both_radio) gtk_widget_set_sensitive(sim_both_radio,TRUE);
}

static void cmd_param_var_changed(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   update_parametric_sensitivity();
}

static void refresh_parametric_variables(void)
{
   char **lines; int nlines=0,i;
   int old_count=param_var_count;
   ParamVar pv;
   if (!param_combo) return;
   { int rm; for (rm=0; rm<=old_count; rm++) gtk_combo_box_remove_text(GTK_COMBO_BOX(param_combo),0); }
   param_var_count=0;
   gtk_combo_box_append_text(GTK_COMBO_BOX(param_combo),"Variable");
   if (inputfilename && *inputfilename) {
      lines=read_text_lines(inputfilename,&nlines);
      if (lines) {
         for (i=0;i<nlines && param_var_count<128;i++) {
            ParamVar pvs[32];
            int npv=parse_param_line_for_vars(lines[i],i,pvs,(int)(sizeof(pvs)/sizeof(pvs[0])));
            int ip;
            for (ip=0; ip<npv && param_var_count<128; ip++) {
               int j,seen=0;
               pv=pvs[ip];
               for (j=0;j<param_var_count;j++) if (!strcasecmp(param_var_names[j],pv.name)) seen=1;
               if (seen) continue;
               snprintf(param_var_names[param_var_count],sizeof(param_var_names[param_var_count]),"%.*s",(int)sizeof(param_var_names[param_var_count])-1,pv.name);
               gtk_combo_box_append_text(GTK_COMBO_BOX(param_combo),param_var_names[param_var_count]);
               param_var_count++;
            }
         }
         free_text_lines(lines,nlines);
      }
   }
   gtk_combo_box_set_active(GTK_COMBO_BOX(param_combo),0);
   update_parametric_sensitivity();
}

static int estimate_parametric_steps(double startv,double stopv,double stepv)
{
   int n=0;
   double v;
   if (stepv==0.0 || (stopv-startv)*stepv < 0.0) return 0;
   for (v=startv; (stepv>0.0)?(v<=stopv+1e-12):(v>=stopv-1e-12); v+=stepv) {
      if (++n>100000) break;
   }
   return n;
}

static void run_parametric_clicked(GtkWidget *w,gpointer data)
{
   const char *nec=inputfilename;
   int active,nlines=0,idx=0,rc=0;
   char **lines=NULL;
   ParamVar pv;
   double startv,stopv,stepv,value;
   char valstr[128], original_value[128];
   char *tmpnec=NULL,*outname=NULL,*cmd=NULL,*tmpnl=NULL;
   const char *varname;
   int sparam_mode=0,both_mode=0;
   int nsteps=0, frsteps=1, ports=1, out_units=0, snp_units=0;
   time_t wall_start=0;
   (void)w; (void)data;
   sim_log_clear();
   wall_start=time(NULL);
   /* Reset stop state at the beginning of every new parametric run too. */
   sim_stop_requested=0;
   sim_stop_kill_ticks=0;
#ifdef _WIN32
   sim_win_process_handle=NULL;
   sim_win_job_handle=NULL;
#endif
   if (!nec || !*nec) { sim_log_append("ERROR: no NEC file is loaded.\n"); return; }
   if (!solvers_init_loaded) { sim_log_append("ERROR: solvers.init is not loaded or no valid solver exists.\n"); return; }
   if (!param_combo) { sim_log_append("ERROR: parametric variable selector is not available.\n"); return; }
   active=gtk_combo_box_get_active(GTK_COMBO_BOX(param_combo));
   if (active<=0 || active>param_var_count) { sim_log_append("ERROR: select a PA/SY variable first.\n"); return; }
   varname=param_var_names[active-1];
   sparam_mode = sim_sparam_radio && GTK_TOGGLE_BUTTON(sim_sparam_radio)->active;
   both_mode = sim_both_radio && GTK_TOGGLE_BUTTON(sim_both_radio)->active;
   startv=atof(entry_text_safe(param_start_entry));
   stopv=atof(entry_text_safe(param_stop_entry));
   stepv=atof(entry_text_safe(param_step_entry));
   if (stepv==0.0) { sim_log_append("ERROR: parametric Step must not be zero.\n"); return; }
   if ((stopv-startv)*stepv < 0.0) { sim_log_append("ERROR: parametric Step sign does not reach Stop.\n"); return; }
   lines=read_text_lines(nec,&nlines);
   if (!lines) { sim_log_append("ERROR: could not read NEC input file.\n"); return; }
   if (!find_param_var_in_lines(lines,nlines,varname,&pv)) { sim_log_append("ERROR: selected PA/SY variable is invalid.\n"); free_text_lines(lines,nlines); return; }
   strncpy(original_value,pv.original_value,sizeof(original_value)-1); original_value[sizeof(original_value)-1]=0;
   tmpnec=temp_param_nec_name_dup(nec);
   nsteps=estimate_parametric_steps(startv,stopv,stepv);
   frsteps=estimate_total_fr_steps_from_nec(nec);
   if (frsteps<1) frsteps=1;
   ports=estimate_ex_ports_from_nec(nec);
   if (ports<1) ports=1;
   out_units = (!sparam_mode || both_mode) ? frsteps : 0;
   snp_units = (sparam_mode || both_mode) ? (ports*frsteps) : 0;
   sim_progress_param_begin(nsteps * (out_units+snp_units>0 ? out_units+snp_units : 1));
   delete_old_simulation_files_for_nec(nec);
   sim_log_append("\nStarting parametric analysis...\n");
   for (value=startv; (stepv>0.0)?(value<=stopv+1e-12):(value>=stopv-1e-12); value+=stepv) {
      snprintf(valstr,sizeof(valstr),"%.12g",value);
      if (++idx>100000) { sim_log_append("ERROR: too many parametric steps.\n"); rc=1; break; }
      replace_line_value(&lines[pv.line_index],pv.val_start,pv.val_end,valstr);
      if (!write_text_lines(nec,lines,nlines)) { sim_log_append("ERROR: could not write NEC input file.\n"); rc=1; break; }
      if (!write_numericized_nec(tmpnec,lines,nlines)) { sim_log_append("ERROR: could not write temporary numeric NEC file.\n"); rc=1; break; }
      if (!maybe_apply_wire_seg_rule(tmpnec)) { rc=1; break; }
      if (selected_solver_family()==3 && !prepare_server_temp_nl_file(tmpnec,nec)) { rc=1; break; }
      sim_log_append("\n--- Parametric step ---\n");
      if (!sparam_mode || both_mode) {
         outname=out_name_from_nec_value_dup(nec,varname,valstr);
         if (keep_numeric_inp_enabled()) {
            char *inpname=inp_name_from_out_dup(outname);
            if (!copy_file_path(tmpnec,inpname)) sim_log_append("WARNING: could not write .inp copy.\n");
            free(inpname);
         }
         cmd=build_simulation_command_for(tmpnec,outname,1);
         if (!cmd) { sim_log_append("ERROR: selected solver executable does not exist.\n"); rc=1; free(outname); outname=NULL; break; }
         if (selected_solver_family()==3) {
            sim_progress_begin_unsupported("Server progress not supported");
         } else {
            sim_progress_begin(tmpnec,outname,outname,estimate_total_fr_steps_from_nec(tmpnec),sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active);
            sim_progress_param_set_current_units(out_units>0 ? out_units : estimate_total_fr_steps_from_nec(tmpnec));
         }
         rc=run_command_in_nec_dir(nec,cmd);
         if (rc==0 && !sim_stop_requested) sim_progress_param_advance_current();
         free(cmd); cmd=NULL; free(outname); outname=NULL;
         if (rc!=0) break;
      } else if (keep_numeric_inp_enabled()) {
         char *stem=sweep_sparam_stem_from_nec_dup(nec,varname,valstr);
         char *inpname=mymalloc(strlen(stem)+8);
         sprintf(inpname,"%s.inp",stem);
         if (!copy_file_path(tmpnec,inpname)) sim_log_append("WARNING: could not write .inp copy.\n");
         free(inpname); free(stem);
      }
      if (rc==0 && !sim_stop_requested && (sparam_mode || both_mode)) {
         cmd=build_simulation_command_for(tmpnec,NULL,2);
         if (!cmd) { sim_log_append("ERROR: could not build S-parameter simulation command.\n"); rc=1; break; }
         if (selected_solver_family()==3) {
            sim_progress_begin_unsupported("Server progress not supported");
         } else {
            sim_progress_begin_snp(tmpnec,estimate_ex_ports_from_nec(tmpnec),estimate_total_fr_steps_from_nec(tmpnec),sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active);
            sim_progress_param_set_current_units(snp_units>0 ? snp_units : ports*frsteps);
         }
         rc=run_command_in_nec_dir(nec,cmd);
         if (rc==0 && !sim_stop_requested) sim_progress_param_advance_current();
         free(cmd); cmd=NULL;
         if (rc==0 && !sim_stop_requested) rename_snp_outputs_to_sweep_base(tmpnec,nec,varname,valstr);
         if (rc!=0) break;
      }
      replace_line_value(&lines[pv.line_index],pv.val_start,pv.val_end,original_value);
      find_param_var_in_lines(lines,nlines,varname,&pv);
   }
   replace_line_value(&lines[pv.line_index],pv.val_start,pv.val_end,original_value);
   write_text_lines(nec,lines,nlines);
   if (tmpnec) {
      tmpnl=temp_nl_upper_path_dup(tmpnec);
      unlink(tmpnl);
      free(tmpnl);
      tmpnl=replace_ext_dup(tmpnec,".NL");
      unlink(tmpnl);
      free(tmpnl);
      tmpnl=replace_ext_dup(tmpnec,".nl");
      unlink(tmpnl);
      free(tmpnl);
      unlink(tmpnec);
      free(tmpnec);
   }
   free_text_lines(lines,nlines);
   if (rc==0) {
      sim_progress_set(1.0,"Param 100%");
      sim_log_append("\nParametric analysis completed.\n");
   } else {
      sim_log_append("\nParametric analysis stopped with errors.\n");
   }
   sim_log_append_simulation_time(wall_start);
   sim_progress_param_end();
   if (rc!=0 || sim_stop_requested) {
      delete_old_simulation_files_for_nec(nec);
   }
   force_clean_reload_after_simulation(nec);
}

static void run_simulation_clicked(GtkWidget *w,gpointer data)
{
   char *solver=NULL,*out=NULL,*cmd=NULL,*tmpnec=NULL,*tmpout=NULL,*tmpnl=NULL;
   const char *nec=inputfilename;
   int sparam_mode, both_mode;
   char **lines=NULL;
   int nlines=0;
   time_t wall_start=0;
   (void)w; (void)data;

   if (!nec || !*nec) return;
   stop_animation_before_reload_or_open();
   if (!solvers_init_loaded) {
      sim_log_append("ERROR: solvers.init is not loaded or no valid solver exists.\n");
      return;
   }
   solver=selected_solver_path_dup();
   if (!solver || !*solver || access(solver,F_OK)!=0) {
      sim_log_append("ERROR: selected solver executable does not exist.\n");
      if (solver) free(solver);
      return;
   }
   free(solver);

   sim_log_clear();
   wall_start=time(NULL);
   /* A previous Stop Sim must not block the next run.  This is especially
      important for S-parameter-only mode, where the first actual command is
      skipped if sim_stop_requested is still set from an earlier stopped run. */
   sim_stop_requested=0;
   sim_stop_kill_ticks=0;
#ifdef _WIN32
   sim_win_process_handle=NULL;
   sim_win_job_handle=NULL;
#endif
   sparam_mode = sim_sparam_radio && GTK_TOGGLE_BUTTON(sim_sparam_radio)->active;
   both_mode = sim_both_radio && GTK_TOGGLE_BUTTON(sim_both_radio)->active;
   if (sparam_mode && !both_mode)
      sim_log_append("Mode: S parameter only (NEC solver runs internally per port; no standalone NEC .out run).\n");
   else if (both_mode)
      sim_log_append("Mode: Both (standalone NEC .out run plus S-parameter extraction).\n");
   else
      sim_log_append("Mode: NEC .out only.\n");
   delete_old_simulation_files_for_nec(nec);

   lines=read_text_lines(nec,&nlines);
   if (!lines) {
      sim_log_append("ERROR: could not read NEC input file.\n");
      sim_log_append_simulation_time(wall_start);
      return;
   }
   tmpnec=temp_param_nec_name_dup(nec);
   if (!write_numericized_nec(tmpnec,lines,nlines)) {
      sim_log_append("ERROR: could not write temporary numeric NEC file.\n");
      free_text_lines(lines,nlines);
      free(tmpnec);
      sim_log_append_simulation_time(wall_start);
      return;
   }
   if (!maybe_apply_wire_seg_rule(tmpnec)) {
      free_text_lines(lines,nlines);
      free(tmpnec);
      sim_log_append_simulation_time(wall_start);
      return;
   }
   if (selected_solver_family()==3 && !prepare_server_temp_nl_file(tmpnec,nec)) {
      free_text_lines(lines,nlines);
      free(tmpnec);
      sim_log_append_simulation_time(wall_start);
      return;
   }
   tmpout=out_name_from_nec_dup(tmpnec);

   if (keep_numeric_inp_enabled()) {
      char *inpname;
      if (!sparam_mode || both_mode) {
         out=out_name_from_nec_dup(nec);
         inpname=inp_name_from_out_dup(out);
      } else {
         inpname=inp_name_from_out_dup(nec);
      }
      if (!copy_file_path(tmpnec,inpname)) sim_log_append("WARNING: could not write .inp copy.\n");
      free(inpname);
   }
   if (!out && (!sparam_mode || both_mode)) out=out_name_from_nec_dup(nec);

   {
      int run_rc=0;
      if (!sparam_mode || both_mode) {
         cmd=build_simulation_command_for(tmpnec,out,1);
         if (out) unlink(out);
         if (selected_solver_family()==3)
            sim_progress_begin_unsupported("Server progress not supported");
         else
            sim_progress_begin(nec,out,tmpout,estimate_total_fr_steps_from_nec(tmpnec),sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active);
         if (!cmd) {
            sim_log_append("ERROR: could not build NEC .out simulation command.\n");
            run_rc=1;
         } else {
            run_rc=run_command_in_nec_dir(nec,cmd);
            free(cmd); cmd=NULL;
         }
      }

      if (run_rc==0 && !sim_stop_requested && (sparam_mode || both_mode)) {
         cmd=build_simulation_command_for(tmpnec,NULL,2);
         if (selected_solver_family()==3)
            sim_progress_begin_unsupported("Server progress not supported");
         else
            sim_progress_begin_snp(tmpnec,estimate_ex_ports_from_nec(tmpnec),estimate_total_fr_steps_from_nec(tmpnec),sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active);
         if (!cmd) {
            sim_log_append("ERROR: could not build S-parameter simulation command.\n");
            run_rc=1;
         } else {
            run_rc=run_command_in_nec_dir(nec,cmd);
            free(cmd); cmd=NULL;
            if (run_rc==0 && !sim_stop_requested) rename_snp_outputs_to_original_base(tmpnec,nec);
         }
      }

      if (tmpnec) {
         tmpnl=temp_nl_upper_path_dup(tmpnec);
         unlink(tmpnl);
         free(tmpnl);
         tmpnl=replace_ext_dup(tmpnec,".NL");
         unlink(tmpnl);
         free(tmpnl);
         tmpnl=replace_ext_dup(tmpnec,".nl");
         unlink(tmpnl);
         free(tmpnl);
         unlink(tmpnec);
         free(tmpnec);
      }
      free_text_lines(lines,nlines);

      if ((sim_stop_requested || run_rc!=0) && tmpout) unlink(tmpout);
      if (sim_stop_requested || run_rc!=0) {
         /* Do not leave stale or partial generated results after Stop Sim or
            failed simulations.  This mirrors the Linux policy: every new run
            owns its result set, and aborted runs leave no usable .out/.sNp. */
         delete_old_simulation_files_for_nec(nec);
         force_clean_reload_after_simulation(nec);
      }

      if (run_rc==0 && !sim_stop_requested) {
         /* Reload after every simulation mode, not only NEC .out.  S-parameter
            runs delete old .out files, so without this numneco/rp_index keep
            stale .out data in memory and can pin markers or crash on reload. */
         force_clean_reload_after_simulation(nec);
         if (sparam_mode && !both_mode) {
            sim_results_tab=1;
            plot2_sparam=1;
            if (sim_results_notebook)
               gtk_notebook_set_current_page(GTK_NOTEBOOK(sim_results_notebook),1);
            sparam_mark_dirty();
         }
         redraw2=1;
      }
   }
   sim_log_append_simulation_time(wall_start);
   if (out) free(out);
   if (tmpout) free(tmpout);
}

static void update_simulation_sensitivity(void)
{
   int is_server = sim_server_radio && GTK_TOGGLE_BUTTON(sim_server_radio)->active;
   int is_gpu = sim_gpu_radio && GTK_TOGGLE_BUTTON(sim_gpu_radio)->active;
   int is_parallel = sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active;
   int internal_nec2 = use_internal_nec2_solver();
   int i;

   if (sim_page_widget) gtk_widget_set_sensitive(sim_page_widget, solvers_init_loaded ? TRUE : FALSE);
   if (!solvers_init_loaded) return;

   for (i=0;i<4;i++) {
      if (sim_solver_radio[i]) gtk_widget_set_sensitive(sim_solver_radio[i], sim_solver_available[i] ? TRUE : FALSE);
   }
   if (internal_nec2) {
      /* Make NEC2 available through the embedded solver, but do not force-select
         it.  Users may keep internal NEC2 enabled and still choose NEC4, NEC5,
         or Server solvers from the Simulation tab. */
      sim_solver_available[0]=1;
      sim_solver_mode_available[0][0]=1;
      sim_solver_mode_available[0][1]=gefans_nec2c_lapack_enabled() ? 1 : 0;
      if (sim_solver_radio[0]) gtk_widget_set_sensitive(sim_solver_radio[0], TRUE);
   }
   for (i=0;i<3;i++) if (solver_entries[0][i]) gtk_widget_set_sensitive(solver_entries[0][i], internal_nec2 ? FALSE : TRUE);
   if (internal_nec2_threads_entry) gtk_widget_set_sensitive(internal_nec2_threads_entry, internal_nec2 ? TRUE : FALSE);
   for (i=0;i<4;i++) {
      if (sim_solver_radio[i] && GTK_TOGGLE_BUTTON(sim_solver_radio[i])->active && !sim_solver_available[i]) {
         select_first_available_solver_radio();
         break;
      }
   }

   is_server = sim_server_radio && GTK_TOGGLE_BUTTON(sim_server_radio)->active;
   is_gpu = sim_gpu_radio && GTK_TOGGLE_BUTTON(sim_gpu_radio)->active;
   internal_nec2 = use_internal_nec2_solver() && selected_solver_family()==0;
   if (internal_nec2) {
      int lapack_enabled = gefans_nec2c_lapack_enabled();
      if (sim_cpu_radio) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_cpu_radio), TRUE);
      if (sim_seqmt_frame) gtk_widget_set_sensitive(sim_seqmt_frame, TRUE);
      if (sim_seq_radio) gtk_widget_set_sensitive(sim_seq_radio, TRUE);
      if (sim_multithread_radio) gtk_widget_set_sensitive(sim_multithread_radio, lapack_enabled ? TRUE : FALSE);
      if (!lapack_enabled && sim_multithread_radio && GTK_TOGGLE_BUTTON(sim_multithread_radio)->active && sim_seq_radio)
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_seq_radio), TRUE);
      if (sim_gpu_radio) gtk_widget_set_sensitive(sim_gpu_radio, FALSE);
      if (sim_serial_radio) gtk_widget_set_sensitive(sim_serial_radio, TRUE);
      /* Internal NEC2 parallel is allowed in both Sequential and Multithread
         UI modes.  Frequency-parallel split jobs always use the stable built-in
         factr/factrs helper, while the OpenBLAS/LAPACK path is used only for
         non-parallel Multithread runs. */
      if (sim_parallel_radio) gtk_widget_set_sensitive(sim_parallel_radio, TRUE);
      is_parallel = sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active;
      if (sim_log_check) gtk_widget_set_sensitive(sim_log_check, is_parallel ? TRUE : FALSE);
      if (sim_log_check && !is_parallel) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_log_check), FALSE);
      if (sim_sparam_radio) gtk_widget_set_sensitive(sim_sparam_radio, TRUE);
      if (sim_both_radio) gtk_widget_set_sensitive(sim_both_radio, TRUE);
      return;
   }
   if (is_server) {
      if (sim_seqmt_frame) gtk_widget_set_sensitive(sim_seqmt_frame, FALSE);
      if (sim_seq_radio) gtk_widget_set_sensitive(sim_seq_radio, FALSE);
      if (sim_multithread_radio) gtk_widget_set_sensitive(sim_multithread_radio, FALSE);
      if (sim_serial_radio) gtk_widget_set_sensitive(sim_serial_radio, FALSE);
      if (sim_parallel_radio) gtk_widget_set_sensitive(sim_parallel_radio, TRUE);
      if (sim_parallel_radio) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_parallel_radio), TRUE);
      if (sim_cpu_radio) gtk_widget_set_sensitive(sim_cpu_radio, TRUE);
      if (sim_gpu_radio) gtk_widget_set_sensitive(sim_gpu_radio, TRUE);
   } else {
      int fam=selected_solver_family();
      int seq_ok=(fam>=0 && fam<3 && sim_solver_mode_available[fam][0]);
      int mt_ok=(fam>=0 && fam<3 && sim_solver_mode_available[fam][1]);
      int gpu_ok=(fam>=0 && fam<3 && sim_solver_mode_available[fam][2]);
      if (sim_cpu_radio) gtk_widget_set_sensitive(sim_cpu_radio, (seq_ok||mt_ok) ? TRUE : FALSE);
      if (sim_gpu_radio) gtk_widget_set_sensitive(sim_gpu_radio, gpu_ok ? TRUE : FALSE);
      if (is_gpu && !gpu_ok && sim_cpu_radio && (seq_ok||mt_ok)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_cpu_radio), TRUE);
      if (!is_gpu && !(seq_ok||mt_ok) && sim_gpu_radio && gpu_ok) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_gpu_radio), TRUE);
      is_gpu = sim_gpu_radio && GTK_TOGGLE_BUTTON(sim_gpu_radio)->active;
      if (sim_seqmt_frame) gtk_widget_set_sensitive(sim_seqmt_frame, is_gpu ? FALSE : TRUE);
      if (sim_seq_radio) gtk_widget_set_sensitive(sim_seq_radio, (!is_gpu && seq_ok) ? TRUE : FALSE);
      if (sim_multithread_radio) gtk_widget_set_sensitive(sim_multithread_radio, (!is_gpu && mt_ok) ? TRUE : FALSE);
      if (!is_gpu && sim_seq_radio && GTK_TOGGLE_BUTTON(sim_seq_radio)->active && !seq_ok && mt_ok)
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_multithread_radio), TRUE);
      if (!is_gpu && sim_multithread_radio && GTK_TOGGLE_BUTTON(sim_multithread_radio)->active && !mt_ok && seq_ok)
         gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_seq_radio), TRUE);
   }
   is_server = sim_server_radio && GTK_TOGGLE_BUTTON(sim_server_radio)->active;
   is_parallel = sim_parallel_radio && GTK_TOGGLE_BUTTON(sim_parallel_radio)->active;
   if (!is_server && sim_serial_radio) gtk_widget_set_sensitive(sim_serial_radio, TRUE);
   if (sim_log_check) gtk_widget_set_sensitive(sim_log_check, (!is_server && is_parallel) ? TRUE : FALSE);
   if (sim_log_check && (is_server || !is_parallel)) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_log_check), FALSE);
}

static void cmd_sim_radio_changed(GtkWidget *w,gpointer data)
{
   update_simulation_sensitivity();
}

static gint simulate_dialog_delete_event(GtkWidget *w,GdkEvent *ev,gpointer data)
{
   gtk_widget_hide(w);
   return TRUE;
}

static void simulate_dialog_response(GtkDialog *dialog,gint response,gpointer data)
{
   gtk_widget_hide(GTK_WIDGET(dialog));
}

static GtkWidget *make_solver_matrix(void)
{
   GtkWidget *table,*w;
   const char *rows[3]={"NEC2 Solvers:","NEC4 Solvers:","NEC5 Solvers:"};
   int i,j;

   table=gtk_table_new(5,4,FALSE);
   gtk_table_set_row_spacings(GTK_TABLE(table),10);
   gtk_table_set_col_spacings(GTK_TABLE(table),6);

   w=gtk_label_new(""); gtk_table_attach(GTK_TABLE(table),w,0,1,0,1,GTK_FILL,GTK_FILL,0,0);
   w=gtk_label_new("Sequential"); gtk_widget_set_size_request(w,135,-1); gtk_table_attach(GTK_TABLE(table),w,1,2,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   w=gtk_label_new("Multithread"); gtk_widget_set_size_request(w,135,-1); gtk_table_attach(GTK_TABLE(table),w,2,3,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   w=gtk_label_new("GPU"); gtk_widget_set_size_request(w,135,-1); gtk_table_attach(GTK_TABLE(table),w,3,4,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);

   for (i=0;i<3;i++) {
      w=gtk_label_new(rows[i]);
      gtk_misc_set_alignment(GTK_MISC(w),0.0,0.5);
      gtk_widget_set_size_request(w,115,-1);
      gtk_table_attach(GTK_TABLE(table),w,0,1,i+1,i+2,GTK_FILL,GTK_FILL,0,0);
      for (j=0;j<3;j++) {
         solver_entries[i][j]=gtk_entry_new();
         gtk_widget_set_size_request(solver_entries[i][j],135,-1);
         gtk_table_attach(GTK_TABLE(table),solver_entries[i][j],j+1,j+2,i+1,i+2,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
      }
   }

   w=gtk_label_new("Server:");
   gtk_misc_set_alignment(GTK_MISC(w),0.0,0.5);
   gtk_widget_set_size_request(w,115,-1);
   gtk_table_attach(GTK_TABLE(table),w,0,1,4,5,GTK_FILL,GTK_FILL,0,0);
   server_solver_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(table),server_solver_entry,1,4,4,5,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);

   return table;
}

static GtkWidget *create_simulate_dialog(void)
{
   GtkWidget *dialog,*content,*notebook,*tablab,*page,*vbox,*hbox,*frame,*w,*sw,*textview,*button_box,*table,*sep;
   GSList *group=NULL;

   dialog=gtk_dialog_new_with_buttons("Simulate", win1_widget?GTK_WINDOW(win1_widget):NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT, NULL);
   gtk_window_set_default_size(GTK_WINDOW(dialog), 480, 646);
   gtk_window_set_resizable(GTK_WINDOW(dialog), TRUE);
   g_signal_connect(G_OBJECT(dialog), "delete_event", G_CALLBACK(simulate_dialog_delete_event), NULL);
   g_signal_connect(G_OBJECT(dialog), "response", G_CALLBACK(simulate_dialog_response), NULL);

   content=GTK_DIALOG(dialog)->vbox;
   gtk_container_set_border_width(GTK_CONTAINER(content),2);
   notebook=gtk_notebook_new();
   gtk_box_pack_start(GTK_BOX(content), notebook, TRUE, TRUE, 0);

   /* Simulation tab */
   page=gtk_vbox_new(FALSE,8);
   sim_page_widget=page;
   gtk_container_set_border_width(GTK_CONTAINER(page),6);

   table=gtk_table_new(1,5,TRUE);
   gtk_box_pack_start(GTK_BOX(page), table, FALSE, FALSE, 0);

   frame=gtk_frame_new("Solvers"); gtk_table_attach(GTK_TABLE(table),frame,0,1,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,3,2);
   vbox=gtk_vbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(vbox),10); gtk_container_add(GTK_CONTAINER(frame),vbox);
   {
      sim_solver_radio[0]=gtk_radio_button_new_with_label(group,"NEC2"); group=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_solver_radio[0])); gtk_box_pack_start(GTK_BOX(vbox),sim_solver_radio[0],FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_solver_radio[0]),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_solver_radio[1]=gtk_radio_button_new_with_label(group,"NEC4"); group=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_solver_radio[1])); gtk_box_pack_start(GTK_BOX(vbox),sim_solver_radio[1],FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_solver_radio[1]),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_solver_radio[2]=gtk_radio_button_new_with_label(group,"NEC5"); group=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_solver_radio[2])); gtk_box_pack_start(GTK_BOX(vbox),sim_solver_radio[2],FALSE,FALSE,0); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_solver_radio[2]),TRUE); g_signal_connect(G_OBJECT(sim_solver_radio[2]),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_server_radio=sim_solver_radio[3]=gtk_radio_button_new_with_label(group,"Server"); group=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_server_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_server_radio,FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_server_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
   }

   sim_seqmt_frame=gtk_frame_new("Seq/MT"); gtk_table_attach(GTK_TABLE(table),sim_seqmt_frame,1,2,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,3,2);
   vbox=gtk_vbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(vbox),10); gtk_container_add(GTK_CONTAINER(sim_seqmt_frame),vbox);
   {
      GSList *g=NULL;
      sim_seq_radio=gtk_radio_button_new_with_label(g,"Sequential"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_seq_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_seq_radio,FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_seq_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_multithread_radio=gtk_radio_button_new_with_label(g,"Multithread"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_multithread_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_multithread_radio,FALSE,FALSE,0); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_multithread_radio),TRUE); g_signal_connect(G_OBJECT(sim_multithread_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
   }

   frame=gtk_frame_new("CPU/GPU"); gtk_table_attach(GTK_TABLE(table),frame,2,3,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,3,2);
   vbox=gtk_vbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(vbox),10); gtk_container_add(GTK_CONTAINER(frame),vbox);
   {
      GSList *g=NULL;
      sim_cpu_radio=gtk_radio_button_new_with_label(g,"CPU"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_cpu_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_cpu_radio,FALSE,FALSE,0); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_cpu_radio),TRUE); g_signal_connect(G_OBJECT(sim_cpu_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_gpu_radio=gtk_radio_button_new_with_label(g,"GPU"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_gpu_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_gpu_radio,FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_gpu_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
   }

   frame=gtk_frame_new("Serial/Parallel"); gtk_table_attach(GTK_TABLE(table),frame,3,4,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,3,2);
   vbox=gtk_vbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(vbox),10); gtk_container_add(GTK_CONTAINER(frame),vbox);
   {
      GSList *g=NULL;
      sim_serial_radio=gtk_radio_button_new_with_label(g,"Serial"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_serial_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_serial_radio,FALSE,FALSE,0); g_signal_connect(G_OBJECT(sim_serial_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_parallel_radio=gtk_radio_button_new_with_label(g,"Parallel"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_parallel_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_parallel_radio,FALSE,FALSE,0); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_parallel_radio),TRUE); g_signal_connect(G_OBJECT(sim_parallel_radio),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
      sim_log_check=gtk_check_button_new_with_label("log"); gtk_box_pack_start(GTK_BOX(vbox),sim_log_check,FALSE,FALSE,0);
   }

   frame=gtk_frame_new("Sim Results"); gtk_table_attach(GTK_TABLE(table),frame,4,5,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,3,2);
   vbox=gtk_vbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(vbox),10); gtk_container_add(GTK_CONTAINER(frame),vbox);
   {
      GSList *g=NULL;
      sim_out_radio=gtk_radio_button_new_with_label(g,"NEC .out file"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_out_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_out_radio,FALSE,FALSE,0); gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sim_out_radio),TRUE);
      sim_sparam_radio=gtk_radio_button_new_with_label(g,"S parameter"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_sparam_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_sparam_radio,FALSE,FALSE,0);
      sim_both_radio=gtk_radio_button_new_with_label(g,"Both"); g=gtk_radio_button_get_group(GTK_RADIO_BUTTON(sim_both_radio)); gtk_box_pack_start(GTK_BOX(vbox),sim_both_radio,FALSE,FALSE,0);
   }

   hbox=gtk_hbox_new(FALSE,8); gtk_box_pack_start(GTK_BOX(page),hbox,FALSE,FALSE,0);
   seg_rule_check=gtk_check_button_new_with_label("Wires Nr Seg rule"); gtk_box_pack_start(GTK_BOX(hbox),seg_rule_check,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(seg_rule_check),"toggled",G_CALLBACK(cmd_seg_rule_toggled),NULL);
   seg_rule_entry=gtk_entry_new(); gtk_widget_set_size_request(seg_rule_entry,80,-1); gtk_box_pack_start(GTK_BOX(hbox),seg_rule_entry,FALSE,FALSE,0);
   gtk_widget_set_sensitive(seg_rule_entry,FALSE);
   w=gtk_label_new("Seg/Wavelength"); gtk_box_pack_start(GTK_BOX(hbox),w,FALSE,FALSE,0);
   param_keep_inp_check=gtk_check_button_new_with_label("keep .inp"); gtk_box_pack_start(GTK_BOX(hbox),param_keep_inp_check,FALSE,FALSE,20);

   frame=gtk_frame_new("Simulator Logs"); gtk_box_pack_start(GTK_BOX(page),frame,TRUE,TRUE,0);
   sw=gtk_scrolled_window_new(NULL,NULL); gtk_container_set_border_width(GTK_CONTAINER(sw),10); gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC); gtk_container_add(GTK_CONTAINER(frame),sw);
   textview=gtk_text_view_new(); sim_log_textview=textview; gtk_text_view_set_editable(GTK_TEXT_VIEW(textview),FALSE); gtk_container_add(GTK_CONTAINER(sw),textview);

   frame=gtk_frame_new("Parametric Analysis"); gtk_box_pack_start(GTK_BOX(page),frame,FALSE,FALSE,0);
   hbox=gtk_hbox_new(FALSE,10); gtk_container_set_border_width(GTK_CONTAINER(hbox),10); gtk_container_add(GTK_CONTAINER(frame),hbox);
   param_combo=gtk_combo_box_new_text();
   gtk_combo_box_append_text(GTK_COMBO_BOX(param_combo),"Variable");
   gtk_combo_box_set_active(GTK_COMBO_BOX(param_combo),0);
   gtk_widget_set_size_request(param_combo,115,-1);
   gtk_box_pack_start(GTK_BOX(hbox),param_combo,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(param_combo),"changed",G_CALLBACK(cmd_param_var_changed),NULL);
   w=gtk_label_new("Start"); gtk_box_pack_start(GTK_BOX(hbox),w,FALSE,FALSE,0);
   param_start_entry=gtk_entry_new(); gtk_widget_set_size_request(param_start_entry,70,-1); gtk_box_pack_start(GTK_BOX(hbox),param_start_entry,FALSE,FALSE,0);
   w=gtk_label_new("Stop"); gtk_box_pack_start(GTK_BOX(hbox),w,FALSE,FALSE,0);
   param_stop_entry=gtk_entry_new(); gtk_widget_set_size_request(param_stop_entry,70,-1); gtk_box_pack_start(GTK_BOX(hbox),param_stop_entry,FALSE,FALSE,0);
   w=gtk_label_new("Step"); gtk_box_pack_start(GTK_BOX(hbox),w,FALSE,FALSE,0);
   param_step_entry=gtk_entry_new(); gtk_widget_set_size_request(param_step_entry,70,-1); gtk_box_pack_start(GTK_BOX(hbox),param_step_entry,FALSE,FALSE,0);
   param_run_button=gtk_button_new_with_label("Run Parametric");
   gtk_box_pack_end(GTK_BOX(hbox),param_run_button,FALSE,FALSE,6);
   g_signal_connect(G_OBJECT(param_run_button),"clicked",G_CALLBACK(run_parametric_clicked),NULL);
   cmd_param_var_changed(param_combo,NULL);

   sim_progress_bar=gtk_progress_bar_new();
   gtk_progress_bar_set_text(GTK_PROGRESS_BAR(sim_progress_bar),"idle");
   gtk_box_pack_start(GTK_BOX(page),sim_progress_bar,FALSE,FALSE,2);

   button_box=gtk_hbox_new(FALSE,8); gtk_box_pack_start(GTK_BOX(page),button_box,FALSE,FALSE,4);
   sim_run_button=gtk_button_new_with_label("Run Sim");
   gtk_box_pack_start(GTK_BOX(button_box),sim_run_button,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(sim_run_button),"clicked",G_CALLBACK(run_simulation_clicked),NULL);

   sim_stop_button=gtk_button_new_with_label("Stop Sim");
   gtk_box_pack_start(GTK_BOX(button_box),sim_stop_button,FALSE,FALSE,0);
   gtk_widget_set_sensitive(sim_stop_button,FALSE);
   g_signal_connect(G_OBJECT(sim_stop_button),"clicked",G_CALLBACK(stop_simulation_clicked),NULL);

   w=gtk_button_new_with_label("Open Results");
   gtk_box_pack_start(GTK_BOX(button_box),w,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(w),"clicked",G_CALLBACK(cmd_open_results),(gpointer)NULL);

   w=gtk_button_new_with_label("Close");
   gtk_box_pack_start(GTK_BOX(button_box),w,FALSE,FALSE,0);
   g_signal_connect_swapped(G_OBJECT(w),"clicked",G_CALLBACK(gtk_widget_hide),dialog);

   w=gtk_button_new_with_label("Help");
   gtk_box_pack_end(GTK_BOX(button_box),w,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(w),"clicked",G_CALLBACK(cmd_help_simulate_window),NULL);

   tablab=gtk_label_new("Simulation"); gtk_notebook_append_page(GTK_NOTEBOOK(notebook),page,tablab);

   /* Solvers tab */
   page=gtk_vbox_new(FALSE,16); gtk_container_set_border_width(GTK_CONTAINER(page),10);
   hbox=gtk_hbox_new(FALSE,8); gtk_box_pack_start(GTK_BOX(page),hbox,FALSE,FALSE,0);
   w=gtk_label_new("Solvers Directory:"); gtk_widget_set_size_request(w,140,-1); gtk_misc_set_alignment(GTK_MISC(w),0.0,0.5); gtk_box_pack_start(GTK_BOX(hbox),w,FALSE,FALSE,0);
   solver_dir_entry=gtk_entry_new(); gtk_box_pack_start(GTK_BOX(hbox),solver_dir_entry,TRUE,TRUE,0);

   gtk_box_pack_start(GTK_BOX(page),make_solver_matrix(),FALSE,FALSE,0);
   internal_nec2_check=gtk_check_button_new_with_label("Use internal NEC2 solver");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(internal_nec2_check), TRUE);
   gtk_box_pack_start(GTK_BOX(page),internal_nec2_check,FALSE,FALSE,0);
   g_signal_connect(G_OBJECT(internal_nec2_check),"toggled",G_CALLBACK(cmd_sim_radio_changed),NULL);
   {
      GtkWidget *thbox,*lab;
      char dbuf[32];
      thbox=gtk_hbox_new(FALSE,8);
      gtk_box_pack_start(GTK_BOX(page),thbox,FALSE,FALSE,0);
      lab=gtk_label_new("Internal NEC2 MT threads:");
      gtk_misc_set_alignment(GTK_MISC(lab),0.0,0.5);
      gtk_box_pack_start(GTK_BOX(thbox),lab,FALSE,FALSE,0);
      internal_nec2_threads_entry=gtk_entry_new();
      gtk_widget_set_size_request(internal_nec2_threads_entry,70,-1);
      snprintf(dbuf,sizeof(dbuf),"%d",1);
      gtk_entry_set_text(GTK_ENTRY(internal_nec2_threads_entry),dbuf);
      gtk_box_pack_start(GTK_BOX(thbox),internal_nec2_threads_entry,FALSE,FALSE,0);
      lab=gtk_label_new("threads for internal NEC2 Multithread mode");
      gtk_misc_set_alignment(GTK_MISC(lab),0.0,0.5);
      gtk_box_pack_start(GTK_BOX(thbox),lab,FALSE,FALSE,0);
   }
   {
      GtkWidget *notice;
      notice=gtk_label_new("Notice: enable 'Use internal NEC2 solver' for the embedded NEC2 engine. If GEFANS is built with LAPACK/OpenBLAS, the Multithread option uses the internal OpenBLAS/LAPACK path; otherwise it uses the built-in serial NEC2C matrix solver. External solvers that require shared libraries (.so/.dll) may use a subfolder named 'lib' inside the Solvers Directory.");
      gtk_label_set_line_wrap(GTK_LABEL(notice), TRUE);
      gtk_misc_set_alignment(GTK_MISC(notice), 0.0, 0.5);
      gtk_box_pack_start(GTK_BOX(page),notice,FALSE,FALSE,4);
   }
   sep=gtk_label_new(""); gtk_box_pack_start(GTK_BOX(page),sep,TRUE,TRUE,0);
   button_box=gtk_hbox_new(FALSE,8); gtk_box_pack_start(GTK_BOX(page),button_box,FALSE,FALSE,4);
   w=gtk_button_new_with_label("Save solvers init file"); gtk_box_pack_start(GTK_BOX(button_box),w,FALSE,FALSE,0); g_signal_connect(G_OBJECT(w),"clicked",G_CALLBACK(save_solvers_init_file),NULL);
   w=gtk_button_new_with_label("Close"); gtk_box_pack_start(GTK_BOX(button_box),w,FALSE,FALSE,0); g_signal_connect_swapped(G_OBJECT(w),"clicked",G_CALLBACK(gtk_widget_hide),dialog);
   w=gtk_button_new_with_label("Help"); gtk_box_pack_end(GTK_BOX(button_box),w,FALSE,FALSE,0); g_signal_connect(G_OBJECT(w),"clicked",G_CALLBACK(cmd_help_solvers_window),NULL);
   tablab=gtk_label_new("Solvers"); gtk_notebook_append_page(GTK_NOTEBOOK(notebook),page,tablab);

   update_simulation_sensitivity();
   return dialog;
}

static void cmd_open_simulate(GtkWidget *w,gpointer *dummy)
{
   char title[256];
   (void)w; (void)dummy;

   if (!inputfilename || !*inputfilename) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget ? GTK_WINDOW(win1_widget) : NULL,
         GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR, GTK_BUTTONS_OK,
         "No NEC input file is currently loaded. Open a .nec design before using Simulation -> Simulate.");
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
      return;
   }

   if (!simulate_dialog_widget) simulate_dialog_widget=create_simulate_dialog();
   if (design_title_name() && *design_title_name()) snprintf(title,sizeof(title),"GEFANS %s - Simulate - %s",VERSION,design_title_name());
   else snprintf(title,sizeof(title),"GEFANS %s - Simulate",VERSION);
   gtk_window_set_title(GTK_WINDOW(simulate_dialog_widget),title);
   load_solvers_init_file(1);
   refresh_parametric_variables();
   select_first_available_solver_radio();
   update_simulation_sensitivity();
   gtk_widget_show_all(simulate_dialog_widget);
   gtk_widget_realize(simulate_dialog_widget);
   set_gefans_window_icon(simulate_dialog_widget);
   update_simulation_sensitivity();
   gtk_window_present(GTK_WINDOW(simulate_dialog_widget));
}

void cmd_toggle_darkbg(GtkWidget *w, gpointer *dummy)
{
   darkbg = GTK_TOGGLE_BUTTON(w)->active;
   apply_bgmode_colors();
   redraw=1;
   redraw2=1;
   redraw3=1;
   gtk_widget_grab_focus(gdraw1);
}

static void apply_menu_bg_from_button(GtkWidget *menu,GtkWidget *button);

GtkWidget *make_option_menu(char **list,void (*f)(char **),int v)
{
   GtkWidget *menu, *button;
   GtkWidget *w;
   char **p;

   int n=0;

   menu=gtk_menu_new();
   p=list;
   while (*p) {
      w=gtk_menu_item_new_with_label(*p); 
      gtk_menu_append(GTK_MENU(menu), w); 
      gtk_widget_show(w);
      gtk_signal_connect_object(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(f), (gpointer)(p));
      p++;
      n++;
   }
   if (v<0 || v>=n) v=0;
   gtk_menu_set_active(GTK_MENU(menu),v);

   button=gtk_option_menu_new();
   gtk_option_menu_set_menu(GTK_OPTION_MENU(button),menu);
   apply_menu_bg_from_button(menu,button);

   return button;
}

GtkWidget *make_gp_option_menu(int v)
{
   return make_option_menu(GP3DNames,cmd_setgp,v);
}

static void popup_menu_position(GtkMenu *menu,gint *x,gint *y,gboolean *push_in,gpointer user_data)
{
   GtkWidget *button=(GtkWidget *)user_data;
   GtkWidget *parent;
   gint wx=0, wy=0;
   (void)menu;

   if (button!=NULL) {
      parent=gtk_widget_get_parent(button);
      if (parent && parent->window)
         gdk_window_get_origin(parent->window,&wx,&wy);
      else if (button->window)
         gdk_window_get_origin(button->window,&wx,&wy);
      wx += button->allocation.x;
      wy += button->allocation.y + button->allocation.height;
   }
   *x=wx;
   *y=wy;
   *push_in=TRUE;
}


static void apply_menu_bg_recursive(GtkWidget *menu, GdkColor *c)
{
   GList *children,*it;

   if (!menu || !GTK_IS_CONTAINER(menu) || !c) return;

   gtk_widget_modify_bg(menu, GTK_STATE_NORMAL, c);
   gtk_widget_modify_bg(menu, GTK_STATE_PRELIGHT, c);
   gtk_widget_modify_bg(menu, GTK_STATE_ACTIVE, c);
   gtk_widget_modify_bg(menu, GTK_STATE_INSENSITIVE, c);

   children = gtk_container_get_children(GTK_CONTAINER(menu));
   for (it=children; it!=NULL; it=it->next) {
      GtkWidget *child = GTK_WIDGET(it->data);
      GtkWidget *submenu = NULL;

      gtk_widget_modify_bg(child, GTK_STATE_NORMAL, c);
      gtk_widget_modify_bg(child, GTK_STATE_PRELIGHT, c);
      gtk_widget_modify_bg(child, GTK_STATE_ACTIVE, c);
      gtk_widget_modify_bg(child, GTK_STATE_INSENSITIVE, c);

      if (GTK_IS_MENU_ITEM(child))
         submenu = gtk_menu_item_get_submenu(GTK_MENU_ITEM(child));
      if (submenu) apply_menu_bg_recursive(submenu, c);
   }
   g_list_free(children);
}

static void apply_menu_bg_from_button(GtkWidget *menu,GtkWidget *button)
{
   GdkColor c;

   if (!menu || !button || !button->style) return;
   c = button->style->bg[GTK_STATE_NORMAL];
   apply_menu_bg_recursive(menu, &c);
}

static GtkWidget *sparam_trace_menu_widget=NULL;
static GtkWidget *sparam_trace_button_widget=NULL;
static void rebuild_sparam_trace_menu(GtkWidget *button);

static void popup_menu_button_clicked(GtkWidget *button,gpointer user_data)
{
   GtkWidget *menu=(GtkWidget *)user_data;
   if (button==vi_source_button) {
      rebuild_vi_source_menu();
      menu=vi_source_menu;
   }
   if (button==sparam_trace_button_widget) {
      rebuild_sparam_trace_menu(button);
      menu=sparam_trace_menu_widget;
   }
   if (!menu) return;
   apply_menu_bg_from_button(menu,button);
   gtk_menu_popup(GTK_MENU(menu),NULL,NULL,popup_menu_position,button,0,gtk_get_current_event_time());
}

GtkWidget *make_named_menu_button(const char *button_label,char **list,void (*f)(char **))
{
   GtkWidget *button,*menu,*w,*box,*label,*arrow;
   char **p;

   button=gtk_button_new();
   GTK_WIDGET_SET_FLAGS(button, GTK_CAN_FOCUS);
   box=gtk_hbox_new(FALSE,2);
   label=gtk_label_new(button_label);
   arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
   gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
   gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
   gtk_widget_show(label);
   gtk_widget_show(arrow);
   gtk_widget_show(box);
   gtk_container_add(GTK_CONTAINER(button), box);

   menu=gtk_menu_new();
   gtk_menu_attach_to_widget(GTK_MENU(menu), button, NULL);
   p=list;
   while (*p) {
      w=gtk_menu_item_new_with_label(*p);
      gtk_menu_append(GTK_MENU(menu),w);
      gtk_widget_show(w);
      if (strcmp(button_label,"View")==0) {
         int idx=(int)(p-list);
         if (idx>=2 && idx<=6) view_extended_items[idx-2]=w;
      }
      gtk_signal_connect_object(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(f), (gpointer)(p));
      p++;
   }
   apply_menu_bg_from_button(menu,button);
   gtk_signal_connect(GTK_OBJECT(button), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), menu);
   return button;
}

void cmd_quit(GtkWidget *w,gpointer *dummy)
{
   redraw=redraw2=redraw3=0;
   quit=1;
}

void toggle1helper(GtkWidget *w, gpointer *f)
{
   *(int*)f = GTK_TOGGLE_BUTTON(w)->active;
   redraw=1;
   gtk_widget_grab_focus(gdraw1);
}

void toggle2helper(GtkWidget *w, gpointer *f)
{
   *(int*)f = GTK_TOGGLE_BUTTON(w)->active;
   redraw2=1;
   refresh_nf1d_controls();
   gtk_widget_grab_focus(gdraw2);
}

static void cmd_sparam_trace_toggle(GtkWidget *w,gpointer data);

static void rebuild_sparam_trace_menu(GtkWidget *button)
{
   GtkWidget *menu,*item;
   int i,j,nports;
   char label[32];

   sparam_load_for_current_design();
   nports=sparam_nports;
   if (nports<1) nports=1;
   if (nports>16) nports=16;

   menu=gtk_menu_new();
   for (i=0;i<nports;i++) for (j=0;j<nports;j++) {
      snprintf(label,sizeof(label),"S%d%d",i+1,j+1);
      item=gtk_check_menu_item_new_with_label(label);
      gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(item),sparam_trace_enabled[i][j]);
      gtk_menu_append(GTK_MENU(menu),item);
      gtk_widget_show(item);
      gtk_signal_connect(GTK_OBJECT(item),"toggled",GTK_SIGNAL_FUNC(cmd_sparam_trace_toggle),GINT_TO_POINTER(i*16+j));
   }

   if (button) {
      gtk_menu_attach_to_widget(GTK_MENU(menu),button,NULL);
      apply_menu_bg_from_button(menu,button);
   }
   sparam_trace_menu_widget=menu;
}

static void cmd_sparam_trace_toggle(GtkWidget *w,gpointer data)
{
   int id=GPOINTER_TO_INT(data);
   int i=id/16, j=id%16;
   if (i>=0 && i<16 && j>=0 && j<16)
      sparam_trace_enabled[i][j]=GTK_CHECK_MENU_ITEM(w)->active ? 1 : 0;
   redraw2=1;
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
}

static void cmd_sparam_inter_toggle(GtkWidget *w,gpointer data)
{
   sparam_use_inter = GTK_TOGGLE_BUTTON(w)->active ? 1 : 0;
   sparam_mark_dirty();
   redraw2=1;
   refresh_swap_controls();
   if (gdraw2) gtk_widget_grab_focus(gdraw2);
}

static GtkWidget *make_sparam_trace_menu_button(void)
{
   GtkWidget *btn;
   btn=gtk_button_new_with_label("Sij Sel");
   sparam_trace_button_widget=btn;
   rebuild_sparam_trace_menu(btn);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(popup_menu_button_clicked),NULL);
   return btn;
}



static char *path_dir_dup(const char *path)
{
   char *p,*s1,*s2,*sep;
   if (!path || !*path) { p=mymalloc(2); strcpy(p,"."); return p; }
   p=mymalloc(strlen(path)+1);
   strcpy(p,path);
   s1=strrchr(p,'/');
   s2=strrchr(p,'\\');
   sep = (s1 && s2) ? ((s1>s2)?s1:s2) : (s1?s1:s2);
   if (sep) {
      if (sep==p) sep[1]=0;
      else *sep=0;
   } else strcpy(p,".");
   return p;
}

static void gefans_message(GtkWindow *parent,GtkMessageType type,const char *title,const char *msg)
{
   GtkWidget *dlg;
   dlg=gtk_message_dialog_new(parent,GTK_DIALOG_MODAL,type,GTK_BUTTONS_OK,"%s",msg ? msg : "");
   if (title) gtk_window_set_title(GTK_WINDOW(dlg),title);
   gtk_dialog_run(GTK_DIALOG(dlg));
   gtk_widget_destroy(dlg);
}

static const char *gefans_manual_text =
"GEFANS Integrated Manual\n"
"========================\n"
"\n"
"GEFANS is a NEC2/NEC4/NEC5 geometry, current, radiation-pattern and result\n"
"viewer with integrated simulation helpers. It started from xnecview, but adds\n"
"NEC5 surface and NL mesh support, S-parameter extraction, solver management,\n"
"parametric result plotting, Windows packaging helpers and a richer editor.\n"
"\n"
"This manual is written for a user who has never used GEFANS before. The Help\n"
"button in each GEFANS window opens a context manual for that window. The main\n"
"Help menu also opens external NEC2, NEC4 and NEC5 PDF manuals when those files\n"
"are placed next to gefans.exe.\n"
"\n"
"1. Project folder and files\n"
"---------------------------\n"
"Keep every antenna project in its own folder. Put the .nec input deck there,\n"
"and for NEC5 NL designs also put the referenced .NL/.nl mesh files in the same\n"
"folder. GEFANS automatically searches for result files with the same base name:\n"
"  base.nec\n"
"  base.out\n"
"  base.sNp\n"
"  base_inter.sNp\n"
"  base$var=value.out  for parametric sweeps\n"
"\n"
"Generated temporary folders such as temp/ and sim_results/ are working folders.\n"
"They may be deleted between runs. Before a new simulation GEFANS cleans old\n"
"generated results for the current design to avoid stale plots.\n"
"\n"
"2. Opening and viewing a model\n"
"------------------------------\n"
"Use File -> Open to open a .nec file. GEFANS loads the structure and any result\n"
"files that match the design base name. Use File -> Reload to reload the current\n"
"deck and results from disk. File -> New design creates a minimal blank NEC deck.\n"
"\n"
"The main structure window displays wires, patches and NEC5 NL meshes. Drag with\n"
"the mouse to rotate; use the wheel to zoom; use the X/Y/Z buttons for standard\n"
"views. File -> Settings controls background, zoom, Sim Results font size and\n"
"Windows large-model fast preview.\n"
"\n"
"3. Structure View menu\n"
"----------------------\n"
"The View menu selects the structure drawing mode: wire-grid, surface mesh,\n"
"patch/edge view, wire tag numbers, mesh element numbers and mesh edge numbers.\n"
"For large NEC5 NL models on Windows, full GDK/GTK2 drawing can be slow. The\n"
"Windows Large Model Fast Rotate setting shows a decimated patch preview during\n"
"rotate/zoom and redraws the full model when the mouse interaction stops.\n"
"Threshold 0 disables this feature.\n"
"\n"
"4. NEC5 geometry support\n"
"-----------------------\n"
"GEFANS understands many NEC5 geometry extensions used in practical antenna and\n"
"EM models: NL mesh files, QP patches, CY/ST/RP surfaces, GR/GX/GM transforms,\n"
"surface-edge EX sources and mesh edge numbering. Wire EX sources are shown as\n"
"red cones; NEC5 start/end source semantics are respected where available. NEC4/NEC5 current-source EX cards such as EX 4 and EX 6 are also shown with source markers. LD\n"
"loads are shown as green square markers.\n"
"\n"
"5. NEC editor\n"
"-------------\n"
"Edit -> Edit NEC file opens the integrated text editor. Save writes the deck.\n"
"Save and Reload View saves and reloads the model in GEFANS. The card builder at\n"
"the top can insert NEC cards. Each card row has its own Help button explaining\n"
"the card fields. The editor is intentionally text-based so that no NEC syntax is\n"
"hidden from the user.\n"
"\n"
"6. Import helpers\n"
"-----------------\n"
"File -> Import can create NEC-compatible geometry from external mesh data.\n"
"Imported geometry is only geometry: it does not automatically define ports,\n"
"loads, frequency cards, ground, excitation conventions or solver validity.\n"
"Always inspect generated decks before running large simulations.\n"
"\n"
"STL import:\n"
"  STL is a triangle-surface format. Use it for metallic surface geometry, then\n"
"  add/check NEC control cards such as FR, EX, GN, LD and RP manually. Check units\n"
"  and scale carefully because STL files do not carry reliable EM metadata.\n"
"\n"
"Gmsh MSH import:\n"
"  MSH import is intended for meshes created in Gmsh. For NEC5, a common workflow\n"
"  is Gmsh -> MSH -> NEC5 NL mesh. Keep the generated .NL/.nl file beside the\n"
"  .nec deck because the NEC5 NL card references that external file.\n"
"  Practical NEC5 quad-mesh note: NEC5 NL rectangular/quad patches can be much\n"
"  faster than triangular meshes because they use roughly half as many elements,\n"
"  and they have been useful here for port impedances and reflective surfaces.\n"
"  They are not a universal replacement for triangles: in our tests NEC5 quad NL\n"
"  meshes did not give reliable current distribution on quad patches. For results\n"
"  where surface current distribution matters, export/use a triangular Gmsh mesh.\n"
"  Use quad .msh import only when you understand this limitation and the geometry\n"
"  is suitable for NEC5 rectangular/quad patches.\n"
"\n"
"Wire-grid conversion:\n"
"  Wire-grid import/conversion creates an approximate wire representation from\n"
"  surface data. This is useful for quick checks or NEC2/NEC4 style wire solvers,\n"
"  but you must verify segment count, radius and source/load positions.\n"
"\n"
"Patches and NEC5 NL cards:\n"
"  GEFANS visualizes NEC5 surface patches and NL triangle/quad meshes, including\n"
"  element numbers, edge numbers and surface-edge sources. Use the View menu to\n"
"  inspect orientation and numbering before trusting a simulation.\n"
"\n"
"7. Tools: mesh/segment and geometry checks\n"
"-------------------------------------------\n"
"Tools -> Check Mesh/Segment Freq Limit estimates practical usable frequency\n"
"limits from the maximum and mean wire segment lengths and surface edge lengths.\n"
"It reports fmax/fmean values for lambda/10, lambda/15 and lambda/20. Use the\n"
"maximum-length fmax values as the limiting estimates; the mean-length fmean\n"
"values are only descriptive.\n"
"\n"
"Tools -> Geometry Quality Check reports suspicious NEC geometry and segmentation\n"
"conditions. It uses only the input .nec FR card for frequency-dependent checks,\n"
"because loaded .out files may belong to a previous simulation and can change\n"
"after rerunning the current deck. Exact coincident wire endpoints are treated as\n"
"normal NEC wire junctions and are not reported. Free wire endpoints are not\n"
"automatically warnings because they are normal in dipoles, Yagis, monopoles and\n"
"many other antennas.\n"
"\n"
"The geometry report is organized by severity and by modelling category: critical\n"
"geometry errors, wire geometry/connectivity, wire segmentation quality, junction\n"
"quality, surface patch quality, wire-surface/surface-topology checks and\n"
"frequency consistency. Detailed messages are capped per category, followed by a\n"
"summary when more cases exist.\n"
"\n"
"Frequency-dependent NEC-style thresholds include: segment length L > lambda/10\n"
"as WARNING, L > lambda/5 or L < lambda/1000 as ERROR; wire radius R > lambda/100\n"
"as WARNING and R > lambda/30 as ERROR; segment length/radius L/R < 8 as WARNING\n"
"and L/R < 2 as ERROR; junction Lbig/Lsmall > 5 as WARNING; junction radius ratio\n"
"Rbig/Rsmall > 5 as WARNING and > 10 as ERROR; junction L/R < 6 as WARNING and\n"
"< 2 as ERROR; and surface patch area A > lambda^2/25 as ERROR.\n"
"\n"
"The report also checks near-miss wire endpoints, duplicate/overlaid wires,\n"
"collinear overlapping wires, unequal segmentation on nearby parallel wires,\n"
"zero-area patches, surface aspect ratio, non-planar quads, conservative\n"
"wire-wire intersections, wire-surface intersections, coplanar patch overlaps or\n"
"crossings, wire and surface T-junctions, non-manifold patch edges, EX/LD\n"
"references and input-FR maximum frequency versus the estimated lambda/10 limit.\n"
"\n"
"Important solver note: several classic NEC2/NEC4 thin-wire checks are based on\n"
"EFIE thin-wire modelling assumptions and should be interpreted as conservative\n"
"guidance for NEC5. NEC5 uses MPIE/exact-kernel formulations that can relax some\n"
"classic segment-radius and short/thick-wire limitations. GEFANS still reports\n"
"these conditions because they remain useful modelling diagnostics, especially\n"
"when comparing NEC2, NEC4 and NEC5 runs.\n"
"\n"
"Use Geometry Quality Check as a diagnostic aid. ERROR entries usually indicate\n"
"geometry or reference problems that should be fixed before trusting results.\n"
"WARNING entries mark areas that deserve inspection; they do not always mean the\n"
"model is invalid for a particular solver or modelling strategy.\n"
"\n"
"8. Radiation Pattern window\n"
"---------------------------\n"
"The Radiation Pattern window is opened from Simulation -> Radiation Pattern. The\n"
"3D Plots menu selects Far Field or Near Field when the corresponding NEC\n"
"output exists. The 2D Polar menu shows Gain vs Theta and Gain vs Phi cuts. The\n"
"gain scale, polarization and result-set selector choose how loaded .out data are\n"
"displayed. The Vgain floor slider controls the color floor of the gain display.\n"
"Far Field, 2D Polar and Near Field use one click marker in the RP/NF window: left click sets the marker on the nearest displayed sample and right click clears it.\n"
"\n"
"9. Sim Results window\n"
"---------------------\n"
"Simulation -> Sim Results opens the plotting window. It has two tabs:\n"
"  NEC .out     Smith chart plus two X-Y plots from the NEC output\n"
"  S parameter  Smith chart plus magnitude and phase plots from Touchstone files\n"
"\n"
"The NEC .out tab can plot SWR, impedance, gain/directivity and other quantities\n"
"selected from the menus. Markers show frequency or, in Swap Var mode, the sweep\n"
"variable value. When spherical 1-D near-field data exists, NF-1D plots |E| or |H| versus theta or phi and offers a Log Y-scale toggle plus a left-click/right-click sample marker. The S-parameter tab has a dynamic Sij menu, S Inter overlay for\n"
"interpolated data and Z0 renormalization.\n"
"\n"
"10. Simulation and solver setup\n"
"------------------------------\n"
"Simulation -> Simulate opens a dialog with Simulation and Solvers tabs. The\n"
"Solvers tab defines solver executable names/paths. The Simulation tab selects\n"
"Sequential/Multithread/GPU, CPU/GPU, Serial/Parallel and output mode: NEC .out,\n"
"S parameter or Both.\n"
"\n"
"CRITICAL SOLVER RULE\n"
"--------------------\n"
"Every solver configured in GEFANS must run exactly like this:\n"
"\n"
"  <nec_solver> <input file> <output file>\n"
"\n"
"No -i, -o, input prompts, output prompts, working-directory assumptions or other\n"
"argument conventions are supported by GEFANS. If a solver does not accept this\n"
"form, it must be wrapped or modified before it can be used.\n"
"\n"
"NEC4 and NEC5 command-line solvers usually already support this form. Many NEC2\n"
"programs do not. Existing NEC2 codes such as nec2c, nec2++, aegnec2 or OpenNEC\n"
"may need source changes or a wrapper so that they accept:\n"
"\n"
"  solver.exe design.nec design.out\n"
"\n"
"without -i/-o options. Nothing else will work reliably in the integrated GEFANS\n"
"simulation system.\n"
"\n"
"Solver library folder\n"
"---------------------\n"
"If solvers need additional DLLs/shared libraries, create a folder named lib\n"
"inside the configured Solvers Directory and place those libraries there. GEFANS\n"
"adds the solver directory and its lib subfolder to the runtime search path when\n"
"launching simulations. Keep solver-specific libraries there instead of mixing\n"
"them with random system folders.\n"
"\n"
"11. Simulation modes\n"
"--------------------\n"
"Serial NEC .out runs the selected solver once:\n"
"  solver input.nec output.out\n"
"\n"
"Parallel mode splits an FR frequency sweep into single-frequency jobs, runs them\n"
"in parallel and merges the frequency sections into one final .out file. On\n"
"Windows the parallel helper is embedded in gefans.exe. No PowerShell script is\n"
"needed for the integrated parallel mode.\n"
"\n"
"S-parameter mode uses the embedded NEC_SnP extraction helper. It runs the NEC\n"
"solver as many times as needed for the ports/sources, computes admittance and S\n"
"parameters and writes Touchstone files. Both mode first runs the normal .out\n"
"simulation and then performs S-parameter extraction.\n"
"\n"
"Stop Sim terminates the running simulation. Partial generated results produced\n"
"before Stop should be considered invalid.\n"
"\n"
"12. Settings\n"
"------------\n"
"File -> Settings contains background color, extended menu visibility, front peel\n"
"zoom, wheel zoom speed, Sim Results font size and Windows Large Model Fast\n"
"Rotate threshold. Use the Help button in the Settings dialog for details.\n"
"\n"
"13. External NEC manuals\n"
"------------------------\n"
"Place NEC2/NEC4/NEC5 PDF manuals in the same folder as gefans.exe. Accepted file\n"
"names include NEC2_Manual.pdf, NEC4_Manual.pdf and NEC5_Manual.pdf. The Help\n"
"menu opens them with the system PDF viewer.\n"
"\n"
"13. Recommended first setup\n"
"---------------------------\n"
"1. Create a project folder.\n"
"2. Put the design .nec and any .NL files there.\n"
"3. Put NEC solver executables in a solvers folder or configure their full paths.\n"
"4. If solver DLLs are needed, put them in solvers/lib.\n"
"5. Verify each solver from a command prompt using: solver input.nec output.out.\n"
"6. Open the .nec in GEFANS.\n"
"7. Use Simulation -> Simulate -> Solvers to save solvers.init.\n"
"8. Run a small Serial NEC .out simulation first.\n"
"9. Then try Parallel, S parameter or Both.\n"
"\n"
"If this setup test fails, fix the solver command-line behavior before debugging\n"
"GEFANS itself.\n";

static const char *help_main_window_text =
"Main Structure Window Help\n"
"==========================\n"
"\n"
"Contents\n"
"--------\n"
"1. File\n"
"   1.1 Open\n"
"   1.2 Reload\n"
"   1.3 New Design\n"
"   1.4 Import\n"
"       1.4.1 STL to NEC5\n"
"       1.4.2 MSH to NEC5\n"
"       1.4.3 MSH/STL to WireGrid\n"
"   1.5 Export\n"
"       1.5.1 PostScript\n"
"       1.5.2 PNG\n"
"   1.6 Settings\n"
"   1.7 Exit\n"
"2. View\n"
"   2.1 Wire Grid\n"
"   2.2 Surface Mesh\n"
"   2.3 Show Mesh/Wire info\n"
"3. Edit\n"
"   3.1 Edit NEC file\n"
"4. Simulation\n"
"   4.1 Simulate\n"
"   4.2 Currents\n"
"       4.2.1 Print Currents\n"
"       4.2.2 Animate Currents\n"
"   4.3 Radiation Patterns\n"
"   4.4 Sim Results\n"
"5. Tools\n"
"   5.1 Check Mesh/Segment Freq Limit\n"
"   5.2 Geometry Quality Check\n"
"6. Shortcuts\n"
"\n"
"\n"
"1. File\n"
"=======\n"
"\n"
"The File menu contains the main file-management commands for opening, reloading, creating, importing, exporting, configuring and closing a GEFANS session.\n"
"\n"
"1.1 Open\n"
"--------\n"
"\n"
"Open loads a NEC input file into the Structure window.\n"
"\n"
"When a NEC input file is opened, GEFANS displays the antenna geometry and tries to load the corresponding simulation results automatically. The expected result file uses the same prefix as the input file. For example:\n"
"\n"
"  antenna.nec  ->  antenna.out\n"
"\n"
"If parametric sweep results exist, GEFANS also looks for files using the naming convention:\n"
"\n"
"  antenna$variable=value.out\n"
"\n"
"These files can then be used by the Sim Results window.\n"
"\n"
"Open is the normal starting point when working with an existing NEC2, NEC4 or NEC5 design.\n"
"\n"
"1.2 Reload\n"
"----------\n"
"\n"
"Reload rereads the currently open NEC input file and its associated output/result files.\n"
"\n"
"Use Reload after editing the NEC file externally, after running a new simulation, or after replacing the .out/.sNp result files. Reload keeps the current GEFANS session open, but refreshes the geometry and loaded results from disk.\n"
"\n"
"This is useful when the design is being modified in an external text editor or generated by another tool.\n"
"\n"
"1.3 New Design\n"
"--------------\n"
"\n"
"New Design starts a new NEC design from inside GEFANS.\n"
"\n"
"It is intended as a convenient starting point for creating a fresh input deck without first opening an existing file. The design can then be edited, saved and simulated using the normal GEFANS workflow.\n"
"\n"
"1.4 Import\n"
"==========\n"
"\n"
"The Import submenu contains tools for converting external geometry formats into NEC-compatible input files.\n"
"\n"
"1.4.1 STL to NEC5\n"
"-----------------\n"
"\n"
"STL to NEC5 converts an STL surface model into a NEC5-compatible surface/mesh representation.\n"
"\n"
"This is useful when the antenna or scattering body is first designed in a CAD program and exported as STL. The generated NEC5 file can then be opened, inspected and simulated with a NEC5 solver.\n"
"\n"
"The quality of the imported model depends strongly on the STL mesh quality. Very small triangles, duplicate faces, non-manifold surfaces or inconsistent units may require cleanup in the CAD/mesh tool before import.\n"
"\n"
"Options:\n"
"  Units (-s): scale the imported STL coordinates to metres. STL files often have no reliable unit metadata, so choose this carefully.\n"
"  eps (-eps): geometric merge/tolerance value used when comparing coordinates, removing duplicate vertices and checking mesh consistency. Smaller values are stricter; larger values merge points that are close together.\n"
"  -no_orient: skip automatic triangle normal/orientation correction. Use only when you want to preserve the mesh orientation exactly as stored in the STL.\n"
"  -no_checks: skip converter mesh consistency checks. This can be useful for quick testing, but may hide duplicate, open, non-manifold or otherwise problematic mesh data.\n"
"  -stats: print mesh/conversion statistics in the log, such as triangle/vertex counts and diagnostic information.\n"
"\n"
"1.4.2 MSH to NEC5\n"
"-----------------\n"
"\n"
"MSH to NEC5 converts a Gmsh .msh file into a NEC5-compatible input file.\n"
"\n"
"This option is useful for OpenCASCADE/Gmsh workflows, where the geometry is meshed externally and then imported into GEFANS. Compared with STL, a MSH file may preserve more structured mesh information depending on how it was generated.\n"
"\n"
"Check the units, mesh density and element quality before simulation.\n"
"\n"
"Important NEC5 NL quad-mesh note:\n"
"  Gmsh quad elements are imported as NEC5 NL quad/rectangular patches except near\n"
"  imported wire junctions, where affected quads are split into triangles for NEC5\n"
"  wire-to-surface compatibility. Quad meshes run faster than equivalent triangle\n"
"  meshes because they require about half the elements, and they can be useful for\n"
"  port impedance checks and reflective surfaces. However, NEC5 quad NL patches are\n"
"  not a 100% safe solution for every result type. In particular, current\n"
"  distribution on quad patches was not reliable in our tests. For trustworthy\n"
"  surface-current results, export a triangular .msh from Gmsh and import that.\n"
"\n"
"Options:\n"
"  Units (-s): scale the imported MSH coordinates to metres. Use this to match the unit system used when exporting the Gmsh mesh.\n"
"  eps (-eps): geometric merge/tolerance value used when comparing coordinates, removing duplicate vertices and checking mesh consistency. Smaller values are stricter; larger values merge points that are close together.\n"
"  -no_orient: skip automatic triangle/element normal orientation correction. Use only if the MSH element orientation is already known to be correct and should be preserved.\n"
"  -no_checks: skip converter mesh consistency checks. This is faster, but it can allow bad mesh data to pass through unnoticed.\n"
"  -stats: print mesh/conversion statistics in the log for inspection and debugging.\n"
"\n"
"1.4.3 MSH/STL to WireGrid\n"
"-------------------------\n"
"\n"
"MSH/STL to WireGrid converts a surface mesh into an approximate wire-grid NEC model.\n"
"\n"
"This is useful when a geometry exists as a mesh but the target solver or modelling approach is wire-based. The resulting wire-grid model should be inspected carefully, because a wire-grid approximation is not physically identical to the original surface mesh.\n"
"\n"
"After conversion, use the Structure view and mesh/wire information tools to verify that the geometry is reasonable before simulation.\n"
"\n"
"Options:\n"
"  Distance tol [units]: distance tolerance used when connecting/merging nearby mesh vertices or edges into wire-grid nodes. A value of 0 uses the converter default/automatic behaviour. Increase only when tiny gaps or nearly coincident points prevent correct wire-grid connectivity.\n"
"  Manual wire r [0=auto]: manual NEC wire radius for the generated wire-grid. A value of 0 lets the converter choose an automatic radius from the mesh/frequency context. Use a positive value when you need explicit control of the equivalent wire radius.\n"
"\n"
"1.5 Export\n"
"==========\n"
"\n"
"The Export submenu writes the current view to external files.\n"
"\n"
"1.5.1 PostScript\n"
"----------------\n"
"\n"
"PostScript exports the current display as a PostScript file.\n"
"\n"
"Use this option when a vector-style output is preferred for documentation, reports or further processing in tools that support PostScript.\n"
"\n"
"1.5.2 PNG\n"
"---------\n"
"\n"
"PNG exports the current display as a raster image.\n"
"\n"
"Use this option for quick screenshots, documentation, presentations or comparison images. The exported image reflects the current view, zoom, rotation and display mode.\n"
"\n"
"1.6 Settings\n"
"------------\n"
"\n"
"Settings opens the GEFANS settings dialog.\n"
"\n"
"The settings dialog contains display and interaction options such as background color, menu options, mouse-wheel zoom behavior, front peel zoom control, Sim Results font scaling and Windows large-model fast-rotate settings.\n"
"\n"
"Use Settings to adjust the application behavior globally, especially when working with large surface meshes or high-DPI Windows displays.\n"
"\n"
"1.7 Exit\n"
"--------\n"
"\n"
"Exit closes GEFANS.\n"
"\n"
"If simulations are running, stop them before exiting to avoid leaving temporary solver processes or partial output files. For normal use, Exit is the clean way to close all GEFANS windows.\n"
"\n"
"\n"
"2. View\n"
"=======\n"
"\n"
"The View menu controls how the geometry is displayed in the Structure window.\n"
"\n"
"2.1 Wire Grid\n"
"-------------\n"
"\n"
"Wire Grid displays the wire geometry of the NEC model.\n"
"\n"
"This is the most useful view for traditional NEC wire antennas made from GW cards. It allows quick inspection of wire positions, segmentation, sources, loads and overall antenna shape.\n"
"\n"
"When working with large wire models, this view is also useful for fast navigation and visual checking.\n"
"\n"
"2.2 Surface Mesh\n"
"----------------\n"
"\n"
"Surface Mesh displays the NEC5 surface/mesh geometry.\n"
"\n"
"This view is intended for NEC5 models that include surface elements, imported STL/MSH meshes, NL data or other mesh-like structures. It allows inspection of patches, mesh edges and mesh element numbering depending on the active display options.\n"
"\n"
"Use this view to verify that imported or generated meshes have the expected shape, size and orientation.\n"
"\n"
"2.3 Show Mesh/Wire info\n"
"-----------------------\n"
"\n"
"Show Mesh/Wire info opens an information tool for inspecting individual geometry elements.\n"
"\n"
"After enabling this tool, click on a wire segment or surface element in the Structure window. GEFANS displays information such as element number, tag, coordinates and related mesh/wire data.\n"
"\n"
"This is useful for debugging source placement, load placement, mesh indexing, NEC5 surface elements and imported geometry.\n"
"\n"
"\n"
"3. Edit\n"
"=======\n"
"\n"
"3.1 Edit NEC file\n"
"-----------------\n"
"\n"
"Edit NEC file opens the currently loaded NEC input file for editing.\n"
"\n"
"Use this command when you want to inspect or modify the raw NEC cards directly. After saving the changes, use Reload to reread the updated file into GEFANS.\n"
"\n"
"This workflow is useful when adjusting cards such as GW, GE, FR, EX, LD, RP, NE, NH, SY/PA definitions or NEC5 mesh/surface cards.\n"
"\n"
"\n"
"4. Simulation\n"
"=============\n"
"\n"
"The Simulation menu contains commands for running solvers and displaying simulation-related data.\n"
"\n"
"4.1 Simulate\n"
"------------\n"
"\n"
"Simulate opens the Simulation/Solvers dialog.\n"
"\n"
"From this dialog you select the solver family, solver executable, CPU/GPU mode, Serial/Parallel mode and output type. GEFANS expects solvers to follow the command-line convention:\n"
"\n"
"  solver input_file output_file\n"
"\n"
"For S-parameter runs, GEFANS uses the embedded SnP extraction workflow. For parallel runs, the embedded parallel helper can split a frequency sweep into single-frequency jobs and merge the results.\n"
"\n"
"Before running a simulation, GEFANS cleans old output and temporary files associated with the current input prefix, so stale results are not accidentally reused.\n"
"\n"
"4.2 Currents\n"
"============\n"
"\n"
"The Currents submenu controls display of current data loaded from NEC output files.\n"
"\n"
"Current display requires a valid .out file containing current information. If the output file is missing or does not contain currents, these commands may not show meaningful data.\n"
"\n"
"4.2.1 Print Currents\n"
"--------------------\n"
"\n"
"Print Currents displays current magnitudes on the structure.\n"
"\n"
"This mode is useful for inspecting current distribution along wires or on surface elements. It helps identify high-current regions, feed behavior, standing waves and possible modelling problems.\n"
"\n"
"Current color scaling and view controls can be used to inspect weak and strong current regions more clearly. Print Currents and Animate Currents use the same long, narrow colour-legend style used by the Radiation Pattern window, with several tick labels for easier reading.\n"
"\n"
"Patch selection note:\n"
"  When printing surface patch currents, clicking a patch reports the current of the\n"
"  nearest/selected element. The red patch outline is a visual pick/highlight aid and\n"
"  may require clicking close to the patch centre, especially for projected or\n"
"  perspective views. If the current value is printed but the red outline does not\n"
"  appear, use Simulation -> Currents -> Show Element Current to type the element id\n"
"  manually, or click closer to the patch centre.\n"
"\n"
"4.2.2 Animate Currents\n"
"----------------------\n"
"\n"
"Animate Currents animates the phase of the current distribution.\n"
"\n"
"This is useful for visualizing travelling waves, standing waves and phase relationships across the antenna structure. The animation is based on the complex current data available in the NEC output.\n"
"\n"
"For large models, animation may increase CPU usage because the Structure window must be redrawn repeatedly.\n"
"\n"
"4.3 Radiation Patterns\n"
"----------------------\n"
"\n"
"Radiation Patterns opens the Radiation Pattern window.\n"
"\n"
"This window displays far-field radiation patterns, 2D polar cuts and automatic Near Field plots when the corresponding NEC output data exists. The Radiation Pattern window has its own independent view controls and X/Y/Z view buttons, separate from the Structure window.\n"
"\n"
"Use this window to inspect gain, field components, polarization, pattern shape and near-field behavior. Far-field, 2D Polar and Near Field views support one click marker in the RP/NF window: left click sets the marker on the nearest displayed sample and right click clears it.\n"
"\n"
"4.4 Sim Results\n"
"---------------\n"
"\n"
"Sim Results opens the simulation results plotting window.\n"
"\n"
"This window displays frequency-dependent results such as SWR, impedance, S-parameters, Smith chart data and sweep overlays, depending on the available .out and .sNp files. When spherical 1-D near-field NE/NH data exists, the NEC .out tab also shows NF-1D controls for plotting field magnitude versus theta or phi.\n"
"\n"
"When a marker is moved in Sim Results, GEFANS can synchronize the selected frequency with available radiation pattern or near-field data. If near-field data exists only for one frequency, only that frequency can show the corresponding near-field plot. NF-1D has its own marker: left click selects the nearest sample and right click clears it.\n"
"\n"
"\n"
"5. Tools\n"
"========\n"
"\n"
"The Tools menu contains geometry-inspection and model-quality utilities. These\n"
"tools do not modify the NEC deck; they generate diagnostic reports to help you\n"
"judge whether the segmentation, surface mesh and connectivity are reasonable for\n"
"the intended simulation frequency.\n"
"\n"
"5.1 Check Mesh/Segment Freq Limit\n"
"-----------------------------------\n"
"\n"
"Check Mesh/Segment Freq Limit estimates usable simulation frequency from the\n"
"largest wire segment length and largest surface edge length. It also reports the\n"
"corresponding mean-length estimates. The displayed fmax/fmean values use the\n"
"practical lambda/10, conservative lambda/15 and fine lambda/20 rules.\n"
"\n"
"The limiting estimate is based on fmax, i.e. on the largest segment/edge, because\n"
"one over-large geometry element can limit accuracy even when the mean length is\n"
"acceptable. The report also compares the estimate with the maximum FR frequency\n"
"found in the input deck. Loaded .out frequencies may be shown in the frequency\n"
"limit tool for information, but the geometry-quality consistency check uses only\n"
"the input .nec FR card.\n"
"\n"
"These estimates are practical mesh/segmentation guidance, not a formal NEC\n"
"guarantee. Feed gaps, loads, junctions, sharp edges, close conductors and high\n"
"current regions may require finer local segmentation than the global lambda/10\n"
"rule.\n"
"\n"
"5.2 Geometry Quality Check\n"
"--------------------------\n"
"\n"
"Geometry Quality Check reports suspicious NEC geometry and segmentation\n"
"conditions using ERROR, WARNING and NOTE entries. The report starts with a\n"
"summary and an overall status, then groups diagnostics into a NEC-style hierarchy:\n"
"critical geometry errors, wire geometry/connectivity, wire segmentation quality,\n"
"junction quality, surface patch quality, wire-surface/surface-topology checks and\n"
"frequency consistency.\n"
"\n"
"Frequency-dependent checks use only the maximum frequency from the input .nec FR\n"
"card. Loaded .out frequencies are not used by Geometry Quality Check, because\n"
"they may belong to a previous simulation and can change after rerunning the\n"
"current deck.\n"
"\n"
"Normal exact wire endpoint junctions are not reported, because coincident wire\n"
"endpoints are the normal way NEC wires connect. Isolated wire endpoints are also\n"
"not automatically warnings, because free wire ends are normal in dipoles, Yagis,\n"
"monopoles and many other antennas. Near-miss endpoints, however, are reported\n"
"because they may indicate intended junctions that are not electrically connected.\n"
"\n"
"Wire segmentation thresholds: L > lambda/10 is WARNING; L > lambda/5 or L <\n"
"lambda/1000 is ERROR. Wire radius thresholds: R > lambda/100 is WARNING; R >\n"
"lambda/30 is ERROR. Segment length/radius thresholds: L/R < 8 is WARNING; L/R <\n"
"2 is ERROR. Junction thresholds include Lbig/Lsmall > 5 as WARNING,\n"
"Rbig/Rsmall > 5 as WARNING, Rbig/Rsmall > 10 as ERROR, junction L/R < 6 as\n"
"WARNING and junction L/R < 2 as ERROR. Surface patch area A > lambda^2/25 is\n"
"reported as ERROR.\n"
"\n"
"Other checks include zero-length wires, zero-area patches, near-miss wire\n"
"endpoints, duplicate/overlaid wires, collinear overlapping wires, unequal\n"
"segmentation on nearby parallel wires, surface aspect ratio, non-planar quads,\n"
"conservative wire-wire intersections, wire-surface intersections, coplanar patch\n"
"overlaps/crossings, wire and surface T-junctions, non-manifold patch edges, EX/LD\n"
"source/load references and input-FR maximum frequency versus the estimated\n"
"lambda/10 limit.\n"
"\n"
"Important solver note: several classic NEC2/NEC4 thin-wire ERROR/WARNING\n"
"conditions are based on EFIE thin-wire modelling assumptions. For NEC5, which\n"
"uses MPIE/exact-kernel formulations, some of these classic short/thick-wire and\n"
"segment-radius warnings are conservative guidance rather than hard limits. GEFANS\n"
"still reports them because they remain useful diagnostics, especially when one\n"
"model may be run with NEC2, NEC4 and NEC5.\n"
"\n"
"Very large brute-force scans may be skipped with a NOTE to avoid freezing the\n"
"GUI. Detailed messages are capped per category, followed by a summary when more\n"
"cases exist. Use Geometry Quality Check as a diagnostic aid. Some warnings may\n"
"be intentional for a particular modelling strategy, but they mark areas that\n"
"deserve inspection before trusting a large simulation.\n"
"\n"
"\n"
"6. Shortcuts\n"
"============\n"
"\n"
"Mouse controls in the Structure window:\n"
"\n"
"  Left mouse drag             Rotate the structure. Default is stable NEC5GI-style rotation; Settings can enable classic free 3D trackball rotation.\n"
"  Shift + left mouse drag     Constrained rotation around the world Y axis.\n"
"  Ctrl + left mouse drag      Constrained rotation around the world X axis.\n"
"  Right mouse drag            Pan / translate the structure.\n"
"  Shift + right mouse drag    Draw a zoom rectangle; release to zoom into the selected area.\n"
"  Middle mouse drag           Continuous zoom in/out.\n"
"  Middle mouse click          Reset orientation and fit/center the structure in the window.\n"
"  Mouse wheel                 Zoom in/out using the zoom speed from Settings.\n"
"\n"
"Toolbar/view shortcuts:\n"
"\n"
"  X / Y / Z buttons           Standard structure views. These affect only the Structure window.\n"
"\n"
"Notes:\n"
"\n"
"  The X/Y/Z buttons in the Radiation Pattern window are independent from the Structure window X/Y/Z buttons.\n"
"\n"
"  Shift + right mouse zoom is useful for dense meshes or very large structures, where wheel zoom is slower to position accurately.\n"
"\n"
"  Front Peel Zoom is disabled by default. Enable it in Settings only when you want front-side surfaces clipped during deep zoom into filled or printed-current structures.\n"
"\n"
"  On Windows, Large Model Fast Rotate can be enabled in Settings to make rotate/zoom interaction faster for very large models. Full-quality drawing is restored when the mouse action stops.\n"
;
static const char *help_radiation_window_text =
"Radiation Pattern Window Help\n"
"=============================\n"
"\n"
"This window displays far-field and near-field data from loaded NEC output. It is opened from Simulation -> Radiation Pattern.\n"
"\n"
"3D Plots:\n"
"  Far Field displays 3D gain/radiation pattern when RP data are present. Near Field displays rectangular or spherical near-field data automatically, depending on the NEC output. For 3D Far Field, left click sets one RP marker on the nearest displayed sample and right click clears it.\n"
"\n"
"2D Polar:\n"
"  Gain vs Theta and Gain vs Phi display polar cuts. Sliders choose the fixed phi/theta plane. The polar grid includes gain scale ticks for readability. 2D Polar uses the same one-marker rule as Far Field: left click sets the marker on the active cut and right click clears it. The optional 3 dB Beamwidth overlay is independent from the click marker.\n"
"\n"
"Gain scale and polarization:\n"
"  Select dB/linear-style gain scaling and polarization/component.\n"
"\n"
"Result selector:\n"
"  When multiple .out files/sweeps are loaded, choose which result set drives the RP/current/near-field display.\n"
"\n"
"Near Field controls:\n"
"  The NF row appears when 3D Plots -> Near Field is selected. GEFANS automatically selects rectangular or spherical near-field rendering from the NEC output. Rectangular 2-D grids are shown as selected coordinate slices. Spherical grids are shown as true full spheres, open angular patches, 1-D angular curves or radial lines depending on the available NE/NH sample topology. The selector after the style menu chooses the rectangular slice coordinate (X/Y/Z value) or the spherical radius shell. The row also selects E/H, component, display style, surface floor and vector scale. Surface mode is static; vector styles animate phase. The vec slider changes displayed vector length only; vector length is proportional to local field magnitude. Near Field also has one click marker: left click selects the nearest displayed sample and right click clears it.\n"
"\n"
"Mouse and shortcuts:\n"
"  Left drag              rotate RP/NF 3D view. Uses the same stable/free rotation mode selected in Settings.\n"
"  Shift + left drag      constrained RP/NF rotation around world Y.\n"
"  Ctrl + left drag       constrained RP/NF rotation around world X.\n"
"  Right drag             pan/translate RP/NF view.\n"
"  Middle drag            zoom in/out.\n"
"  X/Y/Z toolbar buttons  standard RP/NF views, independent from structure X/Y/Z.\n"
"  2D Polar sliders       select the fixed phi/theta cut.\n"
"  Left click             set one marker in Far Field, 2D Polar or Near Field.\n"
"  Right click            clear that marker.\n"
;

static const char *help_sim_results_window_text =
"Sim Results Window Help\n"
"=======================\n"
"\n"
"This window plots numerical results. It has two tabs: NEC .out and S parameter.\n"
"Both tabs use the same layout: Smith chart on top and two X-Y plots below.\n"
"\n"
"Top controls:\n"
"  reload       reread result files from disk.\n"
"  export       export the plot as PostScript or PNG when available.\n"
"  Z0 entry     reference impedance used for SWR/Smith/S-parameter display.\n"
"\n"
"NEC .out tab:\n"
"  V/I Source Sel chooses which source entry is used for impedance/SWR. Plot\n"
"  toggle buttons select gain, SWR, impedance, directivity and related curves.\n"
"  Swap Var changes the X axis from frequency to the swept parameter when\n"
"  parametric result files are present. When spherical 1-D NE/NH data is present,\n"
"  the NF-1D button appears. Use the NE-1D/NH-1D selector to plot |E| [V/m] or\n"
"  |H| [A/m] versus theta or phi. The Log button switches the NF-1D Y axis to a\n"
"  logarithmic scale while marker readout stays in physical units.\n"
"\n"
"S parameter tab:\n"
"  Sij Sel chooses which S-parameters are visible. S Inter overlays interpolated\n"
"  data when available. Z0 renormalization changes the displayed reference\n"
"  impedance without rerunning the solver.\n"
"\n"
"Markers:\n"
"  Click or move in the standard NEC .out and S-parameter plots to select a\n"
"  marker frequency/value. Marker readouts are shown outside the plot area to\n"
"  keep the graph readable. In NF-1D, left click selects the nearest near-field\n"
"  sample and right click clears the NF-1D marker.\n";

static const char *help_settings_window_text =
"Settings Window Help\n"
"====================\n"
"\n"
"Background:\n"
"  Select black or white display background.\n"
"\n"
"Menu:\n"
"  Extended menu enables additional/advanced view options.\n"
"\n"
"Rotation:\n"
"  Default is the stable NEC5GI-style rotation. Enable Free 3D Trackball only when you want the classic v1.79 free-orbit feel. It affects left-drag rotation only; Shift/Ctrl constrained rotations are unchanged.\n"
"\n"
"Front Peel Zoom:\n"
"  Disabled by default. Turn on enable only when you want front-side surfaces peeled/clipped during deep zoom into dense filled structures or printed currents. The slider sets the zoom where peeling starts; range is 0.5..80.\n"
"\n"
"Mouse Wheel Zoom Speed:\n"
"  Smaller values zoom more gently; larger values zoom faster.\n"
"\n"
"Sim Results Font Size:\n"
"  Scales text in the Sim Results window. Useful on high-DPI Windows displays.\n"
"\n"
"Windows Large Model Fast Rotate:\n"
"  Threshold is number of segments+patches above which Windows uses decimated patch preview during rotate/zoom. 0 disables the feature. Full quality is redrawn when the mouse action stops.\n"
;

static const char *help_simulation_tab_text =
"Simulation Tab Help\n"
"===================\n"
"\n"
"Contents\n"
"--------\n"
"1. Solvers running options\n"
"   1.1 Solvers\n"
"   1.2 Seq/MT\n"
"   1.3 CPU/GPU\n"
"   1.4 Serial/Parallel\n"
"   1.5 Sim Results\n"
"2. Wires Nr Seg rule\n"
"3. Keep .inp (input file for 4nec2)\n"
"4. Parametric Analysis\n"
"\n"
"\n"
"1. Solvers running options\n"
"==========================\n"
"\n"
"The Simulation tab controls how GEFANS runs a NEC simulation for the currently open input file.\n"
"\n"
"Before starting a run, GEFANS creates a temporary simulation input file based on the open design. It may also apply optional preprocessing rules such as the Wires Nr Seg rule or parametric substitutions. Old result and temporary files for the current input prefix are cleaned before the run so that stale data is not reused accidentally.\n"
"\n"
"The final command depends on the selected solver family, execution mode and result type.\n"
"\n"
"1.1 Solvers\n"
"-----------\n"
"\n"
"The Solvers selector chooses which solver family will be used for the run.\n"
"\n"
"Typical choices are:\n"
"\n"
"  NEC2\n"
"  NEC4\n"
"  NEC5\n"
"  Server\n"
"\n"
"NEC2, NEC4 and NEC5 use the executable paths configured in the Solvers tab. Server mode uses a wrapper script or batch file that behaves like a solver command from the point of view of GEFANS.\n"
"\n"
"The selected solver must accept the standard command-line form:\n"
"\n"
"  solver input_file output_file\n"
"\n"
"This is required for normal .out simulation, parallel execution and S-parameter extraction.\n"
"\n"
"1.2 Seq/MT\n"
"----------\n"
"\n"
"Seq/MT selects the solver variant:\n"
"\n"
"  Sequential\n"
"  Multithread\n"
"\n"
"Sequential is intended for a single-threaded solver executable.\n"
"\n"
"Multithread is intended for a solver executable that uses OpenMP, MKL, TBB or another internal multithreading method.\n"
"\n"
"GEFANS does not automatically make a sequential solver multithreaded. This selector only chooses which configured executable is launched.\n"
"\n"
"1.3 CPU/GPU\n"
"-----------\n"
"\n"
"CPU/GPU selects whether the CPU or GPU solver variant should be used.\n"
"\n"
"CPU mode uses the Sequential or Multithread CPU solver selected by Seq/MT.\n"
"\n"
"GPU mode uses the GPU solver configured in the Solvers tab. When GPU is selected, the Seq/MT choice may be disabled because the GPU executable is treated as a separate solver variant.\n"
"\n"
"The actual GPU behavior depends entirely on the external solver. GEFANS only launches the configured executable or wrapper.\n"
"\n"
"1.4 Serial/Parallel\n"
"-------------------\n"
"\n"
"Serial runs the selected solver directly.\n"
"\n"
"For a normal NEC .out simulation, the command is:\n"
"\n"
"  solver input_file output_file\n"
"\n"
"Parallel uses the embedded GEFANS parallel helper. It is mainly intended for frequency sweeps. The helper splits the FR sweep into single-frequency jobs, runs them concurrently, and then merges the frequency sections back into one output file.\n"
"\n"
"Parallel mode is useful for long multi-frequency simulations, especially when the solver can run many independent single-frequency jobs efficiently.\n"
"\n"
"For S-parameter simulations, Parallel mode passes the parallel helper into the embedded SnP extraction workflow. This allows the per-port or per-frequency solver calls used by the S-parameter extractor to use the same parallel path.\n"
"\n"
"Important notes:\n"
"\n"
"  - The solver must still accept the standard input/output command-line convention.\n"
"  - The generated single-frequency files must be valid for the selected solver.\n"
"  - Parallel mode does not change the electromagnetic formulation; it only changes how the frequency sweep is executed.\n"
"  - For Near Field output, many NEC solvers write near-field data only for one frequency, often the last frequency in a sweep. Use a single-frequency run when near-field data is required at a specific frequency.\n"
"\n"
"1.5 Sim Results\n"
"---------------\n"
"\n"
"Sim Results selects what kind of result GEFANS should produce.\n"
"\n"
"Typical modes are:\n"
"\n"
"  NEC .out file\n"
"  S parameter\n"
"  Both\n"
"\n"
"NEC .out file runs the selected solver and creates a standard NEC output file. This output is used for currents, radiation patterns, impedance, gain and other data contained in the NEC output.\n"
"\n"
"S parameter runs the embedded Touchstone extraction workflow. GEFANS detects the EX sources/ports, runs the solver internally as needed, extracts the port admittance/impedance information and writes a Touchstone .sNp file. When interpolation is enabled, an additional _inter.sNp file is also written.\n"
"\n"
"Both runs the NEC .out simulation and the S-parameter extraction.\n"
"\n"
"The generated files use the current input prefix. For example:\n"
"\n"
"  antenna.out\n"
"  antenna.s1p\n"
"  antenna_inter.s1p\n"
"\n"
"\n"
"2. Wires Nr Seg rule\n"
"====================\n"
"\n"
"The Wires Nr Seg rule automatically adjusts the number of segments on wire elements before running the simulation.\n"
"\n"
"The rule is based on the requested number of segments per wavelength. GEFANS reads the frequency information from the input file, estimates the wavelength, and changes eligible GW cards so that wire segmentation is more appropriate for the selected simulation frequency range.\n"
"\n"
"The purpose is to avoid too few segments on electrically long wires and to make solver input preparation more consistent.\n"
"\n"
"Important behavior:\n"
"\n"
"  - Wires that contain sources are skipped.\n"
"  - Wires that contain loads are skipped.\n"
"  - The rule is applied to the temporary simulation input file, not directly to the original design file.\n"
"  - The original NEC file remains unchanged.\n"
"  - The simulation log reports how many GW cards were changed and how many were skipped.\n"
"\n"
"This feature is useful when testing designs over frequency or when a model was created with segmentation that is not suitable for the selected frequency range.\n"
"\n"
"\n"
"3. Keep .inp (input file for 4nec2)\n"
"===================================\n"
"\n"
"Keep .inp tells GEFANS to keep a 4nec2-compatible input file generated during simulation preparation.\n"
"\n"
"This is useful when you want to inspect or reuse the exact input deck that GEFANS sent to the solver, especially after preprocessing steps such as:\n"
"\n"
"  - parameter substitution,\n"
"  - Wires Nr Seg rule,\n"
"  - temporary file generation,\n"
"  - 4nec2-style input compatibility handling.\n"
"\n"
"When enabled, GEFANS keeps the .inp file using the current input prefix.\n"
"\n"
"For example:\n"
"\n"
"  antenna.inp\n"
"\n"
"When disabled, temporary input files may be removed during cleanup.\n"
"\n"
"\n"
"4. Parametric Analysis\n"
"======================\n"
"\n"
"Parametric Analysis runs the same design multiple times while changing the value of a selected parameter.\n"
"\n"
"GEFANS supports parameterized NEC input decks using definitions such as SY or PA, depending on the input style. During a parametric run, GEFANS creates temporary input files with the selected parameter replaced by each requested value.\n"
"\n"
"The output files are named using the design prefix, parameter name and parameter value. For example:\n"
"\n"
"  antenna$dx=1.out\n"
"  antenna$dx=2.out\n"
"  antenna$dx=3.out\n"
"\n"
"These files can be loaded and compared in the Sim Results window.\n"
"\n"
"Parametric Analysis is useful for studying how geometry or load changes affect:\n"
"\n"
"  - impedance,\n"
"  - SWR,\n"
"  - gain,\n"
"  - radiation pattern,\n"
"  - S-parameters,\n"
"  - resonance frequency.\n"
"\n"
"Before running a parametric sweep, check that the parameter is used consistently in the NEC file and that all generated values produce valid geometry.\n";

static const char *help_solvers_tab_text =
"Solvers Tab Help\n"
"================\n"
"\n"
"The Solvers tab defines where solver executables are located and which executable should be used for each solver family and execution mode.\n"
"\n"
"Solvers Directory\n"
"-----------------\n"
"\n"
"Solvers Directory is where GEFANS searches for solver executables when relative names are used.\n"
"\n"
"Enter executable names or full paths for NEC2, NEC4 and NEC5 Sequential, Multithread and GPU variants. If only a filename is given, GEFANS looks for it inside the Solvers Directory. If a full path is given, that exact path is used.\n"
"\n"
"Save solvers init file writes the current solver configuration to:\n"
"\n"
"  solvers.init\n"
"\n"
"so the setup is reused the next time GEFANS is started.\n"
"\n"
"CRITICAL SOLVER RULE\n"
"--------------------\n"
"\n"
"Every solver must accept exactly:\n"
"\n"
"  <nec_solver> <input file> <output file>\n"
"\n"
"No -i/-o flags, interactive prompts or other argument formats are supported directly.\n"
"\n"
"NEC4 and NEC5 command-line solvers normally support this convention. NEC2 programs such as nec2c, nec2++, aegnec2 or OpenNEC may need source changes or wrapper scripts to behave this way.\n"
"\n"
"This rule is important because GEFANS uses the same convention for:\n"
"\n"
"  - normal NEC .out runs,\n"
"  - parallel frequency-sweep runs,\n"
"  - S-parameter extraction,\n"
"  - server wrapper calls.\n"
"\n"
"lib folder\n"
"----------\n"
"\n"
"If a solver requires DLLs or shared libraries, create a folder named:\n"
"\n"
"  lib\n"
"\n"
"inside the Solvers Directory and place those libraries there.\n"
"\n"
"For example:\n"
"\n"
"  solvers/\n"
"    NEC52CL_x13_tbb.exe\n"
"    aegnec2.exe\n"
"    lib/\n"
"      libopenblas.dll\n"
"      other_solver_library.dll\n"
"\n"
"When launching a solver, GEFANS adds both the solver directory and the lib subfolder to the runtime search path. This allows solver DLLs to be kept separate from the solver executables.\n"
"\n"
"Server wrappers\n"
"---------------\n"
"\n"
"A server entry is still just a solver command from the point of view of GEFANS.\n"
"\n"
"The wrapper should accept:\n"
"\n"
"  <input> <output>\n"
"\n"
"and perform the upload, remote execution and download internally.\n"
"\n"
"For normal NEC .out simulation, the wrapper should behave like:\n"
"\n"
"  wrapper input_file output_file\n"
"\n"
"For S-parameters, the wrapper must also support the SnP mode expected by your NEC5_Wrapper_Server/SnP_wrapper workflow.\n"
"\n"
"The wrapper is responsible for:\n"
"\n"
"  - uploading the temporary input file,\n"
"  - running the remote solver,\n"
"  - downloading the output file or Touchstone file,\n"
"  - returning an appropriate exit status,\n"
"  - handling any remote paths or server-specific details.\n"
"\n"
"GEFANS does not need to know the internal server workflow as long as the wrapper presents the expected command-line interface.\n";

static const char *help_editor_window_text =
"NEC Editor Help\n"
"===============\n"
"\n"
"The editor works directly on the text NEC deck. It does not hide or transform\n"
"the syntax.\n"
"\n"
"NEC card builder:\n"
"  Choose NEC4 or NEC5 card set. Select a geometry/control card, fill fields and\n"
"  press Add. The card Help buttons explain the selected card fields.\n"
"\n"
"Save:\n"
"  Writes the current text to disk. On Windows this uses in-place save to avoid\n"
"  file replace/permission problems.\n"
"\n"
"Save and Reload View:\n"
"  Saves, then reloads the edited deck in the main GEFANS view. Use this after\n"
"  changing geometry or simulation cards.\n"
"\n"
"Best practice:\n"
"  Keep comments in the deck, save often and run a small solver test after major\n"
"  geometry changes.\n";

static void show_scroll_text_dialog(GtkWindow *parent,const char *title,const char *text,int w,int h)
{
   GtkWidget *dlg,*scr,*tv,*area;
   GtkTextBuffer *buf;
   dlg=gtk_dialog_new_with_buttons(title ? title : "GEFANS Help",
      parent,GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_STOCK_CLOSE,GTK_RESPONSE_CLOSE,NULL);
   gtk_window_set_default_size(GTK_WINDOW(dlg),w,h);
   gtk_window_set_position(GTK_WINDOW(dlg),GTK_WIN_POS_CENTER_ON_PARENT);
   area=GTK_DIALOG(dlg)->vbox;
   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_container_set_border_width(GTK_CONTAINER(scr),8);
   gtk_box_pack_start(GTK_BOX(area),scr,TRUE,TRUE,0);
   tv=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv),GTK_WRAP_WORD_CHAR);
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
   gtk_text_buffer_set_text(buf,text ? text : "",-1);
   gtk_container_add(GTK_CONTAINER(scr),tv);
   gtk_widget_show(tv); gtk_widget_show(scr);
   g_signal_connect(G_OBJECT(dlg),"response",G_CALLBACK(gtk_widget_destroy),NULL);
   gtk_widget_show_all(dlg);
}


static void cmd_help_gefans_manual(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      "GEFANS Manual",gefans_manual_text,760,620);
}

static void cmd_help_main_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      "Main Structure Window Help",help_main_window_text,720,560);
}

static void cmd_help_radiation_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(win3_widget ? GTK_WINDOW(win3_widget) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "Radiation Pattern Window Help",help_radiation_window_text,720,560);
}

static void cmd_help_sim_results_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(win2_widget ? GTK_WINDOW(win2_widget) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "Sim Results Window Help",help_sim_results_window_text,720,560);
}

static void cmd_help_settings_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(settings_dialog_widget ? GTK_WINDOW(settings_dialog_widget) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "Settings Help",help_settings_window_text,720,540);
}

static void cmd_help_simulate_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(simulate_dialog_widget ? GTK_WINDOW(simulate_dialog_widget) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "Simulation Tab Help",help_simulation_tab_text,760,580);
}

static void cmd_help_solvers_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(simulate_dialog_widget ? GTK_WINDOW(simulate_dialog_widget) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "Solvers Tab Help",help_solvers_tab_text,760,580);
}

static void cmd_help_editor_window(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   show_scroll_text_dialog(edit_win ? GTK_WINDOW(edit_win) : (win1_widget ? GTK_WINDOW(win1_widget) : NULL),
      "NEC Editor Help",help_editor_window_text,720,540);
}

static int open_file_with_system_viewer(const char *path,const char *workdir,char *errbuf,size_t errsz)
{
#ifdef _WIN32
   HINSTANCE r=ShellExecuteA(NULL,"open",path,NULL,workdir,SW_SHOWNORMAL);
   if ((INT_PTR)r>32) return 1;
   snprintf(errbuf,errsz,"Windows could not open:\n%s\n\nShellExecute error code: %ld",path,(long)(INT_PTR)r);
   return 0;
#else
   GError *gerr=NULL;
   char *argv[3];
   argv[0]="xdg-open"; argv[1]=(char *)path; argv[2]=NULL;
   if (g_spawn_async(workdir,argv,NULL,G_SPAWN_SEARCH_PATH,NULL,NULL,NULL,&gerr)) return 1;
   snprintf(errbuf,errsz,"Could not open:\n%s\n\n%s",path,gerr ? gerr->message : "xdg-open failed");
   if (gerr) g_error_free(gerr);
   return 0;
#endif
}

static void open_manual_pdf_candidates(const char *manual_label,const char **names)
{
   char *self,*dir,*path=NULL;
   char err[2048];
   int i;
   self=self_exe_path_dup();
   dir=path_dir_dup(self);
   free(self);
   for (i=0; names[i]; i++) {
      path=path_join_dup(dir,names[i]);
      if (path && access(path,R_OK)==0) {
         if (!open_file_with_system_viewer(path,dir,err,sizeof(err)))
            gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_ERROR,"Open manual",err);
         free(path); free(dir); return;
      }
      if (path) free(path);
   }
   snprintf(err,sizeof(err),"%s was not found in the GEFANS executable folder:\n%s\n\nAccepted names include:\n  %s",manual_label,dir,names[0]);
   gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_ERROR,"Manual not found",err);
   free(dir);
}

static void cmd_help_nec2_manual(GtkWidget *w,gpointer data)
{
   static const char *names[]={"NEC2_Manual.pdf","NEC2 Manual.pdf","nec2_manual.pdf","nec2.pdf",NULL};
   (void)w; (void)data; open_manual_pdf_candidates("NEC2 Manual",names);
}
static void cmd_help_nec4_manual(GtkWidget *w,gpointer data)
{
   static const char *names[]={"NEC4_Manual.pdf","NEC4 Manual.pdf","nec4_manual.pdf","nec4.pdf",NULL};
   (void)w; (void)data; open_manual_pdf_candidates("NEC4 Manual",names);
}
static void cmd_help_nec5_manual(GtkWidget *w,gpointer data)
{
   static const char *names[]={"NEC5_Manual.pdf","NEC5 Manual.pdf","nec5_manual.pdf","nec5.pdf",NULL};
   (void)w; (void)data; open_manual_pdf_candidates("NEC5 Manual",names);
}

static char *choose_open_filename_common(const char *title, int nec_filter)
{
   GtkWidget *dlg;
   char *result=NULL;

   dlg = gtk_file_chooser_dialog_new(title, NULL, GTK_FILE_CHOOSER_ACTION_OPEN,
      GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
      GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT,
      NULL);

   if (nec_filter) {
      GtkFileFilter *filter;
      filter=gtk_file_filter_new();
      gtk_file_filter_set_name(filter,"NEC input/output files (*.nec, *.out)");
      gtk_file_filter_add_pattern(filter,"*.nec");
      gtk_file_filter_add_pattern(filter,"*.NEC");
      gtk_file_filter_add_pattern(filter,"*.out");
      gtk_file_filter_add_pattern(filter,"*.OUT");
      gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dlg),filter);
      gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(dlg),filter);
   }

   if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
      char *tmp = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
      if (tmp) {
         result=mymalloc(strlen(tmp)+1);
         strcpy(result,tmp);
         g_free(tmp);
      }
   }
   gtk_widget_destroy(dlg);
   return result;
}

static char *choose_open_filename(const char *title)
{
   return choose_open_filename_common(title,0);
}

static char *choose_open_nec_filename(const char *title)
{
   return choose_open_filename_common(title,1);
}

static char *choose_save_filename(const char *title)
{
   GtkWidget *dlg;
   char *result=NULL;

   dlg = gtk_file_chooser_dialog_new(title, NULL, GTK_FILE_CHOOSER_ACTION_SAVE,
      GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
      GTK_STOCK_OK, GTK_RESPONSE_ACCEPT,
      NULL);

   if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
      char *tmp = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
      if (tmp) {
         result=mymalloc(strlen(tmp)+1);
         strcpy(result,tmp);
         g_free(tmp);
      }
   }
   gtk_widget_destroy(dlg);
   return result;
}


/* -------------------- STL -> NEC5 (NL) import dialog -------------------------------------- */

static GtkWidget *stl_dlg=NULL;
static GtkWidget *stl_input_entry=NULL;
static GtkWidget *stl_outbase_entry=NULL;
static GtkWidget *stl_units_combo=NULL;
static GtkWidget *stl_eps_entry=NULL;
static GtkWidget *stl_no_orient_toggle=NULL;
static GtkWidget *stl_no_checks_toggle=NULL;
static GtkWidget *stl_stats_toggle=NULL;
static GtkWidget *stl_log_view=NULL;
static char *stl_last_necfile=NULL;

static void stl_log_clear(void)
{
   GtkTextBuffer *buf;
   if (!stl_log_view) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(stl_log_view));
   gtk_text_buffer_set_text(buf,"",-1);
}

static void stl_log_append(const char *txt)
{
   GtkTextBuffer *buf;
   GtkTextIter end;
   if (!stl_log_view || !txt) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(stl_log_view));
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_buffer_insert(buf,&end,txt,-1);
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(stl_log_view),&end,0.0,FALSE,0.0,0.0);
}

static const char *stl_scale_from_units(void)
{
   int n=0;
   if (stl_units_combo) n=gtk_combo_box_get_active(GTK_COMBO_BOX(stl_units_combo));
   switch (n) {
      case 1: return "0.001";     /* mm -> m */
      case 2: return "0.01";      /* cm -> m */
      case 3: return "0.0254";    /* inch -> m */
      default: return "1.0";      /* m */
   }
}

static char *replace_extension_with(const char *path,const char *ext)
{
   char *out,*p;
   out=mymalloc(strlen(path)+strlen(ext)+8);
   strcpy(out,path);
   p=strrchr(out,'.');
   if (!p) p=out+strlen(out);
   strcpy(p,ext);
   return out;
}

static int run_embedded_converter(int (*converter_main)(int,char**), char **argv,
                                  void (*log_append)(const char *), int *exit_code)
{
#ifdef _WIN32
   int argc=0, rc;
   while (argv[argc]) argc++;
   log_append("Running embedded converter...\n");
   rc=converter_main(argc,argv);
   if (exit_code) *exit_code=rc;
   return 1;
#else
   int pfd[2];
   pid_t pid;
   char buf[1024];
   ssize_t n;
   int status=0, argc=0;

   if (exit_code) *exit_code=-1;
   while (argv[argc]) argc++;

   if (pipe(pfd)!=0) {
      log_append("ERROR: pipe() failed while starting embedded converter.\n");
      return 0;
   }

   pid=fork();
   if (pid<0) {
      close(pfd[0]); close(pfd[1]);
      log_append("ERROR: fork() failed while starting embedded converter.\n");
      return 0;
   }

   if (pid==0) {
      close(pfd[0]);
      dup2(pfd[1], STDOUT_FILENO);
      dup2(pfd[1], STDERR_FILENO);
      close(pfd[1]);
      _exit(converter_main(argc, argv) & 255);
   }

   close(pfd[1]);
   while ((n=read(pfd[0],buf,sizeof(buf)-1))>0) {
      buf[n]=0;
      log_append(buf);
   }
   close(pfd[0]);

   if (waitpid(pid,&status,0)<0) {
      log_append("ERROR: waitpid() failed for embedded converter.\n");
      return 0;
   }

   if (WIFEXITED(status)) {
      if (exit_code) *exit_code=WEXITSTATUS(status);
   } else {
      if (exit_code) *exit_code=status;
   }
   return 1;
#endif
}

static void stl_set_default_outbase_from_input(const char *stl)
{
   char *base;
   if (!stl || !stl_outbase_entry) return;
   if (gtk_entry_get_text(GTK_ENTRY(stl_outbase_entry))[0]) return;
   base=replace_extension_with(stl,"");
   gtk_entry_set_text(GTK_ENTRY(stl_outbase_entry),base);
   free(base);
}

static void cmd_stl_browse_input(GtkWidget *w,gpointer *dummy)
{
   char *fn;
   (void)w; (void)dummy;
   fn=choose_open_filename("Select STL file");
   if (!fn) return;
   gtk_entry_set_text(GTK_ENTRY(stl_input_entry),fn);
   stl_set_default_outbase_from_input(fn);
   free(fn);
}

static void cmd_stl_browse_outbase(GtkWidget *w,gpointer *dummy)
{
   char *fn,*p;
   (void)w; (void)dummy;
   fn=choose_save_filename("Select output base name");
   if (!fn) return;
   p=strrchr(fn,'.');
   if (p && (!strcasecmp(p,".nec") || !strcasecmp(p,".nl"))) *p=0;
   gtk_entry_set_text(GTK_ENTRY(stl_outbase_entry),fn);
   free(fn);
}

static void cmd_stl_convert(GtkWidget *w,gpointer *dummy)
{
   const char *stl,*outbase,*eps,*scale;
   char *necfile;
   int status=0, argc=0;
   char *argv[16];
   char statusline[256];

   (void)w; (void)dummy;
   stl=gtk_entry_get_text(GTK_ENTRY(stl_input_entry));
   outbase=gtk_entry_get_text(GTK_ENTRY(stl_outbase_entry));
   eps=gtk_entry_get_text(GTK_ENTRY(stl_eps_entry));
   scale=stl_scale_from_units();

   stl_log_clear();
   if (!stl || !*stl || !outbase || !*outbase) {
      stl_log_append("Please select Input STL and Output base.\n");
      return;
   }
   if (!eps || !*eps) eps="1e-9";

   argv[argc++]="stl2nec5_cli";
   argv[argc++]=(char*)stl;
   argv[argc++]=(char*)outbase;
   argv[argc++]="-s";
   argv[argc++]=(char*)scale;
   argv[argc++]="-eps";
   argv[argc++]=(char*)eps;
   if (GTK_TOGGLE_BUTTON(stl_no_orient_toggle)->active) argv[argc++]="-no_orient";
   if (GTK_TOGGLE_BUTTON(stl_no_checks_toggle)->active) argv[argc++]="-no_checks";
   if (GTK_TOGGLE_BUTTON(stl_stats_toggle)->active) argv[argc++]="-stats";
   argv[argc]=NULL;

   stl_log_append("Running STL -> NEC5 NL converter...\n");
   stl_log_append("Input STL: "); stl_log_append(stl); stl_log_append("\n");
   stl_log_append("Output base: "); stl_log_append(outbase); stl_log_append("\n\n");

   if (!run_embedded_converter(stl2nec5_cli_main, argv, stl_log_append, &status))
      return;

   snprintf(statusline,sizeof(statusline),"\nEmbedded converter exit code: %d\n",status);
   stl_log_append(statusline);

   necfile=replace_extension_with(outbase,".nec");
   if (stl_last_necfile) free(stl_last_necfile);
   stl_last_necfile=necfile;
   if (g_file_test(stl_last_necfile,G_FILE_TEST_EXISTS)) {
      stl_log_append("Generated NEC file: "); stl_log_append(stl_last_necfile); stl_log_append("\n");
   } else {
      stl_log_append("WARNING: expected .nec file not found: "); stl_log_append(stl_last_necfile); stl_log_append("\n");
   }

}

static void cmd_stl_show_imported(GtkWidget *w,gpointer *dummy)
{
   char *necfile=NULL;
   const char *outbase;

   (void)w; (void)dummy;
   if (stl_last_necfile) {
      necfile=mymalloc(strlen(stl_last_necfile)+1);
      strcpy(necfile,stl_last_necfile);
   } else {
      outbase=gtk_entry_get_text(GTK_ENTRY(stl_outbase_entry));
      if (outbase && *outbase) necfile=replace_extension_with(outbase,".nec");
   }
   if (!necfile) {
      stl_log_append("No imported .nec file is available yet. Run Convert first.\n");
      return;
   }
   if (!g_file_test(necfile,G_FILE_TEST_EXISTS)) {
      stl_log_append("Cannot open generated file: "); stl_log_append(necfile); stl_log_append("\n");
      free(necfile);
      return;
   }

   load_selected_files(necfile,NULL); update_all_window_titles(); refresh_swap_controls();
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (win2_widget) gtk_widget_hide(win2_widget);
   if (win3_widget) gtk_widget_hide(win3_widget);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
   stl_log_append("Displayed imported NEC file in current gefans window.\n");
   free(necfile);
}

static void cmd_stl_close(GtkWidget *w,gpointer *dummy)
{
   (void)w; (void)dummy;
   if (stl_dlg) gtk_widget_hide(stl_dlg);
}

static void cmd_import_stl_nec5(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *vbox,*grid,*lbl,*btn,*hbox,*scr;
   (void)w; (void)dummy;

   if (stl_dlg) {
      gtk_widget_show(stl_dlg);
      gtk_window_present(GTK_WINDOW(stl_dlg));
      return;
   }

   stl_dlg=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(stl_dlg),"STL to NEC5 (NL)");
   gtk_window_set_default_size(GTK_WINDOW(stl_dlg),760,520);
   gtk_signal_connect(GTK_OBJECT(stl_dlg),"delete_event",GTK_SIGNAL_FUNC(gtk_widget_hide_on_delete),NULL);

   vbox=gtk_vbox_new(FALSE,8);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),10);
   gtk_container_add(GTK_CONTAINER(stl_dlg),vbox);

   grid=gtk_table_new(4,4,FALSE);
   gtk_table_set_row_spacings(GTK_TABLE(grid),6);
   gtk_table_set_col_spacings(GTK_TABLE(grid),8);
   gtk_box_pack_start(GTK_BOX(vbox),grid,FALSE,FALSE,0);

   lbl=gtk_label_new("Input STL:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,0,1,GTK_FILL,GTK_FILL,0,0);
   stl_input_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),stl_input_entry,1,3,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_stl_browse_input),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,0,1,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Output base:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,1,2,GTK_FILL,GTK_FILL,0,0);
   stl_outbase_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),stl_outbase_entry,1,3,1,2,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_stl_browse_outbase),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,1,2,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Units (-s):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,2,3,GTK_FILL,GTK_FILL,0,0);
   stl_units_combo=gtk_combo_box_new_text();
   gtk_combo_box_append_text(GTK_COMBO_BOX(stl_units_combo),"m (meter)");
   gtk_combo_box_append_text(GTK_COMBO_BOX(stl_units_combo),"mm -> m");
   gtk_combo_box_append_text(GTK_COMBO_BOX(stl_units_combo),"cm -> m");
   gtk_combo_box_append_text(GTK_COMBO_BOX(stl_units_combo),"inch -> m");
   gtk_combo_box_set_active(GTK_COMBO_BOX(stl_units_combo),0);
   gtk_table_attach(GTK_TABLE(grid),stl_units_combo,1,2,2,3,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("eps (-eps):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,2,3,2,3,GTK_FILL,GTK_FILL,0,0);
   stl_eps_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(stl_eps_entry),"1e-9");
   gtk_table_attach(GTK_TABLE(grid),stl_eps_entry,3,4,2,3,GTK_FILL,GTK_FILL,0,0);

   stl_no_orient_toggle=gtk_check_button_new_with_label("-no_orient");
   gtk_table_attach(GTK_TABLE(grid),stl_no_orient_toggle,1,2,3,4,GTK_FILL,GTK_FILL,0,0);
   stl_no_checks_toggle=gtk_check_button_new_with_label("-no_checks");
   gtk_table_attach(GTK_TABLE(grid),stl_no_checks_toggle,2,3,3,4,GTK_FILL,GTK_FILL,0,0);
   stl_stats_toggle=gtk_check_button_new_with_label("-stats");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(stl_stats_toggle),TRUE);
   gtk_table_attach(GTK_TABLE(grid),stl_stats_toggle,3,4,3,4,GTK_FILL,GTK_FILL,0,0);

   hbox=gtk_hbox_new(FALSE,12);
   gtk_box_pack_start(GTK_BOX(vbox),hbox,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Convert");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_stl_convert),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Show imported file");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_stl_show_imported),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Close");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_stl_close),NULL);
   gtk_box_pack_end(GTK_BOX(hbox),btn,FALSE,FALSE,0);

   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_box_pack_start(GTK_BOX(vbox),scr,TRUE,TRUE,0);
   stl_log_view=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(stl_log_view),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(stl_log_view),GTK_WRAP_WORD_CHAR);
   gtk_container_add(GTK_CONTAINER(scr),stl_log_view);

   gtk_widget_show_all(stl_dlg);
}


/* -------------------- MSH/STL -> NEC2 WireGrid import dialog ------------------------------ */

static GtkWidget *wg_dlg=NULL;
static GtkWidget *wg_input_entry=NULL;
static GtkWidget *wg_output_entry=NULL;
static GtkWidget *wg_fmin_entry=NULL;
static GtkWidget *wg_fmax_entry=NULL;
static GtkWidget *wg_steps_entry=NULL;
static GtkWidget *wg_units_combo=NULL;
static GtkWidget *wg_tol_entry=NULL;
static GtkWidget *wg_msr_entry=NULL;
static GtkWidget *wg_log_view=NULL;
static char *wg_last_necfile=NULL;

static void wg_log_clear(void)
{
   GtkTextBuffer *buf;
   if (!wg_log_view) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(wg_log_view));
   gtk_text_buffer_set_text(buf,"",-1);
}

static void wg_log_append(const char *txt)
{
   GtkTextBuffer *buf;
   GtkTextIter end;
   if (!wg_log_view || !txt) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(wg_log_view));
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_buffer_insert(buf,&end,txt,-1);
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(wg_log_view),&end,0.0,FALSE,0.0,0.0);
}

static const char *wg_units_text(void)
{
   int n=0;
   if (wg_units_combo) n=gtk_combo_box_get_active(GTK_COMBO_BOX(wg_units_combo));
   return (n==1) ? "mm" : "m";
}

static int wg_has_ext(const char *fn,const char *ext)
{
   const char *p;
   if (!fn || !ext) return 0;
   p=strrchr(fn,'.');
   if (!p) return 0;
   return strcasecmp(p,ext)==0;
}

static void wg_set_default_output_from_input(const char *infile)
{
   char *out;
   if (!infile || !wg_output_entry) return;
   if (gtk_entry_get_text(GTK_ENTRY(wg_output_entry))[0]) return;
   out=replace_extension_with(infile,".nec");
   gtk_entry_set_text(GTK_ENTRY(wg_output_entry),out);
   free(out);
}

static void cmd_wg_browse_input(GtkWidget *w,gpointer *dummy)
{
   char *fn;
   (void)w; (void)dummy;
   fn=choose_open_filename("Select STL or MSH file");
   if (!fn) return;
   gtk_entry_set_text(GTK_ENTRY(wg_input_entry),fn);
   wg_set_default_output_from_input(fn);
   free(fn);
}

static void cmd_wg_browse_output(GtkWidget *w,gpointer *dummy)
{
   char *fn;
   (void)w; (void)dummy;
   fn=choose_save_filename("Select output NEC file");
   if (!fn) return;
   if (!wg_has_ext(fn,".nec")) {
      char *nec=replace_extension_with(fn,".nec");
      gtk_entry_set_text(GTK_ENTRY(wg_output_entry),nec);
      free(nec);
   } else {
      gtk_entry_set_text(GTK_ENTRY(wg_output_entry),fn);
   }
   free(fn);
}

static void cmd_wg_convert(GtkWidget *w,gpointer *dummy)
{
   const char *infile,*outfile,*units;
   double fmin,fmax,tol,msr;
   int steps,rc;
   StringBuf sb={0};
   char msg[512];

   (void)w; (void)dummy;
   infile=gtk_entry_get_text(GTK_ENTRY(wg_input_entry));
   outfile=gtk_entry_get_text(GTK_ENTRY(wg_output_entry));
   units=wg_units_text();
   fmin=atof(gtk_entry_get_text(GTK_ENTRY(wg_fmin_entry)));
   fmax=atof(gtk_entry_get_text(GTK_ENTRY(wg_fmax_entry)));
   steps=atoi(gtk_entry_get_text(GTK_ENTRY(wg_steps_entry)));
   tol=atof(gtk_entry_get_text(GTK_ENTRY(wg_tol_entry)));
   msr=atof(gtk_entry_get_text(GTK_ENTRY(wg_msr_entry)));

   wg_log_clear();
   if (!infile || !*infile || !outfile || !*outfile) {
      wg_log_append("Please select Input File and Output File.\n");
      return;
   }
   if (!wg_has_ext(infile,".stl") && !wg_has_ext(infile,".msh")) {
      wg_log_append("Input file must have .stl or .msh extension.\n");
      return;
   }
   if (fmin<=0.0 || fmax<=0.0 || steps<=0) {
      wg_log_append("Min Freq, Max Freq and Steps must be positive.\n");
      return;
   }

   wg_log_append("Running embedded MSH/STL -> NEC2 WireGrid converter...\n");
   wg_log_append("Input: "); wg_log_append(infile); wg_log_append("\n");
   wg_log_append("Output: "); wg_log_append(outfile); wg_log_append("\n\n");

   if (wg_has_ext(infile,".msh"))
      rc=msh_to_nec2(infile,outfile,fmin,fmax,steps,units,tol,msr,&sb);
   else
      rc=stl_to_nec2(infile,outfile,fmin,fmax,steps,units,tol,msr,&sb);

   if (sb.data) {
      wg_log_append(sb.data);
      stringbuf_free(&sb);
   }

   snprintf(msg,sizeof(msg),"\nEmbedded converter exit code: %d\n",rc);
   wg_log_append(msg);

   if (wg_last_necfile) free(wg_last_necfile);
   wg_last_necfile=mymalloc(strlen(outfile)+1);
   strcpy(wg_last_necfile,outfile);
   if (g_file_test(wg_last_necfile,G_FILE_TEST_EXISTS)) {
      wg_log_append("Generated NEC file: "); wg_log_append(wg_last_necfile); wg_log_append("\n");
   } else {
      wg_log_append("WARNING: output .nec file not found: "); wg_log_append(wg_last_necfile); wg_log_append("\n");
   }
}

static void cmd_wg_show_imported(GtkWidget *w,gpointer *dummy)
{
   char *necfile=NULL;
   const char *out;
   (void)w; (void)dummy;

   if (wg_last_necfile) {
      necfile=mymalloc(strlen(wg_last_necfile)+1);
      strcpy(necfile,wg_last_necfile);
   } else {
      out=gtk_entry_get_text(GTK_ENTRY(wg_output_entry));
      if (out && *out) {
         if (wg_has_ext(out,".nec")) {
            necfile=mymalloc(strlen(out)+1);
            strcpy(necfile,out);
         } else necfile=replace_extension_with(out,".nec");
      }
   }
   if (!necfile) {
      wg_log_append("No imported .nec file is available yet. Run Convert first.\n");
      return;
   }
   if (!g_file_test(necfile,G_FILE_TEST_EXISTS)) {
      wg_log_append("Cannot open generated file: "); wg_log_append(necfile); wg_log_append("\n");
      free(necfile);
      return;
   }

   load_selected_files(necfile,NULL); update_all_window_titles(); refresh_swap_controls();
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (win2_widget) gtk_widget_hide(win2_widget);
   if (win3_widget) gtk_widget_hide(win3_widget);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
   wg_log_append("Displayed imported NEC file in current gefans window.\n");
   free(necfile);
}

static void cmd_wg_close(GtkWidget *w,gpointer *dummy)
{
   (void)w; (void)dummy;
   if (wg_dlg) gtk_widget_hide(wg_dlg);
}

static void cmd_import_wiregrid(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *vbox,*grid,*lbl,*btn,*hbox,*scr;
   (void)w; (void)dummy;

   if (wg_dlg) {
      gtk_widget_show(wg_dlg);
      gtk_window_present(GTK_WINDOW(wg_dlg));
      return;
   }

   wg_dlg=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(wg_dlg),"MSH/STL to WireGrid NEC");
   gtk_window_set_default_size(GTK_WINDOW(wg_dlg),820,620);
   gtk_signal_connect(GTK_OBJECT(wg_dlg),"delete_event",GTK_SIGNAL_FUNC(gtk_widget_hide_on_delete),NULL);

   vbox=gtk_vbox_new(FALSE,8);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),10);
   gtk_container_add(GTK_CONTAINER(wg_dlg),vbox);

   grid=gtk_table_new(7,4,FALSE);
   gtk_table_set_row_spacings(GTK_TABLE(grid),6);
   gtk_table_set_col_spacings(GTK_TABLE(grid),8);
   gtk_box_pack_start(GTK_BOX(vbox),grid,FALSE,FALSE,0);

   lbl=gtk_label_new("Input File (.stl,.msh):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,0,1,GTK_FILL,GTK_FILL,0,0);
   wg_input_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),wg_input_entry,1,3,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("Browse...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_wg_browse_input),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,0,1,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Output File (.nec):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,1,2,GTK_FILL,GTK_FILL,0,0);
   wg_output_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),wg_output_entry,1,3,1,2,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("Browse...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_wg_browse_output),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,1,2,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Min Freq:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,2,3,GTK_FILL,GTK_FILL,0,0);
   wg_fmin_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(wg_fmin_entry),"100");
   gtk_table_attach(GTK_TABLE(grid),wg_fmin_entry,1,2,2,3,GTK_FILL,GTK_FILL,0,0);
   lbl=gtk_label_new("MHz"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,2,3,2,3,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Max Freq:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,3,4,GTK_FILL,GTK_FILL,0,0);
   wg_fmax_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(wg_fmax_entry),"1000");
   gtk_table_attach(GTK_TABLE(grid),wg_fmax_entry,1,2,3,4,GTK_FILL,GTK_FILL,0,0);
   lbl=gtk_label_new("MHz"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,2,3,3,4,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Steps:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,4,5,GTK_FILL,GTK_FILL,0,0);
   wg_steps_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(wg_steps_entry),"5");
   gtk_table_attach(GTK_TABLE(grid),wg_steps_entry,1,2,4,5,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Units:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,5,6,GTK_FILL,GTK_FILL,0,0);
   wg_units_combo=gtk_combo_box_new_text();
   gtk_combo_box_append_text(GTK_COMBO_BOX(wg_units_combo),"m");
   gtk_combo_box_append_text(GTK_COMBO_BOX(wg_units_combo),"mm");
   gtk_combo_box_set_active(GTK_COMBO_BOX(wg_units_combo),0);
   gtk_table_attach(GTK_TABLE(grid),wg_units_combo,1,2,5,6,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Distance tol [units]:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,6,7,GTK_FILL,GTK_FILL,0,0);
   wg_tol_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(wg_tol_entry),"0");
   gtk_table_attach(GTK_TABLE(grid),wg_tol_entry,1,2,6,7,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Manual wire r [0=auto]:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,2,3,6,7,GTK_FILL,GTK_FILL,0,0);
   wg_msr_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(wg_msr_entry),"0");
   gtk_table_attach(GTK_TABLE(grid),wg_msr_entry,3,4,6,7,GTK_FILL,GTK_FILL,0,0);

   hbox=gtk_hbox_new(FALSE,12);
   gtk_box_pack_start(GTK_BOX(vbox),hbox,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Convert");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_wg_convert),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Show imported file");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_wg_show_imported),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Close");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_wg_close),NULL);
   gtk_box_pack_end(GTK_BOX(hbox),btn,FALSE,FALSE,0);

   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_box_pack_start(GTK_BOX(vbox),scr,TRUE,TRUE,0);
   wg_log_view=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(wg_log_view),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(wg_log_view),GTK_WRAP_WORD_CHAR);
   gtk_container_add(GTK_CONTAINER(scr),wg_log_view);

   gtk_widget_show_all(wg_dlg);
}

/* -------------------- MSH -> NEC5 (NL) import dialog -------------------------------------- */

static GtkWidget *msh_dlg=NULL;
static GtkWidget *msh_input_entry=NULL;
static GtkWidget *msh_outbase_entry=NULL;
static GtkWidget *msh_units_combo=NULL;
static GtkWidget *msh_eps_entry=NULL;
static GtkWidget *msh_no_orient_toggle=NULL;
static GtkWidget *msh_no_checks_toggle=NULL;
static GtkWidget *msh_stats_toggle=NULL;
static GtkWidget *msh_log_view=NULL;
static char *msh_last_necfile=NULL;

static void msh_log_clear(void)
{
   GtkTextBuffer *buf;
   if (!msh_log_view) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(msh_log_view));
   gtk_text_buffer_set_text(buf,"",-1);
}

static void msh_log_append(const char *txt)
{
   GtkTextBuffer *buf;
   GtkTextIter end;
   if (!msh_log_view || !txt) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(msh_log_view));
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_buffer_insert(buf,&end,txt,-1);
   gtk_text_buffer_get_end_iter(buf,&end);
   gtk_text_view_scroll_to_iter(GTK_TEXT_VIEW(msh_log_view),&end,0.0,FALSE,0.0,0.0);
}

static const char *msh_scale_from_units(void)
{
   int n=0;
   if (msh_units_combo) n=gtk_combo_box_get_active(GTK_COMBO_BOX(msh_units_combo));
   switch (n) {
      case 1: return "0.001";     /* mm -> m */
      case 2: return "0.01";      /* cm -> m */
      case 3: return "0.0254";    /* inch -> m */
      default: return "1.0";      /* m */
   }
}


static void msh_set_default_outbase_from_input(const char *mshfile)
{
   char *base;
   if (!mshfile || !msh_outbase_entry) return;
   if (gtk_entry_get_text(GTK_ENTRY(msh_outbase_entry))[0]) return;
   base=replace_extension_with(mshfile,"");
   gtk_entry_set_text(GTK_ENTRY(msh_outbase_entry),base);
   free(base);
}

static void cmd_msh_browse_input(GtkWidget *w,gpointer *dummy)
{
   char *fn;
   (void)w; (void)dummy;
   fn=choose_open_filename("Select MSH file");
   if (!fn) return;
   gtk_entry_set_text(GTK_ENTRY(msh_input_entry),fn);
   msh_set_default_outbase_from_input(fn);
   free(fn);
}

static void cmd_msh_browse_outbase(GtkWidget *w,gpointer *dummy)
{
   char *fn,*p;
   (void)w; (void)dummy;
   fn=choose_save_filename("Select output base name");
   if (!fn) return;
   p=strrchr(fn,'.');
   if (p && (!strcasecmp(p,".nec") || !strcasecmp(p,".nl"))) *p=0;
   gtk_entry_set_text(GTK_ENTRY(msh_outbase_entry),fn);
   free(fn);
}

static void cmd_msh_convert(GtkWidget *w,gpointer *dummy)
{
   const char *msh,*outbase,*eps,*scale;
   char *necfile;
   int status=0, argc=0;
   char *argv[16];
   char statusline[256];

   (void)w; (void)dummy;
   msh=gtk_entry_get_text(GTK_ENTRY(msh_input_entry));
   outbase=gtk_entry_get_text(GTK_ENTRY(msh_outbase_entry));
   eps=gtk_entry_get_text(GTK_ENTRY(msh_eps_entry));
   scale=msh_scale_from_units();

   msh_log_clear();
   if (!msh || !*msh || !outbase || !*outbase) {
      msh_log_append("Please select Input MSH and Output base.\n");
      return;
   }
   if (!eps || !*eps) eps="1e-9";

   argv[argc++]="gmsh2nec5_cli";
   argv[argc++]=(char*)msh;
   argv[argc++]=(char*)outbase;
   argv[argc++]="-s";
   argv[argc++]=(char*)scale;
   argv[argc++]="-eps";
   argv[argc++]=(char*)eps;
   if (GTK_TOGGLE_BUTTON(msh_no_orient_toggle)->active) argv[argc++]="-no_orient";
   if (GTK_TOGGLE_BUTTON(msh_no_checks_toggle)->active) argv[argc++]="-no_checks";
   if (GTK_TOGGLE_BUTTON(msh_stats_toggle)->active) argv[argc++]="-stats";
   argv[argc]=NULL;

   msh_log_append("Running MSH -> NEC5 NL converter...\n");
   msh_log_append("Input MSH: "); msh_log_append(msh); msh_log_append("\n");
   msh_log_append("Output base: "); msh_log_append(outbase); msh_log_append("\n\n");

   if (!run_embedded_converter(gmsh2nec5_cli_main, argv, msh_log_append, &status))
      return;

   snprintf(statusline,sizeof(statusline),"\nEmbedded converter exit code: %d\n",status);
   msh_log_append(statusline);

   necfile=replace_extension_with(outbase,".nec");
   if (msh_last_necfile) free(msh_last_necfile);
   msh_last_necfile=necfile;
   if (g_file_test(msh_last_necfile,G_FILE_TEST_EXISTS)) {
      msh_log_append("Generated NEC file: "); msh_log_append(msh_last_necfile); msh_log_append("\n");
   } else {
      msh_log_append("WARNING: expected .nec file not found: "); msh_log_append(msh_last_necfile); msh_log_append("\n");
   }

}

static void cmd_msh_show_imported(GtkWidget *w,gpointer *dummy)
{
   char *necfile=NULL;
   const char *outbase;

   (void)w; (void)dummy;
   if (msh_last_necfile) {
      necfile=mymalloc(strlen(msh_last_necfile)+1);
      strcpy(necfile,msh_last_necfile);
   } else {
      outbase=gtk_entry_get_text(GTK_ENTRY(msh_outbase_entry));
      if (outbase && *outbase) necfile=replace_extension_with(outbase,".nec");
   }
   if (!necfile) {
      msh_log_append("No imported .nec file is available yet. Run Convert first.\n");
      return;
   }
   if (!g_file_test(necfile,G_FILE_TEST_EXISTS)) {
      msh_log_append("Cannot open generated file: "); msh_log_append(necfile); msh_log_append("\n");
      free(necfile);
      return;
   }

   load_selected_files(necfile,NULL); update_all_window_titles(); refresh_swap_controls();
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (win2_widget) gtk_widget_hide(win2_widget);
   if (win3_widget) gtk_widget_hide(win3_widget);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
   msh_log_append("Displayed imported NEC file in current gefans window.\n");
   free(necfile);
}

static void cmd_msh_close(GtkWidget *w,gpointer *dummy)
{
   (void)w; (void)dummy;
   if (msh_dlg) gtk_widget_hide(msh_dlg);
}

static void cmd_import_msh_nec5(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *vbox,*grid,*lbl,*btn,*hbox,*scr;
   (void)w; (void)dummy;

   if (msh_dlg) {
      gtk_widget_show(msh_dlg);
      gtk_window_present(GTK_WINDOW(msh_dlg));
      return;
   }

   msh_dlg=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(msh_dlg),"MSH to NEC5 (NL)");
   gtk_window_set_default_size(GTK_WINDOW(msh_dlg),760,520);
   gtk_signal_connect(GTK_OBJECT(msh_dlg),"delete_event",GTK_SIGNAL_FUNC(gtk_widget_hide_on_delete),NULL);

   vbox=gtk_vbox_new(FALSE,8);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),10);
   gtk_container_add(GTK_CONTAINER(msh_dlg),vbox);

   grid=gtk_table_new(4,4,FALSE);
   gtk_table_set_row_spacings(GTK_TABLE(grid),6);
   gtk_table_set_col_spacings(GTK_TABLE(grid),8);
   gtk_box_pack_start(GTK_BOX(vbox),grid,FALSE,FALSE,0);

   lbl=gtk_label_new("Input MSH:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,0,1,GTK_FILL,GTK_FILL,0,0);
   msh_input_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),msh_input_entry,1,3,0,1,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_msh_browse_input),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,0,1,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Output base:"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,1,2,GTK_FILL,GTK_FILL,0,0);
   msh_outbase_entry=gtk_entry_new();
   gtk_table_attach(GTK_TABLE(grid),msh_outbase_entry,1,3,1,2,GTK_EXPAND|GTK_FILL,GTK_FILL,0,0);
   btn=gtk_button_new_with_label("...");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_msh_browse_outbase),NULL);
   gtk_table_attach(GTK_TABLE(grid),btn,3,4,1,2,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("Units (-s):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,0,1,2,3,GTK_FILL,GTK_FILL,0,0);
   msh_units_combo=gtk_combo_box_new_text();
   gtk_combo_box_append_text(GTK_COMBO_BOX(msh_units_combo),"m (meter)");
   gtk_combo_box_append_text(GTK_COMBO_BOX(msh_units_combo),"mm -> m");
   gtk_combo_box_append_text(GTK_COMBO_BOX(msh_units_combo),"cm -> m");
   gtk_combo_box_append_text(GTK_COMBO_BOX(msh_units_combo),"inch -> m");
   gtk_combo_box_set_active(GTK_COMBO_BOX(msh_units_combo),0);
   gtk_table_attach(GTK_TABLE(grid),msh_units_combo,1,2,2,3,GTK_FILL,GTK_FILL,0,0);

   lbl=gtk_label_new("eps (-eps):"); gtk_misc_set_alignment(GTK_MISC(lbl),0,0.5);
   gtk_table_attach(GTK_TABLE(grid),lbl,2,3,2,3,GTK_FILL,GTK_FILL,0,0);
   msh_eps_entry=gtk_entry_new(); gtk_entry_set_text(GTK_ENTRY(msh_eps_entry),"1e-9");
   gtk_table_attach(GTK_TABLE(grid),msh_eps_entry,3,4,2,3,GTK_FILL,GTK_FILL,0,0);

   msh_no_orient_toggle=gtk_check_button_new_with_label("-no_orient");
   gtk_table_attach(GTK_TABLE(grid),msh_no_orient_toggle,1,2,3,4,GTK_FILL,GTK_FILL,0,0);
   msh_no_checks_toggle=gtk_check_button_new_with_label("-no_checks");
   gtk_table_attach(GTK_TABLE(grid),msh_no_checks_toggle,2,3,3,4,GTK_FILL,GTK_FILL,0,0);
   msh_stats_toggle=gtk_check_button_new_with_label("-stats");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(msh_stats_toggle),TRUE);
   gtk_table_attach(GTK_TABLE(grid),msh_stats_toggle,3,4,3,4,GTK_FILL,GTK_FILL,0,0);

   hbox=gtk_hbox_new(FALSE,12);
   gtk_box_pack_start(GTK_BOX(vbox),hbox,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Convert");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_msh_convert),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Show imported file");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_msh_show_imported),NULL);
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   btn=gtk_button_new_with_label("Close");
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_msh_close),NULL);
   gtk_box_pack_end(GTK_BOX(hbox),btn,FALSE,FALSE,0);

   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_box_pack_start(GTK_BOX(vbox),scr,TRUE,TRUE,0);
   msh_log_view=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(msh_log_view),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(msh_log_view),GTK_WRAP_WORD_CHAR);
   gtk_container_add(GTK_CONTAINER(scr),msh_log_view);

   gtk_widget_show_all(msh_dlg);
}



/* -------------------- NEC card builder for the internal editor -------------------- */

#define CB_MAX_FIELDS 20

typedef struct {
   const char *label;
   const char *mnemonic;
   const char *fields[CB_MAX_FIELDS];
   const char *help;
} CardDef;

static const CardDef nec4_geom_cards[] = {
   {"CE Comment end", "CE", {"Text",NULL}, "CE TEXT\nEnd of comment/title block."},
   {"CM Comment", "CM", {"Text",NULL}, "CM TEXT\nComment/documentation line."},
   {"PA Parameter definition", "PA", {"Name","Expression",NULL}, "PA NAME EXPRESSION\nGEFANS/NEC5-style parameter definition accepted by the editor preprocessor."},
   {"SY Symbol definition", "SY", {"Name=Expression",NULL}, "SY NAME=EXPRESSION\n4nec2-style symbol definition accepted by the editor preprocessor."},
   {"CW Catenary wire", "CW", {"Tag","Segs","X1","Y1","Z1","X2","Y2","Z2","Radius","ICAT","RHM","ZM",NULL}, "CW ITG NS X1 Y1 Z1 X2 Y2 Z2 RAD ICAT RHM ZM\nCatenary wire geometry."},
   {"GA Arc wire", "GA", {"Tag","Segs","Arc radius","Angle1","Angle2","Wire radius",NULL}, "GA ITG NS RADA ANG1 ANG2 RAD\nCircular wire arc."},
   {"GC Tapered wire continuation", "GC", {"IX","0","RDEL","RAD1","RAD2","DEL1","DEL2",NULL}, "GC IX 0 RDEL RAD1 RAD2 DEL1 DEL2\nContinuation data for a tapered GW wire."},
   {"GE Geometry end", "GE", {"Ground flag","Check flag",NULL}, "GE I1 I2\nEnd of geometry section and connection processing."},
   {"GF Read NGF", "GF", {"I1","Filename",NULL}, "GF I1 FILENAME\nRead a numerical Green's function file."},
   {"GH Helix/spiral", "GH", {"Tag","Segs","Turns/Spacing","Length","A1","B1","A2","B2","Radius",NULL}, "GH ITG NS S HL A1 B1 A2 B2 RAD\nHelix or spiral wire."},
   {"GM Move/rotate", "GM", {"I1","I2","ROX","ROY","ROZ","XS","YS","ZS","ITS",NULL}, "GM I1 I2 ROX ROY ROZ XS YS ZS ITS\nMove, rotate, or copy existing geometry."},
   {"GR Repeat structure", "GR", {"I1","I2",NULL}, "GR I1 I2\nGenerate cylindrical symmetry/repeated copies."},
   {"GS Scale", "GS", {"I1","I2","Scale",NULL}, "GS I1 I2 SCALE\nScale structure dimensions."},
   {"GW Wire", "GW", {"Tag","Segs","X1","Y1","Z1","X2","Y2","Z2","Radius",NULL}, "GW ITG NS X1 Y1 Z1 X2 Y2 Z2 RAD\nStraight wire."},
   {"GX Reflect", "GX", {"I1","I2",NULL}, "GX I1 I2\nReflect structure in coordinate planes."},
   {"MX Matrix memory", "MX", {"I1","I2","I3","I4",NULL}, "MX I1 I2 I3 I4\nMemory allocation/control for matrix storage."},
   {"SC Patch continuation", "SC", {"X4","Y4","Z4","X5","Y5","Z5","X6","Y6","Z6",NULL}, "SC X4 Y4 Z4 ...\nContinuation card for multiple patch surfaces."},
   {"SM Multiple patches", "SM", {"NX","NY","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3",NULL}, "SM NX NY X1 Y1 Z1 X2 Y2 Z2 X3 Y3 Z3\nGenerate multiple surface patches."},
   {"SP Surface patch", "SP", {"NS","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3","X4","Y4","Z4",NULL}, "SP NS X1 Y1 Z1 X2 Y2 Z2 X3 Y3 Z3 [X4 Y4 Z4]\nSingle surface patch."},
   {NULL,NULL,{NULL},NULL}
};

static const CardDef nec4_ctrl_cards[] = {
   {"CP Max coupling", "CP", {"I1","I2","I3","I4",NULL}, "CP I1 I2 I3 I4\nMaximum coupling calculation control."},
   {"EN End", "EN", {NULL}, "EN\nEnd of input deck."},
   {"EK Extended kernel", "EK", {NULL}, "EK\nEnable extended thin-wire kernel in NEC2-style decks."},
   {"EX Excitation", "EX", {"I1","I2","I3","I4","F1","F2",NULL}, "EX I1 I2 I3 I4 F1 F2\nExcitation/source card."},
   {"FR Frequency", "FR", {"I1","Nfreq","I3","I4","Fstart","Fstep",NULL}, "FR I1 NFRQ I3 I4 FSTART FSTEP\nFrequency sweep."},
   {"GD Ground constants", "GD", {"Screen radius","Wire radius","Distance","Conductivity",NULL}, "GD ...\nAdditional ground/radial-screen parameters."},
   {"GN Ground", "GN", {"Type","I2","I3","I4","Epsr","Sigma","F3","F4",NULL}, "GN TYPE ...\nGround definition."},
   {"IS Insulated wire", "IS", {"Tag","Seg1","Seg2","Epsr","Sigma","Radius","F4",NULL}, "IS ...\nInsulated wire sheath parameters."},
   {"JN Junction charge", "JN", {"I1","I2","I3","I4",NULL}, "JN ...\nJunction charge distribution output/control."},
   {"LD Loading", "LD", {"Type","Tag","Seg1","Seg2","ZLR","ZLI","ZLC",NULL}, "LD LDTYP LDTAG LDTAGF LDTAGT ZLR ZLI ZLC\nLoad or material definition."},
   {"LE Near E line", "LE", {"I1","Npts","I3","I4","X0","Y0","Z0","DX","DY","DZ",NULL}, "LE ...\nNear electric field along a line."},
   {"LH Near H line", "LH", {"I1","Npts","I3","I4","X0","Y0","Z0","DX","DY","DZ",NULL}, "LH ...\nNear magnetic field along a line."},
   {"NE Near electric field", "NE", {"I1","NX","NY","NZ","X0","Y0","Z0","DX","DY","DZ",NULL}, "NE I1 NX NY NZ X0 Y0 Z0 DX DY DZ\nNear electric-field sampling grid."},
   {"NH Near magnetic field", "NH", {"I1","NX","NY","NZ","X0","Y0","Z0","DX","DY","DZ",NULL}, "NH I1 NX NY NZ X0 Y0 Z0 DX DY DZ\nNear magnetic-field sampling grid."},
   {"NT Network", "NT", {"Tag1","Seg1","Tag2","Seg2","Y11R","Y11I","Y12R","Y12I","Y22R","Y22I",NULL}, "NT ...\nNon-radiating network connection."},
   {"NX Next structure", "NX", {NULL}, "NX\nEnd current run and begin next structure / next case."},
   {"PQ Print charge", "PQ", {"I1","I2","I3","I4",NULL}, "PQ I1 I2 I3 I4\nPrint charge control."},
   {"PS Print seg lengths", "PS", {"I1","I2","I3","I4",NULL}, "PS I1 I2 I3 I4\nPrint electrical lengths of segments."},
   {"PT Print currents", "PT", {"I1","I2","I3","I4",NULL}, "PT I1 I2 I3 I4\nPrint current control."},
   {"RP Radiation pattern", "RP", {"I1","Nth","Nph","I4","Th0","Ph0","Dth","Dph","R","GNOR",NULL}, "RP I1 NTH NPH I4 TH0 PH0 DTH DPH R GNOR\nRadiation pattern request."},
   {"TL Transmission line", "TL", {"Tag1","Seg1","Tag2","Seg2","Z0","Length","Y1R","Y1I","Y2R","Y2I",NULL}, "TL ...\nTransmission line card."},
   {"UM Upper medium", "UM", {"I1","I2","I3","I4","Epsr","Sigma","Height","F4",NULL}, "UM ...\nUpper medium definition/control card."},
   {"VC End caps", "VC", {"I1","I2","I3","I4","F1","F2",NULL}, "VC ...\nVoltage-source end-cap control."},
   {"WG Write NGF", "WG", {"I1","Filename",NULL}, "WG I1 FILENAME\nWrite numerical Green's function file."},
   {"XQ Execute", "XQ", {"I1",NULL}, "XQ I1\nExecute solution for the current input case."},
   {NULL,NULL,{NULL},NULL}
};

static const CardDef nec5_geom_cards[] = {
   {"CE Comment end", "CE", {"Text",NULL}, "CE TEXT\nEnd of comment/title block."},
   {"CM Comment", "CM", {"Text",NULL}, "CM TEXT\nComment/documentation line."},
   {"PA Parameter definition", "PA", {"Name","Expression",NULL}, "PA NAME EXPRESSION\nParameter definition."},
   {"CR Cylindrical rect mesh", "CR", {"Tag","Nphi","Nz","Radius","Phi1","Phi2","Z1","Z2",NULL}, "CR TAG NPHI NZ RADIUS PHI1 PHI2 Z1 Z2\nCylinder with rectangular patches."},
   {"CW Catenary wire", "CW", {"Tag","Segs","X1","Y1","Z1","X2","Y2","Z2","Radius","ICAT","RHM","ZM",NULL}, "CW ITG NS X1 Y1 Z1 X2 Y2 Z2 RAD ICAT RHM ZM\nCatenary wire."},
   {"CY Cylinder/cone/disk", "CY", {"Tag","Nphi","Nz","IALT","R1","R2","Phi1","Phi2","Z1","Z2",NULL}, "CY TAG NPHI NZ IALT R1 R2 PHI1 PHI2 Z1 Z2\nCylinder/cone/disk with triangular patches."},
   {"GA Arc wire", "GA", {"Tag","Segs","Arc radius","Angle1","Angle2","Wire radius",NULL}, "GA ITG NS RADA ANG1 ANG2 RAD\nCircular arc wire."},
   {"GC Tapered wire continuation", "GC", {"IX","0","RDEL","RAD1","RAD2","DEL1","DEL2",NULL}, "GC IX 0 RDEL RAD1 RAD2 DEL1 DEL2\nContinuation data for a tapered GW wire."},
   {"GE Geometry end", "GE", {"Ground flag","Check flag",NULL}, "GE I1 I2\nEnd of geometry section."},
   {"GH Helix/spiral", "GH", {"Tag","Segs","Turns","ZLen","HR1","HR2","WR1","WR2","ISPX",NULL}, "GH ITG NS TURNS ZLEN HR1 HR2 WR1 WR2 ISPX\nHelix or spiral wire."},
   {"GM Move/rotate", "GM", {"I1","I2","ROX","ROY","ROZ","XS","YS","ZS","ITS",NULL}, "GM I1 I2 ROX ROY ROZ XS YS ZS ITS\nMove/rotate/copy geometry."},
   {"GR Repeat", "GR", {"I1","I2",NULL}, "GR I1 I2\nGenerate cylindrical repeated structure."},
   {"GS Scale", "GS", {"I1","I2","Scale",NULL}, "GS I1 I2 SCALE\nScale structure dimensions."},
   {"GW Wire", "GW", {"Tag","Segs","X1","Y1","Z1","X2","Y2","Z2","Radius",NULL}, "GW ITG NS X1 Y1 Z1 X2 Y2 Z2 RAD\nStraight wire geometry."},
   {"GX Reflect", "GX", {"I1","I2",NULL}, "GX I1 I2\nReflect/symmetry geometry card."},
   {"NL NEC5 mesh file", "NL", {"Filename",NULL}, "NL FILENAME\nExternal NEC5 node/element mesh."},
   {"QP Quadrilateral plate", "QP", {"Tag","N1","N2","IALT","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3","X4","Y4","Z4",NULL}, "QP TAG N1 N2 IALT X1 Y1 Z1 X2 Y2 Z2 X3 Y3 Z3 X4 Y4 Z4\nQuadrilateral plate."},
   {"RP Rectangular plate", "RP", {"Tag","N1","N2","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3",NULL}, "RP TAG N1 N2 X1 Y1 Z1 X2 Y2 Z2 X3 Y3 Z3\nRectangular plate with rectangular patches."},
   {"SP Sphere", "SP", {"Tag","Ntheta","Nphi","IALT","Radius","Theta1","Theta2","Phi1","Phi2",NULL}, "SP ITAG NTH NPH IALT RAD TH1 TH2 PH1 PH2\nSpherical surface with triangular patches."},
   {"ST Surface transition", "ST", {"Tag","N1","N2","IALT","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3","X4","Y4","Z4",NULL}, "ST TAG N1 N2 IALT ...\nSurface edge transition strip."},
   {"SX Symmetry off", "SX", {NULL}, "SX\nTurn off symmetry after geometry generation."},
   {"TL Tolerances", "TL", {"I1","I2","I3","I4","Tol1","Tol2","Tol3","Tol4",NULL}, "TL ...\nSet geometry/connection tolerances."},
   {"SC Patch continuation", "SC", {"X4","Y4","Z4","X5","Y5","Z5","X6","Y6","Z6",NULL}, "SC ...\nLegacy NEC surface-patch continuation."},
   {"SM Multiple patches", "SM", {"NX","NY","X1","Y1","Z1","X2","Y2","Z2","X3","Y3","Z3",NULL}, "SM ...\nLegacy NEC multiple patch surface."},
   {NULL,NULL,{NULL},NULL}
};

static const CardDef nec5_ctrl_cards[] = {
   {"EN End", "EN", {NULL}, "EN\nEnd of input deck."},
   {"EX Excitation", "EX", {"I1","I2","I3","I4","F1","F2",NULL}, "EX I1 I2 I3 I4 F1 F2\nNEC5 excitation."},
   {"FR Frequency", "FR", {"I1","Nfreq","I3","I4","Fstart","Fstep",NULL}, "FR I1 NFRQ I3 I4 FSTART FSTEP\nFrequency sweep."},
   {"GD Ground constants", "GD", {"I1","I2","I3","I4","F1","F2","F3","F4",NULL}, "GD ...\nMININEC/additional ground model parameters."},
   {"GN Ground", "GN", {"Type","I2","I3","I4","Epsr","Sigma","F3","F4",NULL}, "GN TYPE ...\nGround definition."},
   {"LD Loading", "LD", {"Type","Tag","From","To","ZLR","ZLI","ZLC",NULL}, "LD LDTYP LDTAG LDTAGF LDTAGT ZLR ZLI ZLC\nLoading/material card."},
   {"LE Near E line", "LE", {"I1","Npts","I3","I4","X0","Y0","Z0","DX","DY","DZ",NULL}, "LE ...\nNear electric field along a line."},
   {"LH Near H line", "LH", {"I1","Npts","I3","I4","X0","Y0","Z0","DX","DY","DZ",NULL}, "LH ...\nNear magnetic field along a line."},
   {"NE Near electric field", "NE", {"I1","NX","NY","NZ","X0","Y0","Z0","DX","DY","DZ",NULL}, "NE I1 NX NY NZ X0 Y0 Z0 DX DY DZ\nNear electric-field sampling grid."},
   {"NH Near magnetic field", "NH", {"I1","NX","NY","NZ","X0","Y0","Z0","DX","DY","DZ",NULL}, "NH I1 NX NY NZ X0 Y0 Z0 DX DY DZ\nNear magnetic-field sampling grid."},
   {"NT Network", "NT", {"Tag1","End1","Tag2","End2","Y11R","Y11I","Y12R","Y12I","Y22R","Y22I",NULL}, "NT ...\nNon-radiating network connection."},
   {"NX Next structure", "NX", {NULL}, "NX\nEnd current run and begin next structure / next case."},
   {"PQ Print charge", "PQ", {"I1","I2","I3","I4",NULL}, "PQ I1 I2 I3 I4\nPrint charge on elements."},
   {"PT Print currents", "PT", {"I1","I2","I3","I4",NULL}, "PT I1 I2 I3 I4\nPrint current on elements."},
   {"RP Radiation pattern", "RP", {"I1","Nth","Nph","I4","Th0","Ph0","Dth","Dph","R","GNOR",NULL}, "RP I1 NTH NPH I4 TH0 PH0 DTH DPH R GNOR\nRadiation pattern request."},
   {"TL Transmission line", "TL", {"Tag1","End1","Tag2","End2","Z0","Length","Y1R","Y1I","Y2R","Y2I",NULL}, "TL ...\nTransmission line card."},
   {"UM Upper medium", "UM", {"I1","I2","I3","I4","Epsr","Sigma","Height","F4",NULL}, "UM ...\nUpper/infinite medium parameters."},
   {"XQ Execute", "XQ", {"I1",NULL}, "XQ I1\nExecute solution for the current input case."},
   {NULL,NULL,{NULL},NULL}
};

static GtkWidget *cb_nec4_radio=NULL, *cb_nec5_radio=NULL;
static GtkWidget *cb_geom_combo=NULL, *cb_ctrl_combo=NULL;
static GtkWidget *cb_geom_fields_box=NULL, *cb_ctrl_fields_box=NULL;
static GtkWidget *cb_geom_entries[CB_MAX_FIELDS];
static GtkWidget *cb_ctrl_entries[CB_MAX_FIELDS];
static int cb_geom_nfields=0, cb_ctrl_nfields=0;
static const CardDef *cb_geom_current=NULL, *cb_ctrl_current=NULL;

static const CardDef *card_builder_list(int is_geom)
{
   int is_nec5 = cb_nec5_radio && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cb_nec5_radio));
   if (is_nec5) return is_geom ? nec5_geom_cards : nec5_ctrl_cards;
   return is_geom ? nec4_geom_cards : nec4_ctrl_cards;
}

static void clear_container_children(GtkWidget *box)
{
   GList *children,*l;
   if (!box) return;
   children=gtk_container_get_children(GTK_CONTAINER(box));
   for (l=children;l;l=l->next) gtk_widget_destroy(GTK_WIDGET(l->data));
   g_list_free(children);
}

static void card_builder_rebuild_fields(int is_geom)
{
   GtkWidget *box=is_geom ? cb_geom_fields_box : cb_ctrl_fields_box;
   GtkWidget **entries=is_geom ? cb_geom_entries : cb_ctrl_entries;
   int *nfields=is_geom ? &cb_geom_nfields : &cb_ctrl_nfields;
   const CardDef **curp=is_geom ? &cb_geom_current : &cb_ctrl_current;
   const CardDef *list=card_builder_list(is_geom);
   GtkWidget *lbl,*entry;
   int idx=0,i;

   if (is_geom && cb_geom_combo) idx=gtk_combo_box_get_active(GTK_COMBO_BOX(cb_geom_combo));
   if (!is_geom && cb_ctrl_combo) idx=gtk_combo_box_get_active(GTK_COMBO_BOX(cb_ctrl_combo));
   if (idx<0) idx=0;
   *curp = list + idx;
   if (!(*curp)->mnemonic) *curp = list;

   clear_container_children(box);
   for (i=0;i<CB_MAX_FIELDS;i++) entries[i]=NULL;
   *nfields=0;

   for (i=0; i<CB_MAX_FIELDS && (*curp)->fields[i]; i++) {
      lbl=gtk_label_new((*curp)->fields[i]);
      gtk_misc_set_alignment(GTK_MISC(lbl),0.0,0.5);
      gtk_box_pack_start(GTK_BOX(box),lbl,FALSE,FALSE,2);
      gtk_widget_show(lbl);
      entry=gtk_entry_new();
      gtk_entry_set_width_chars(GTK_ENTRY(entry),7);
      gtk_box_pack_start(GTK_BOX(box),entry,FALSE,FALSE,2);
      gtk_widget_show(entry);
      entries[i]=entry;
      (*nfields)++;
   }
   if (*nfields==0) {
      lbl=gtk_label_new("(no fields)");
      gtk_box_pack_start(GTK_BOX(box),lbl,FALSE,FALSE,2);
      gtk_widget_show(lbl);
   }
}

static void card_builder_populate_combo(GtkWidget *combo,int is_geom)
{
   const CardDef *list=card_builder_list(is_geom);
   int i;
   if (!combo) return;
   while (1) {
      GtkTreeModel *model=gtk_combo_box_get_model(GTK_COMBO_BOX(combo));
      GtkTreeIter iter;
      if (!gtk_tree_model_get_iter_first(model,&iter)) break;
      gtk_combo_box_remove_text(GTK_COMBO_BOX(combo),0);
   }
   for (i=0; list[i].label; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(combo),list[i].label);
   gtk_combo_box_set_active(GTK_COMBO_BOX(combo),0);
}

static void card_builder_refresh_all(void)
{
   card_builder_populate_combo(cb_geom_combo,1);
   card_builder_populate_combo(cb_ctrl_combo,0);
   card_builder_rebuild_fields(1);
   card_builder_rebuild_fields(0);
}

static void card_builder_version_toggled(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   if (cb_nec5_radio && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cb_nec5_radio)))
      card_builder_refresh_all();
   else if (cb_nec4_radio && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cb_nec4_radio)))
      card_builder_refresh_all();
}

static void card_builder_combo_changed(GtkWidget *w,gpointer data)
{
   int is_geom=(data!=NULL);
   (void)w;
   card_builder_rebuild_fields(is_geom);
}

static char *card_builder_line(int is_geom)
{
   const CardDef *cd=is_geom ? cb_geom_current : cb_ctrl_current;
   GtkWidget **entries=is_geom ? cb_geom_entries : cb_ctrl_entries;
   int n=is_geom ? cb_geom_nfields : cb_ctrl_nfields;
   GString *gs;
   const char *t;
   int i;
   if (!cd || !cd->mnemonic) return NULL;
   gs=g_string_new(cd->mnemonic);
   for (i=0;i<n;i++) {
      t=gtk_entry_get_text(GTK_ENTRY(entries[i]));
      if (t && *t) {
         g_string_append_c(gs,' ');
         g_string_append(gs,t);
      }
   }
   g_string_append_c(gs,'\n');
   return g_string_free(gs,FALSE);
}

static const char *card_field_hint(const char *name)
{
   if (!name) return "";
   if (!strcmp(name,"Tag")) return "NEC tag number used to identify the wire/surface/group.";
   if (!strcmp(name,"Segs")) return "Number of wire segments.";
   if (!strcmp(name,"X1")) return "X coordinate of point 1.";
   if (!strcmp(name,"Y1")) return "Y coordinate of point 1.";
   if (!strcmp(name,"Z1")) return "Z coordinate of point 1.";
   if (!strcmp(name,"X2")) return "X coordinate of point 2.";
   if (!strcmp(name,"Y2")) return "Y coordinate of point 2.";
   if (!strcmp(name,"Z2")) return "Z coordinate of point 2.";
   if (!strcmp(name,"X3")) return "X coordinate of point 3.";
   if (!strcmp(name,"Y3")) return "Y coordinate of point 3.";
   if (!strcmp(name,"Z3")) return "Z coordinate of point 3.";
   if (!strcmp(name,"X4")) return "X coordinate of point 4.";
   if (!strcmp(name,"Y4")) return "Y coordinate of point 4.";
   if (!strcmp(name,"Z4")) return "Z coordinate of point 4.";
   if (!strcmp(name,"Radius")) return "Wire radius or geometric radius, depending on the card.";
   if (!strcmp(name,"Wire radius")) return "Radius of the generated wire.";
   if (!strcmp(name,"Type")) return "Card-specific type selector.";
   if (!strcmp(name,"From")) return "First segment/end/element in the selected range.";
   if (!strcmp(name,"To")) return "Last segment/end/element in the selected range.";
   if (!strcmp(name,"Tag1")) return "Tag of the first wire/element endpoint.";
   if (!strcmp(name,"Tag2")) return "Tag of the second wire/element endpoint.";
   if (!strcmp(name,"Seg1")) return "Segment number at endpoint 1.";
   if (!strcmp(name,"Seg2")) return "Segment number at endpoint 2.";
   if (!strcmp(name,"ZLR")) return "Real part of load impedance or material parameter.";
   if (!strcmp(name,"ZLI")) return "Imaginary/inductive part of load impedance or material parameter.";
   if (!strcmp(name,"ZLC")) return "Capacitive/material parameter field, depending on load type.";
   if (!strcmp(name,"Fstart")) return "Start frequency in MHz.";
   if (!strcmp(name,"Fstep")) return "Frequency step in MHz.";
   if (!strcmp(name,"Nfreq")) return "Number of frequency points.";
   if (!strcmp(name,"Nth")) return "Number of theta samples.";
   if (!strcmp(name,"Nph")) return "Number of phi samples.";
   if (!strcmp(name,"Th0")) return "Starting theta angle in degrees.";
   if (!strcmp(name,"Ph0")) return "Starting phi angle in degrees.";
   if (!strcmp(name,"Dth")) return "Theta increment in degrees.";
   if (!strcmp(name,"Dph")) return "Phi increment in degrees.";
   if (!strcmp(name,"Filename")) return "External file name referenced by the card.";
   if (!strcmp(name,"IALT")) return "Alternate meshing/orientation mode selector.";
   if (!strcmp(name,"Phi1")) return "Starting azimuth angle in degrees.";
   if (!strcmp(name,"Phi2")) return "Ending azimuth angle in degrees.";
   if (!strcmp(name,"Zmin")) return "Lower Z coordinate/limit.";
   if (!strcmp(name,"Zmax")) return "Upper Z coordinate/limit.";
   return "Card-specific field; see the NEC manual for details.";
}

static char *card_builder_help_text(int is_geom)
{
   const CardDef *cd=is_geom ? cb_geom_current : cb_ctrl_current;
   int n=is_geom ? cb_geom_nfields : cb_ctrl_nfields;
   GString *gs;
   const char *manual_help;
   int is_nec5,i;

   if (!cd) return strdup("No embedded help available yet.");

   is_nec5 = cb_nec5_radio && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(cb_nec5_radio));
   manual_help = nec_card_help_lookup(cd->mnemonic,is_nec5,is_geom);
   if (manual_help && *manual_help) return strdup(manual_help);

   gs=g_string_new("");
   g_string_append_printf(gs,"%s\n\n%s\n",cd->label ? cd->label : "NEC card",cd->help ? cd->help : "");
   if (n>0) g_string_append(gs,"\nFields:\n");
   for (i=0;i<n;i++)
      g_string_append_printf(gs,"  %s: %s\n",cd->fields[i],card_field_hint(cd->fields[i]));
   return g_string_free(gs,FALSE);
}


static int card_builder_iter_line_is_blank(GtkTextIter *line_start)
{
   GtkTextIter p, end;
   gunichar ch;

   if (!line_start) return 1;
   p=*line_start;
   end=*line_start;
   gtk_text_iter_forward_to_line_end(&end);

   while (!gtk_text_iter_equal(&p,&end)) {
      ch=gtk_text_iter_get_char(&p);
      if (ch!=' ' && ch!='\t' && ch!='\r') return 0;
      if (!gtk_text_iter_forward_char(&p)) break;
   }
   return 1;
}

static char *card_builder_clean_line_dup(const char *line)
{
   char *out;
   size_t n;

   if (!line) return NULL;
   out=g_strdup(line);
   if (!out) return NULL;
   n=strlen(out);
   while (n>0 && (out[n-1]=='\n' || out[n-1]=='\r')) out[--n]='\0';
   return out;
}

static void card_builder_insert_line(int is_geom,const char *line)
{
   GtkTextBuffer *buf;
   GtkTextIter insert_iter, pos, del_end, start_iter;
   GtkTextMark *mark;
   char *clean=NULL, *ins=NULL;
   gint off;

   (void)is_geom;
   if (!edit_text_view || !line) return;

   clean=card_builder_clean_line_dup(line);
   if (!clean || !*clean) {
      if (clean) g_free(clean);
      return;
   }

   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(edit_text_view));

   /* Add must place the generated card on the physical line immediately after
      the line containing the text cursor.  Do not reuse GtkTextIters after a
      delete: GTK invalidates them, and that was the reason the previous blank
      line removal was not reliable. */
   mark=gtk_text_buffer_get_insert(buf);
   gtk_text_buffer_get_iter_at_mark(buf,&insert_iter,mark);

   pos=insert_iter;
   if (gtk_text_iter_forward_line(&pos)) {
      /* We are now at the start of the next line.  Consume empty spacer lines
         at this exact insertion point so the new card becomes the next visible
         line after the cursor line, not the line after a blank row. */
      while (!gtk_text_iter_is_end(&pos) && card_builder_iter_line_is_blank(&pos)) {
         off=gtk_text_iter_get_offset(&pos);
         del_end=pos;
         if (!gtk_text_iter_forward_line(&del_end)) break;
         gtk_text_buffer_delete(buf,&pos,&del_end);
         gtk_text_buffer_get_iter_at_offset(buf,&pos,off);
      }

      ins=g_strdup_printf("%s\n",clean);
      gtk_text_buffer_insert(buf,&pos,ins,-1);
      g_free(ins);
      g_free(clean);
      return;
   }

   /* Cursor is on the final buffer line.  Insert the generated card as the next
      line, adding exactly one separator newline only when the final line already
      contains text. */
   pos=insert_iter;
   gtk_text_iter_forward_to_line_end(&pos);
   gtk_text_buffer_get_start_iter(buf,&start_iter);
   if (!gtk_text_iter_equal(&pos,&start_iter) && !gtk_text_iter_starts_line(&pos))
      ins=g_strdup_printf("\n%s\n",clean);
   else
      ins=g_strdup_printf("%s\n",clean);
   gtk_text_buffer_insert(buf,&pos,ins,-1);
   g_free(ins);
   g_free(clean);
}

static void card_builder_add_cb(GtkWidget *w,gpointer data)
{
   int is_geom=(data!=NULL);
   char *line=card_builder_line(is_geom);
   (void)w;
   if (!line) return;
   card_builder_insert_line(is_geom,line);
   g_free(line);
}

static void card_builder_help_cb(GtkWidget *w,gpointer data)
{
   int is_geom=(data!=NULL);
   const CardDef *cd=is_geom ? cb_geom_current : cb_ctrl_current;
   GtkWidget *dlg,*scr,*tv,*area;
   GtkTextBuffer *buf;
   char *help;
   (void)w;
   if (!cd) return;

   help=card_builder_help_text(is_geom);

   /* Use a normal scrollable dialog instead of GtkMessageDialog.  On Win32/GTK2
      long message dialogs can size badly or appear behind the editor, making the
      card Help buttons look broken.  Also note that card_builder_help_text()
      returns GLib-allocated memory from g_string_free(), so it must be released
      with g_free(), not free(). */
   dlg=gtk_dialog_new_with_buttons(cd->label ? cd->label : "NEC card help",
      edit_win ? GTK_WINDOW(edit_win) : NULL,
      GTK_DIALOG_DESTROY_WITH_PARENT,
      GTK_STOCK_CLOSE,GTK_RESPONSE_CLOSE,
      NULL);
   gtk_window_set_default_size(GTK_WINDOW(dlg),560,420);
   gtk_window_set_position(GTK_WINDOW(dlg),GTK_WIN_POS_CENTER_ON_PARENT);

   area=GTK_DIALOG(dlg)->vbox;
   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_box_pack_start(GTK_BOX(area),scr,TRUE,TRUE,8);

   tv=gtk_text_view_new();
   gtk_text_view_set_editable(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(tv),FALSE);
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv),GTK_WRAP_WORD_CHAR);
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
   gtk_text_buffer_set_text(buf,help,-1);
   gtk_container_add(GTK_CONTAINER(scr),tv);

   gtk_widget_show(tv);
   gtk_widget_show(scr);
   g_free(help);

   g_signal_connect(G_OBJECT(dlg),"response",G_CALLBACK(gtk_widget_destroy),NULL);
   gtk_widget_show_all(dlg);
}

static GtkWidget *card_builder_make_row(const char *title,int is_geom)
{
   GtkWidget *hbox,*lbl,*combo,*fields,*btn;
   hbox=gtk_hbox_new(FALSE,4);
   lbl=gtk_label_new(title);
   gtk_misc_set_alignment(GTK_MISC(lbl),0.0,0.5);
   gtk_box_pack_start(GTK_BOX(hbox),lbl,FALSE,FALSE,2);
   gtk_widget_show(lbl);

   combo=gtk_combo_box_new_text();
   gtk_box_pack_start(GTK_BOX(hbox),combo,FALSE,FALSE,2);
   gtk_widget_show(combo);
   if (is_geom) cb_geom_combo=combo; else cb_ctrl_combo=combo;

   fields=gtk_hbox_new(FALSE,2);
   gtk_box_pack_start(GTK_BOX(hbox),fields,TRUE,TRUE,2);
   gtk_widget_show(fields);
   if (is_geom) cb_geom_fields_box=fields; else cb_ctrl_fields_box=fields;

   btn=gtk_button_new_with_label("Add");
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,2);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(card_builder_add_cb),is_geom ? (gpointer)1 : NULL);
   gtk_widget_show(btn);

   btn=gtk_button_new_with_label("Help");
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,2);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(card_builder_help_cb),is_geom ? (gpointer)1 : NULL);
   gtk_widget_show(btn);

   gtk_signal_connect(GTK_OBJECT(combo),"changed",GTK_SIGNAL_FUNC(card_builder_combo_changed),is_geom ? (gpointer)1 : NULL);
   return hbox;
}

static GtkWidget *card_builder_make_panel(void)
{
   GtkWidget *frame,*vbox,*hbox,*row;
   frame=gtk_frame_new("NEC card builder");
   vbox=gtk_vbox_new(FALSE,4);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),4);
   gtk_container_add(GTK_CONTAINER(frame),vbox);

   hbox=gtk_hbox_new(FALSE,8);
   gtk_box_pack_start(GTK_BOX(vbox),hbox,FALSE,FALSE,0);
   cb_nec4_radio=gtk_radio_button_new_with_label(NULL,"NEC4");
   cb_nec5_radio=gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(cb_nec4_radio),"NEC5");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(cb_nec5_radio),TRUE);
   gtk_box_pack_start(GTK_BOX(hbox),cb_nec4_radio,FALSE,FALSE,0); gtk_widget_show(cb_nec4_radio);
   gtk_box_pack_start(GTK_BOX(hbox),cb_nec5_radio,FALSE,FALSE,0); gtk_widget_show(cb_nec5_radio);
   gtk_signal_connect(GTK_OBJECT(cb_nec4_radio),"toggled",GTK_SIGNAL_FUNC(card_builder_version_toggled),NULL);
   gtk_signal_connect(GTK_OBJECT(cb_nec5_radio),"toggled",GTK_SIGNAL_FUNC(card_builder_version_toggled),NULL);
   gtk_widget_show(hbox);

   row=card_builder_make_row("Geometry cards:",1);
   gtk_box_pack_start(GTK_BOX(vbox),row,FALSE,FALSE,0); gtk_widget_show(row);
   row=card_builder_make_row("Control cards:",0);
   gtk_box_pack_start(GTK_BOX(vbox),row,FALSE,FALSE,0); gtk_widget_show(row);

   gtk_widget_show(vbox);
   card_builder_refresh_all();
   return frame;
}

/* -------------------- internal NEC file editor ---------------------------------------- */

static void edit_set_status(const char *msg)
{
   if (edit_file_label)
      gtk_label_set_text(GTK_LABEL(edit_file_label), msg ? msg : "");
}

static int edit_load_file(const char *filename)
{
   gchar *contents=NULL;
   gsize len=0;
   GError *err=NULL;
   GtkTextBuffer *buf;
   char *status;

   if (!filename || !*filename || !edit_text_view) return 0;
   if (!g_file_get_contents(filename,&contents,&len,&err)) {
      status=mymalloc(strlen(filename)+128+(err && err->message ? strlen(err->message) : 0));
      sprintf(status,"Cannot load: %s%s%s",filename,(err && err->message)?" - ":"",(err && err->message)?err->message:"");
      edit_set_status(status);
      free(status);
      if (err) g_error_free(err);
      return 0;
   }

   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(edit_text_view));
   gtk_text_buffer_set_text(buf,contents,(gint)len);
   g_free(contents);

   if (edit_filename) free(edit_filename);
   edit_filename=mymalloc(strlen(filename)+1);
   strcpy(edit_filename,filename);

   status=mymalloc(strlen(filename)+32);
   sprintf(status,"Editing: %s",filename);
   edit_set_status(status);
   free(status);
   return 1;
}

static void refresh_loaded_view_after_edit(const char *necfile)
{
   if (!necfile || !*necfile) return;

   /* Reload through the same full path used by File->Open / New Design.
      The previous v0.2m tried to call reread() directly when editing the
      currently-loaded file, but that did not restore all view state reliably
      and could leave the main geometry window empty.  This function is called
      from g_idle_add(), i.e. after the editor button callback has returned, so
      rebuilding the selected-file state here is safe. */
   load_selected_files(necfile,NULL); update_all_window_titles(); refresh_swap_controls();

   update_peel_row_visibility();
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (gdraw1) gtk_widget_queue_draw(gdraw1);
   if (gdraw2) gtk_widget_queue_draw(gdraw2);
   if (gdraw3) gtk_widget_queue_draw(gdraw3);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);
}

static gboolean edit_reload_view_idle(gpointer data)
{
   char *fname=(char *)data;
   refresh_loaded_view_after_edit(fname);
   edit_set_status("Saved and reloaded current NEC file in GEFANS view.");
   free(fname);
   return FALSE;
}

static int edit_last_save_ok=0;

#ifdef _WIN32
static int write_text_file_crlf_win32(const char *filename,const gchar *txt,GError **err)
{
   FILE *f;
   const unsigned char *p;
   int failed=0;

   if (!filename || !txt) return 0;

   /* Write Windows-friendly text explicitly.  We keep binary mode to avoid
      the GLib/Win32 atomic-replace permission trap on currently-loaded NEC
      decks, but normalize any LF/CRLF/CR endings to CRLF so 4nec2 and older
      Windows tools do not report Unix-format .nec files. */
   f=fopen(filename,"wb");
   if (!f) {
      g_set_error(err,G_FILE_ERROR,g_file_error_from_errno(errno),"Cannot open '%s' for writing: %s",filename,g_strerror(errno));
      return 0;
   }

   p=(const unsigned char *)txt;
   while (*p && !failed) {
      if (*p=='\r') {
         if (p[1]=='\n') p++;
         failed = (fputc('\r',f)==EOF || fputc('\n',f)==EOF);
      } else if (*p=='\n') {
         failed = (fputc('\r',f)==EOF || fputc('\n',f)==EOF);
      } else {
         failed = (fputc(*p,f)==EOF);
      }
      p++;
   }

   if (failed) {
      int e=errno ? errno : EIO;
      fclose(f);
      g_set_error(err,G_FILE_ERROR,g_file_error_from_errno(e),"Cannot write '%s': %s",filename,g_strerror(e));
      return 0;
   }
   if (fclose(f)!=0) {
      int e=errno ? errno : EIO;
      g_set_error(err,G_FILE_ERROR,g_file_error_from_errno(e),"Cannot close '%s' after writing: %s",filename,g_strerror(e));
      return 0;
   }
   return 1;
}
#endif

static int edit_write_file_contents(const char *filename,const gchar *txt,GError **err)
{
#ifdef _WIN32
   return write_text_file_crlf_win32(filename,txt,err);
#else
   return g_file_set_contents(filename,txt,-1,err) ? 1 : 0;
#endif
}

static void edit_save_cb(GtkWidget *w,gpointer data)
{
   GtkTextBuffer *buf;
   GtkTextIter start,end;
   gchar *txt;
   GError *err=NULL;
   char *status;

   (void)w; (void)data;
   edit_last_save_ok=0;
   if (!edit_text_view || !edit_filename) return;
   buf=gtk_text_view_get_buffer(GTK_TEXT_VIEW(edit_text_view));
   gtk_text_buffer_get_bounds(buf,&start,&end);
   txt=gtk_text_buffer_get_text(buf,&start,&end,FALSE);

   if (!edit_write_file_contents(edit_filename,txt,&err)) {
      status=mymalloc(strlen(edit_filename)+128+(err && err->message ? strlen(err->message) : 0));
      sprintf(status,"Cannot save: %s%s%s",edit_filename,(err && err->message)?" - ":"",(err && err->message)?err->message:"");
      edit_set_status(status);
      free(status);
      if (err) g_error_free(err);
   } else {
      edit_last_save_ok=1;
      status=mymalloc(strlen(edit_filename)+32);
      sprintf(status,"Saved: %s",edit_filename);
      edit_set_status(status);
      free(status);
   }
   g_free(txt);
}

static void edit_reload_view_cb(GtkWidget *w,gpointer data)
{
   char *fname=NULL;
   (void)w; (void)data;
   edit_save_cb(NULL,NULL);
   if (!edit_last_save_ok) return;
   if (edit_filename) {
      fname=mymalloc(strlen(edit_filename)+1);
      strcpy(fname,edit_filename);
      /* Defer the actual reload until after this button callback returns.
         This avoids re-entering redraw/menu code while GTK is still handling
         the editor button event, which was causing the g_object_ref assertion
         and the second-click crash. */
      g_idle_add(edit_reload_view_idle, fname);
   }
}

static void edit_close_cb(GtkWidget *w,gpointer data)
{
   (void)w; (void)data;
   if (edit_win) gtk_widget_destroy(edit_win);
   edit_win=NULL;
   edit_text_view=NULL;
   edit_file_label=NULL;
}

static gint edit_delete_cb(GtkWidget *w,GdkEvent *event,gpointer data)
{
   (void)w; (void)event; (void)data;
   edit_win=NULL;
   edit_text_view=NULL;
   edit_file_label=NULL;
   return FALSE;
}


static char *ensure_nec_extension(const char *filename)
{
   char *out;
   const char *base,*dot,*slash1,*slash2;

   if (!filename || !*filename) return NULL;
   slash1=strrchr(filename,'/');
   slash2=strrchr(filename,'\\');
   base=filename;
   if (slash1 && slash1+1>base) base=slash1+1;
   if (slash2 && slash2+1>base) base=slash2+1;
   dot=strrchr(base,'.');
   if (dot) {
      out=mymalloc(strlen(filename)+1);
      strcpy(out,filename);
   } else {
      out=mymalloc(strlen(filename)+5);
      sprintf(out,"%s.nec",filename);
   }
   return out;
}

static void cmd_new_design(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *dlg,*msg;
   char *chosen=NULL,*necfile=NULL;
   GError *err=NULL;
   const char *skeleton="CM New GEFANS design\nCE\nGE 0\nEN\n";

   (void)w; (void)dummy;

   dlg=gtk_file_chooser_dialog_new("New NEC design", win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_FILE_CHOOSER_ACTION_SAVE,
      GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
      GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT,
      NULL);
   gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg),TRUE);
   gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg),"new_design.nec");

   if (gtk_dialog_run(GTK_DIALOG(dlg))==GTK_RESPONSE_ACCEPT)
      chosen=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
   gtk_widget_destroy(dlg);
   if (!chosen) return;

   necfile=ensure_nec_extension(chosen);
   g_free(chosen);
   if (!necfile) return;

   if (!edit_write_file_contents(necfile,skeleton,&err)) {
      msg=gtk_message_dialog_new(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_DIALOG_MODAL,
         GTK_MESSAGE_ERROR,GTK_BUTTONS_OK,"Cannot create NEC file:\n%s%s%s",necfile,
         (err && err->message)?"\n":"",(err && err->message)?err->message:"");
      gtk_dialog_run(GTK_DIALOG(msg));
      gtk_widget_destroy(msg);
      if (err) g_error_free(err);
      free(necfile);
      return;
   }

   load_selected_files(necfile,NULL); update_all_window_titles(); refresh_swap_controls();
   update_peel_row_visibility();
   /* Do not force gtk_option_menu_set_history() here.  During editor-driven
      reloads this can race with the old GTK option-menu internals and trigger
      a GLib g_object_ref assertion/segfault.  The geometry state is already
      updated by load_selected_files(); the menu widget will refresh on normal
      user interaction. */
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (win2_widget) gtk_widget_hide(win2_widget);
   if (win3_widget) gtk_widget_hide(win3_widget);
   if (gdraw1 && gdraw1->window) redraw_main_window();
   if (gdraw1) gtk_widget_grab_focus(gdraw1);

   cmd_edit_nec_file(NULL,NULL);
   free(necfile);
}

static void cmd_edit_nec_file(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *vbox,*hbox,*scr,*btn;

   (void)w; (void)dummy;

   if (!inputfilename || !*inputfilename) {
      GtkWidget *dlg=gtk_message_dialog_new(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_DIALOG_MODAL,GTK_MESSAGE_INFO,GTK_BUTTONS_OK,
         "No NEC input file is currently loaded. Use File -> New design to create a blank NEC deck first.");
      gtk_dialog_run(GTK_DIALOG(dlg));
      gtk_widget_destroy(dlg);
      return;
   }

   if (edit_win) {
      gtk_window_present(GTK_WINDOW(edit_win));
      edit_load_file(inputfilename);
      return;
   }

   edit_win=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(edit_win),"GEFANS " VERSION " NEC file editor");
   gtk_window_set_default_size(GTK_WINDOW(edit_win),800,600);
   gtk_signal_connect(GTK_OBJECT(edit_win),"delete_event",GTK_SIGNAL_FUNC(edit_delete_cb),NULL);

   vbox=gtk_vbox_new(FALSE,4);
   gtk_container_set_border_width(GTK_CONTAINER(vbox),6);
   gtk_container_add(GTK_CONTAINER(edit_win),vbox);

   {
      GtkWidget *builder=card_builder_make_panel();
      gtk_box_pack_start(GTK_BOX(vbox),builder,FALSE,FALSE,0);
      gtk_widget_show(builder);
   }

   edit_file_label=gtk_label_new("");
   gtk_misc_set_alignment(GTK_MISC(edit_file_label),0,0.5);
   gtk_box_pack_start(GTK_BOX(vbox),edit_file_label,FALSE,FALSE,0);
   gtk_widget_show(edit_file_label);

   scr=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scr),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
   gtk_box_pack_start(GTK_BOX(vbox),scr,TRUE,TRUE,0);
   gtk_widget_show(scr);

   edit_text_view=gtk_text_view_new();
   gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(edit_text_view),GTK_WRAP_NONE);
   gtk_text_view_set_editable(GTK_TEXT_VIEW(edit_text_view),TRUE);
   gtk_container_add(GTK_CONTAINER(scr),edit_text_view);
   gtk_widget_show(edit_text_view);

   hbox=gtk_hbox_new(FALSE,6);
   gtk_box_pack_start(GTK_BOX(vbox),hbox,FALSE,FALSE,0);
   gtk_widget_show(hbox);

   btn=gtk_button_new_with_label("Save");
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(edit_save_cb),NULL);
   gtk_widget_show(btn);

   btn=gtk_button_new_with_label("Save and Reload View");
   gtk_box_pack_start(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(edit_reload_view_cb),NULL);
   gtk_widget_show(btn);

   btn=gtk_button_new_with_label("Help");
   gtk_box_pack_end(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(cmd_help_editor_window),NULL);
   gtk_widget_show(btn);

   btn=gtk_button_new_with_label("Close");
   gtk_box_pack_end(GTK_BOX(hbox),btn,FALSE,FALSE,0);
   gtk_signal_connect(GTK_OBJECT(btn),"clicked",GTK_SIGNAL_FUNC(edit_close_cb),NULL);
   gtk_widget_show(btn);

   gtk_widget_show(vbox);
   gtk_widget_show(edit_win);
   edit_load_file(inputfilename);
}


static char *path_dirname_dup(const char *path)
{
   char *out,*s1,*s2,*sep;
   if (!path || !*path) return NULL;
   out=mymalloc(strlen(path)+1);
   strcpy(out,path);
   s1=strrchr(out,'/');
   s2=strrchr(out,'\\');
   sep = (s1 && s2) ? ((s1>s2)?s1:s2) : (s1?s1:s2);
   if (sep) {
      if (sep==out) sep[1]='\0';
      else *sep='\0';
   } else strcpy(out,".");
   return out;
}

static const char *path_basename_ptr(const char *path)
{
   const char *s1,*s2,*base;
   if (!path) return "";
   s1=strrchr(path,'/');
   s2=strrchr(path,'\\');
   base=path;
   if (s1 && s1+1>base) base=s1+1;
   if (s2 && s2+1>base) base=s2+1;
   return base;
}

static char *path_without_extension_dup(const char *path)
{
   char *out,*s1,*s2,*base,*dot;
   if (!path || !*path) return NULL;
   out=mymalloc(strlen(path)+1);
   strcpy(out,path);
   s1=strrchr(out,'/');
   s2=strrchr(out,'\\');
   base=out;
   if (s1 && s1+1>base) base=s1+1;
   if (s2 && s2+1>base) base=s2+1;
   dot=strrchr(base,'.');
   if (dot) *dot='\0';
   return out;
}

static int file_exists_readable(const char *path)
{
   FILE *f;
   if (!path || !*path) return 0;
   f=fopen(path,"rb");
   if (!f) return 0;
   fclose(f);
   return 1;
}

static int copy_binary_file(const char *src,const char *dst,char *errbuf,size_t errlen)
{
   FILE *in,*out;
   unsigned char buf[32768];
   size_t n;
   if (errbuf && errlen>0) errbuf[0]='\0';
   in=fopen(src,"rb");
   if (!in) {
      if (errbuf && errlen>0) snprintf(errbuf,errlen,"Cannot open '%s': %s",src,strerror(errno));
      return 0;
   }
   out=fopen(dst,"wb");
   if (!out) {
      if (errbuf && errlen>0) snprintf(errbuf,errlen,"Cannot write '%s': %s",dst,strerror(errno));
      fclose(in);
      return 0;
   }
   while ((n=fread(buf,1,sizeof(buf),in))>0) {
      if (fwrite(buf,1,n,out)!=n) {
         if (errbuf && errlen>0) snprintf(errbuf,errlen,"Write error for '%s': %s",dst,strerror(errno));
         fclose(in); fclose(out);
         return 0;
      }
   }
   if (ferror(in)) {
      if (errbuf && errlen>0) snprintf(errbuf,errlen,"Read error for '%s': %s",src,strerror(errno));
      fclose(in); fclose(out);
      return 0;
   }
   if (fclose(out)!=0) {
      if (errbuf && errlen>0) snprintf(errbuf,errlen,"Close error for '%s': %s",dst,strerror(errno));
      fclose(in);
      return 0;
   }
   fclose(in);
   return 1;
}

static int is_nl_card_line(const char *line)
{
   const unsigned char *p=(const unsigned char*)line;
   if (!p) return 0;
   while (*p==' ' || *p=='\t') p++;
   if ((p[0]=='N' || p[0]=='n') && (p[1]=='L' || p[1]=='l')) {
      unsigned char c=p[2];
      if (c=='\0' || c=='\r' || c=='\n' || c==' ' || c=='\t' || c==',') return 1;
   }
   return 0;
}

static char *extract_nl_filename_from_line(const char *line)
{
   const char *p,*start,*end;
   size_t len;
   char *out;
   if (!is_nl_card_line(line)) return NULL;
   p=line;
   while (*p==' ' || *p=='\t') p++;
   p+=2;
   while (*p==' ' || *p=='\t' || *p==',') p++;
   if (!*p || *p=='\r' || *p=='\n' || *p=='!') return NULL;
   if (*p=='\"') {
      p++;
      start=p;
      while (*p && *p!='\"' && *p!='\r' && *p!='\n') p++;
      end=p;
   } else {
      start=p;
      while (*p && *p!=' ' && *p!='\t' && *p!=',' && *p!='!' && *p!='\r' && *p!='\n') p++;
      end=p;
   }
   len=(size_t)(end-start);
   if (len==0) return NULL;
   out=mymalloc(len+1);
   memcpy(out,start,len);
   out[len]='\0';
   return out;
}

static char *resolve_referenced_file(const char *necfile,const char *ref)
{
   char *dir,*joined;
   if (!ref || !*ref) return NULL;
#ifdef _WIN32
   if ((isalpha((unsigned char)ref[0]) && ref[1]==':') || ref[0]=='/' || ref[0]=='\\') {
#else
   if (ref[0]=='/') {
#endif
      joined=mymalloc(strlen(ref)+1);
      strcpy(joined,ref);
      return joined;
   }
   dir=path_dirname_dup(necfile);
   joined=join_path_dup(dir,ref);
   free(dir);
   return joined;
}

static char *find_nl_reference_in_nec_text(const char *text)
{
   const char *p=text;
   if (!p) return NULL;
   while (*p) {
      const char *e=strchr(p,'\n');
      size_t len=e ? (size_t)(e-p) : strlen(p);
      char *line=mymalloc(len+1);
      char *ref;
      memcpy(line,p,len); line[len]='\0';
      ref=extract_nl_filename_from_line(line);
      free(line);
      if (ref) return ref;
      if (!e) break;
      p=e+1;
   }
   return NULL;
}

static char *replace_nl_cards_in_nec_text(const char *text,const char *new_nl_basename)
{
   GString *out;
   const char *p=text;
   if (!text) return NULL;
   out=g_string_new(NULL);
   while (*p) {
      const char *e=strchr(p,'\n');
      size_t len=e ? (size_t)(e-p) : strlen(p);
      char *line=mymalloc(len+1);
      memcpy(line,p,len); line[len]='\0';
      if (is_nl_card_line(line)) {
         const char *cr = (len>0 && line[len-1]=='\r') ? "\r" : "";
         (void)cr;
         g_string_append_printf(out,"NL %s",new_nl_basename);
      } else {
         g_string_append_len(out,line,len);
      }
      free(line);
      if (e) {
         g_string_append_c(out,'\n');
         p=e+1;
      } else break;
   }
   return g_string_free(out,FALSE);
}

static void cmd_save_as_design(GtkWidget *w,gpointer *dummy)
{
   GtkWidget *dlg;
   char *chosen=NULL,*new_nec=NULL,*new_base_noext=NULL,*new_nl_name=NULL,*new_nl_path=NULL;
   gchar *nec_text=NULL;
   gsize nec_len=0;
   GError *err=NULL;
   char *nl_ref=NULL,*old_nl_path=NULL;
   int have_nl=0,copied_nl=0,replaced_nl=0;
   char errmsg[1024];

   (void)w; (void)dummy;

   if (!inputfilename || !*inputfilename) {
      gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_WARNING,
         "Save As","No NEC file is currently loaded.");
      return;
   }

   dlg=gtk_file_chooser_dialog_new("Save NEC design as", win1_widget ? GTK_WINDOW(win1_widget) : NULL,
      GTK_FILE_CHOOSER_ACTION_SAVE,
      GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
      GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT,
      NULL);
   gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dlg),TRUE);
   gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dlg),path_basename_ptr(inputfilename));
   if (gtk_dialog_run(GTK_DIALOG(dlg))==GTK_RESPONSE_ACCEPT)
      chosen=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dlg));
   gtk_widget_destroy(dlg);
   if (!chosen) return;

   new_nec=ensure_nec_extension(chosen);
   g_free(chosen);
   if (!new_nec) return;

   if (!g_file_get_contents(inputfilename,&nec_text,&nec_len,&err)) {
      char *msg=mymalloc(strlen(inputfilename)+128+(err && err->message ? strlen(err->message) : 0));
      sprintf(msg,"Cannot read current NEC file:\n%s%s%s",inputfilename,(err && err->message)?"\n":"",(err && err->message)?err->message:"");
      gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_ERROR,"Save As",msg);
      free(msg);
      if (err) g_error_free(err);
      free(new_nec);
      return;
   }

   nl_ref=find_nl_reference_in_nec_text(nec_text);
   if (!nl_ref) {
      char *old_base=path_without_extension_dup(inputfilename);
      char *guess=mymalloc(strlen(old_base)+4);
      sprintf(guess,"%s.nl",old_base);
      if (file_exists_readable(guess)) {
         old_nl_path=guess;
         have_nl=1;
      } else {
         free(guess);
      }
      free(old_base);
   } else {
      old_nl_path=resolve_referenced_file(inputfilename,nl_ref);
      if (file_exists_readable(old_nl_path)) have_nl=1;
   }

   new_base_noext=path_without_extension_dup(new_nec);
   new_nl_name=mymalloc(strlen(path_basename_ptr(new_base_noext))+4);
   sprintf(new_nl_name,"%s.nl",path_basename_ptr(new_base_noext));
   {
      char *new_dir=path_dirname_dup(new_nec);
      new_nl_path=join_path_dup(new_dir,new_nl_name);
      free(new_dir);
   }

   if (have_nl) {
      if (!copy_binary_file(old_nl_path,new_nl_path,errmsg,sizeof(errmsg))) {
         char *msg=mymalloc(strlen(errmsg)+128);
         sprintf(msg,"The NEC file was not saved because the associated NL file could not be copied.\n\n%s",errmsg);
         gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_ERROR,"Save As",msg);
         free(msg);
         goto cleanup;
      }
      copied_nl=1;
      if (nl_ref) {
         gchar *new_text=replace_nl_cards_in_nec_text(nec_text,new_nl_name);
         if (new_text) {
            g_free(nec_text);
            nec_text=new_text;
            replaced_nl=1;
         }
      }
   }

   if (!edit_write_file_contents(new_nec,nec_text,&err)) {
      char *msg=mymalloc(strlen(new_nec)+128+(err && err->message ? strlen(err->message) : 0));
      sprintf(msg,"Cannot write new NEC file:\n%s%s%s",new_nec,(err && err->message)?"\n":"",(err && err->message)?err->message:"");
      gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_ERROR,"Save As",msg);
      free(msg);
      if (err) { g_error_free(err); err=NULL; }
      goto cleanup;
   }

   load_selected_files(new_nec,NULL);
   update_all_window_titles();
   refresh_swap_controls();
   update_peel_row_visibility();
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;

   {
      char msg[2048];
      if (copied_nl && replaced_nl)
         snprintf(msg,sizeof(msg),"Saved as:\n%s\n\nCopied NL mesh as:\n%s\n\nUpdated the NL card in the new NEC file.",new_nec,new_nl_path);
      else if (copied_nl)
         snprintf(msg,sizeof(msg),"Saved as:\n%s\n\nCopied NL mesh as:\n%s",new_nec,new_nl_path);
      else
         snprintf(msg,sizeof(msg),"Saved as:\n%s",new_nec);
      gefans_message(win1_widget ? GTK_WINDOW(win1_widget) : NULL,GTK_MESSAGE_INFO,"Save As",msg);
   }

cleanup:
   if (nec_text) g_free(nec_text);
   if (nl_ref) free(nl_ref);
   if (old_nl_path) free(old_nl_path);
   if (new_nec) free(new_nec);
   if (new_base_noext) free(new_base_noext);
   if (new_nl_name) free(new_nl_name);
   if (new_nl_path) free(new_nl_path);
}

static void cmd_open_file(GtkWidget *w,gpointer *dummy)
{
   char *necfile;
   (void)w; (void)dummy;

   necfile=choose_open_nec_filename("Open NEC input/output file");
   if (!necfile) return;

   stop_animation_before_reload_or_open();
   load_selected_files(necfile,NULL);
   update_all_window_titles();
   refresh_swap_controls();
   update_peel_row_visibility();
   if (sp_option_menu_widget) {
      int spsel=(structplot==SPwires ? (surfacemode==SMwire?0:1) : (structplot==SPwireelem?2:(structplot==SPtags?3:(structplot==SPpatchtags?4:0))));
      if (spsel<0 || spsel>=numSP) spsel=SPnone;
      gtk_option_menu_set_history(GTK_OPTION_MENU(sp_option_menu_widget), spsel);
   }
   update_radiation_bottom_rows();
   redraw=redraw2=redraw3=1;
   if (win2_widget) gtk_widget_hide(win2_widget);
   if (win3_widget) gtk_widget_hide(win3_widget);
   if (gdraw1) gtk_widget_grab_focus(gdraw1);

   free(necfile);
}

static void position_side_windows(void)
{
   int main_x, main_y;
   int main_w, main_h;
   int sim_x, rad_x;
   int sim_w, sim_h;
   int rad_w, rad_h;
   int screen_w, screen_h;

   if (!win1_widget) return;

   gtk_window_get_position(GTK_WINDOW(win1_widget), &main_x, &main_y);
   gtk_window_get_size(GTK_WINDOW(win1_widget), &main_w, &main_h);

   sim_w = win2sizex; sim_h = win2sizey;
   rad_w = winsize3x; rad_h = winsize3y;
   if (win2_widget) gtk_window_get_size(GTK_WINDOW(win2_widget), &sim_w, &sim_h);
   if (win3_widget) gtk_window_get_size(GTK_WINDOW(win3_widget), &rad_w, &rad_h);

   screen_w = gdk_screen_width();
   screen_h = gdk_screen_height();

   if (main_y < 0) main_y = 0;
   if (main_y + main_h > screen_h) main_y = screen_h - main_h;
   if (main_y < 0) main_y = 0;

   /* v1.45: restore the v1.22 placement numbers/geometry:
      Radiation Pattern left of the structure window, Sim Results right. */
   rad_x = main_x - rad_w;
   sim_x = main_x + main_w;

   if (rad_x < 0) rad_x = 0;
   if (sim_x + sim_w > screen_w) sim_x = screen_w - sim_w;
   if (sim_x < 0) sim_x = 0;

   if (win3_widget) gtk_window_move(GTK_WINDOW(win3_widget), rad_x, main_y);
   if (win2_widget) gtk_window_move(GTK_WINDOW(win2_widget), sim_x, main_y);
}

void cmd_open_radiation(GtkWidget *w,gpointer *dummy)
{
   if (!win3_widget) return;

   if (GTK_WIDGET_VISIBLE(win3_widget)) {
      gtk_widget_hide(win3_widget);
      if (gdraw1) gtk_widget_grab_focus(gdraw1);
   } else {
      if ((gainplot==GPnone || gainplot<0) && rp_index>=0 && neco[rp_index].rp!=NULL) {
         gainplot=GPopaque;
         update_radiation_bottom_rows();
         upd_msg();
      }
      gtk_widget_show(win3_widget);
      while (gtk_events_pending()) gtk_main_iteration();
      position_side_windows();
      if (gdraw3) gtk_widget_grab_focus(gdraw3);
      redraw3_pixmap_dirty=1;
      redraw3=1;
   }
   redraw=1;
}

void cmd_open_results(GtkWidget *w,gpointer *dummy)
{
   if (!win2_widget) return;

   if (GTK_WIDGET_VISIBLE(win2_widget)) {
      gtk_widget_hide(win2_widget);
      if (gdraw1) gtk_widget_grab_focus(gdraw1);
   } else {
      gtk_widget_show(win2_widget);
      while (gtk_events_pending()) gtk_main_iteration();
      position_side_windows();
      if (gdraw2) gtk_widget_grab_focus(gdraw2);
   }
   redraw2=1;
}

void maininitX(int really)
{
   GtkWidget *win1, *win2, *win3;
   GtkWidget *vbox, *toprow;
   GtkWidget *w;
   GtkAccelGroup *acc;
   GtkTooltips *tt;
   GtkObject *adj;

   tt=gtk_tooltips_new();
#define SET_TT(s) gtk_tooltips_set_tip(tt,w,s,NULL)

   {
      GdkVisual *vi;
      vi = gdk_visual_get_best();
      depth=vi->depth;
      gcm=gdk_colormap_new(vi,FALSE);
   }

   /* ----------- initialize window 1 (struct/gain plot) ------------------------------------------------------------- */

   if (window1open) {

      win1=gtk_window_new(GTK_WINDOW_TOPLEVEL);
      set_gefans_window_icon(win1);
      gtk_window_set_title(GTK_WINDOW(win1),"GEFANS " VERSION);
      gtk_signal_connect(GTK_OBJECT(win1), "delete_event", GTK_SIGNAL_FUNC(cmd_quit), NULL);
      gtk_window_set_policy(GTK_WINDOW(win1),TRUE,TRUE,TRUE);
      gtk_window_set_default_size(GTK_WINDOW(win1),winsizex,winsizey);

      acc=gtk_accel_group_new();

      /* ----- create the top row of buttons ----- */

      toprow=gtk_hbox_new(FALSE,0);

      {
         GtkWidget *m,*mi,*mexp,*filebtn;

         m=gtk_menu_new();

         mi=gtk_menu_item_new_with_label("New design"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_new_design), NULL);

         mi=gtk_menu_item_new_with_label("Open"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_open_file), NULL);

         mi=gtk_menu_item_new_with_label("Save As..."); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_save_as_design), NULL);

         mi=gtk_menu_item_new_with_label("Reload"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_reload), NULL);
         gtk_widget_add_accelerator(mi, "activate", acc, GDK_R, 0,0);
         gtk_widget_add_accelerator(mi, "activate", acc, GDK_period, 0,0);

         mi=gtk_menu_item_new_with_label("Import"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         {
            GtkWidget *sm;
            sm=gtk_menu_new(); gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi),sm); gtk_widget_show(sm);
            w=gtk_menu_item_new_with_label("STL to NEC5 (NL)"); gtk_menu_append(GTK_MENU(sm),w); gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_import_stl_nec5), NULL);
            w=gtk_menu_item_new_with_label("MSH to NEC5 (NL)"); gtk_menu_append(GTK_MENU(sm),w); gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_import_msh_nec5), NULL);
            w=gtk_menu_item_new_with_label("MSH STL to WireGrid"); gtk_menu_append(GTK_MENU(sm),w); gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_import_wiregrid), NULL);
         }

         mexp=gtk_menu_item_new_with_label("Export"); gtk_menu_append(GTK_MENU(m),mexp); gtk_widget_show(mexp);
         {
            GtkWidget *sm;
            sm=gtk_menu_new(); gtk_menu_item_set_submenu(GTK_MENU_ITEM(mexp),sm); gtk_widget_show(sm);
            w=gtk_menu_item_new_with_label("PostScript"); gtk_menu_append(GTK_MENU(sm),w); gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_eps), (gpointer)cmd_export_eps_ok);
#ifdef HAVE_LIBPNG
            w=gtk_menu_item_new_with_label("PNG"); gtk_menu_append(GTK_MENU(sm),w); gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_png), (gpointer)cmd_export_png_ok);
#endif
         }

         mi=gtk_menu_item_new_with_label("Settings"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_open_settings), NULL);

         mi=gtk_menu_item_new_with_label("Exit"); gtk_menu_append(GTK_MENU(m),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_quit), NULL);

         {
            GtkWidget *box,*label,*arrow;
            filebtn=gtk_button_new();
            box=gtk_hbox_new(FALSE,2);
            label=gtk_label_new("File");
            arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
            gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
            gtk_widget_show(label);
            gtk_widget_show(arrow);
            gtk_widget_show(box);
            gtk_container_add(GTK_CONTAINER(filebtn), box);
            gtk_menu_attach_to_widget(GTK_MENU(m), filebtn, NULL);
            apply_menu_bg_from_button(m,filebtn);
            gtk_signal_connect(GTK_OBJECT(filebtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), m);
            gtk_box_pack_start(GTK_BOX(toprow), filebtn, FALSE, FALSE, 0); gtk_widget_show(filebtn);
         }
      }

      w=make_named_menu_button("View",StructureNames,cmd_set_structure); gtk_box_pack_start(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      update_extended_menu_visibility();
      SET_TT("Choose type of antenna structure display");

      {
         GtkWidget *editbtn,*editmenu,*mi,*box,*label,*arrow;
         editbtn=gtk_button_new();
         box=gtk_hbox_new(FALSE,2);
         label=gtk_label_new("Edit");
         arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
         gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
         gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
         gtk_widget_show(label);
         gtk_widget_show(arrow);
         gtk_widget_show(box);
         gtk_container_add(GTK_CONTAINER(editbtn), box);

         editmenu=gtk_menu_new();
         mi=gtk_menu_item_new_with_label("Edit nec file");
         gtk_menu_append(GTK_MENU(editmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_edit_nec_file), NULL);
         gtk_menu_attach_to_widget(GTK_MENU(editmenu), editbtn, NULL);
         apply_menu_bg_from_button(editmenu,editbtn);
         gtk_signal_connect(GTK_OBJECT(editbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), editmenu);
         gtk_box_pack_start(GTK_BOX(toprow), editbtn, FALSE, FALSE, 0); gtk_widget_show(editbtn);
         w=editbtn;
      }
      SET_TT("Edit the currently loaded NEC input file");

      {
         GtkWidget *toolsbtn,*toolsmenu,*mi,*box,*label,*arrow;
         toolsbtn=gtk_button_new();
         box=gtk_hbox_new(FALSE,2);
         label=gtk_label_new("Tools");
         arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
         gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
         gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
         gtk_widget_show(label);
         gtk_widget_show(arrow);
         gtk_widget_show(box);
         gtk_container_add(GTK_CONTAINER(toolsbtn), box);

         toolsmenu=gtk_menu_new();
         mi=gtk_menu_item_new_with_label("Check Mesh/Segment Freq Limit");
         gtk_menu_append(GTK_MENU(toolsmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_check_mesh_segment_freq_limit), NULL);
         mi=gtk_menu_item_new_with_label("Geometry Quality Check");
         gtk_menu_append(GTK_MENU(toolsmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_geometry_quality_check), NULL);

         gtk_menu_attach_to_widget(GTK_MENU(toolsmenu), toolsbtn, NULL);
         apply_menu_bg_from_button(toolsmenu,toolsbtn);
         gtk_signal_connect(GTK_OBJECT(toolsbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), toolsmenu);
         gtk_box_pack_start(GTK_BOX(toprow), toolsbtn, FALSE, FALSE, 0); gtk_widget_show(toolsbtn);
         w=toolsbtn;
      }
      SET_TT("Geometry and mesh/segment analysis tools");

      {
         GtkWidget *helpbtn,*helpmenu,*mi,*box,*label,*arrow;
         helpbtn=gtk_button_new();
         box=gtk_hbox_new(FALSE,2);
         label=gtk_label_new("Help");
         arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
         gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
         gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
         gtk_widget_show(label); gtk_widget_show(arrow); gtk_widget_show(box);
         gtk_container_add(GTK_CONTAINER(helpbtn), box);

         helpmenu=gtk_menu_new();
         mi=gtk_menu_item_new_with_label("This Window");
         gtk_menu_append(GTK_MENU(helpmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_help_main_window), NULL);
         mi=gtk_menu_item_new_with_label("GEFANS Manual");
         gtk_menu_append(GTK_MENU(helpmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_help_gefans_manual), NULL);
         mi=gtk_menu_item_new_with_label("NEC2 Manual");
         gtk_menu_append(GTK_MENU(helpmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_help_nec2_manual), NULL);
         mi=gtk_menu_item_new_with_label("NEC4 Manual");
         gtk_menu_append(GTK_MENU(helpmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_help_nec4_manual), NULL);
         mi=gtk_menu_item_new_with_label("NEC5 Manual");
         gtk_menu_append(GTK_MENU(helpmenu),mi); gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_help_nec5_manual), NULL);

         gtk_menu_attach_to_widget(GTK_MENU(helpmenu), helpbtn, NULL);
         apply_menu_bg_from_button(helpmenu,helpbtn);
         gtk_signal_connect(GTK_OBJECT(helpbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), helpmenu);
         gtk_box_pack_end(GTK_BOX(toprow), helpbtn, FALSE, FALSE, 0); gtk_widget_show(helpbtn);
         w=helpbtn;
      }
      SET_TT("Open window help, the integrated GEFANS manual or external NEC PDF manuals");

      w=gtk_button_new_with_label("X"); gtk_box_pack_start(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_X), (gpointer)NULL);
      SET_TT("View along X axis");

      w=gtk_button_new_with_label("Y"); gtk_box_pack_start(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_Y), (gpointer)NULL);
      SET_TT("View along Y axis");

      w=gtk_button_new_with_label("Z"); gtk_box_pack_start(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_Z), (gpointer)NULL);
      SET_TT("View along Z axis");

      {
         GtkWidget *simbtn,*simmenu,*mi,*sub;
         simbtn=gtk_button_new();
         {
            GtkWidget *box,*label,*arrow;
            box=gtk_hbox_new(FALSE,2);
            label=gtk_label_new("Simulation");
            arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
            gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);
            gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
            gtk_widget_show(label);
            gtk_widget_show(arrow);
            gtk_widget_show(box);
            gtk_container_add(GTK_CONTAINER(simbtn), box);
         }
         simmenu=gtk_menu_new();
         gtk_menu_attach_to_widget(GTK_MENU(simmenu), simbtn, NULL);

         mi=gtk_menu_item_new_with_label("Simulate");
         gtk_menu_append(GTK_MENU(simmenu), mi);
         gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_open_simulate), (gpointer)NULL);

         mi=gtk_menu_item_new_with_label("Currents");
         gtk_menu_append(GTK_MENU(simmenu), mi);
         gtk_widget_show(mi);
         sub=gtk_menu_new();
         gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), sub);
         {
            char **pp=CurrentNames;
            while (*pp) {
               GtkWidget *sw=gtk_menu_item_new_with_label(*pp);
               gtk_menu_append(GTK_MENU(sub), sw);
               gtk_widget_show(sw);
               gtk_signal_connect_object(GTK_OBJECT(sw), "activate", GTK_SIGNAL_FUNC(cmd_set_current), (gpointer)(pp));
               pp++;
            }
            w=gtk_menu_item_new_with_label("Show Element Current");
            current_extended_item=w;
            gtk_menu_append(GTK_MENU(sub), w);
            gtk_widget_show(w);
            gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_show_element_current), NULL);
            update_extended_menu_visibility();
         }

         mi=gtk_menu_item_new_with_label("Radiation Pattern");
         gtk_menu_append(GTK_MENU(simmenu), mi);
         gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_open_radiation), (gpointer)NULL);

         mi=gtk_menu_item_new_with_label("Sim Results");
         gtk_menu_append(GTK_MENU(simmenu), mi);
         gtk_widget_show(mi);
         gtk_signal_connect(GTK_OBJECT(mi), "activate", GTK_SIGNAL_FUNC(cmd_open_results), (gpointer)NULL);

         apply_menu_bg_from_button(simmenu,simbtn);
         gtk_signal_connect(GTK_OBJECT(simbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), simmenu);
         gtk_box_pack_start(GTK_BOX(toprow), simbtn, FALSE, FALSE, 4); gtk_widget_show(simbtn);
         w=simbtn;
      }
      SET_TT("Simulation display options");

      w=gtk_label_new(""); gtk_box_pack_start(GTK_BOX(toprow), w, TRUE, TRUE, 0); gtk_widget_show(w);
      msgwidget=GTK_LABEL(w);

      /* ----- create the bottom row of buttons for the viewer gain floor display ----- */

      botrow_vgain=gtk_hbox_new(FALSE,0);

      w=gtk_label_new("vgain floor"); gtk_box_pack_start(GTK_BOX(botrow_vgain), w, FALSE, FALSE, 4); gtk_widget_show(w);

      adj = gtk_adjustment_new( gainfloor, -60.0, -10.0, 1.0, 5.0, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_gainfloor), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_vgain), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w), 0);
      SET_TT("Set gain colour floor in dB relative to maximum gain");

      botrow_vgain->requisition.width=10;  /* make sure that the window can later be resized to something "too" small, if the user wishes so */

      botrow_polar=gtk_hbox_new(FALSE,0);
      w=polar_cut_label=gtk_label_new("phi"); gtk_box_pack_start(GTK_BOX(botrow_polar), w, FALSE, FALSE, 4); gtk_widget_show(w);
      adj=(GtkObject *)gtk_adjustment_new(0.0,0.0,180.0,1.0,10.0,0.0);
      gtk_signal_connect(GTK_OBJECT(adj), "value_changed", GTK_SIGNAL_FUNC(cmd_polar_cut), NULL);
      w=polar_cut_scale=gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_polar), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w),0);
      gtk_scale_set_draw_value(GTK_SCALE(w),TRUE);
      gtk_range_set_update_policy(GTK_RANGE(w), GTK_UPDATE_CONTINUOUS);

      w=polar_bw_check=gtk_check_button_new_with_label("3d Beamwidth");
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), polar_show_3db_beamwidth ? TRUE : FALSE);
      gtk_signal_connect(GTK_OBJECT(w), "toggled", GTK_SIGNAL_FUNC(cmd_polar_3db_beamwidth), NULL);
      gtk_box_pack_start(GTK_BOX(botrow_polar), w, FALSE, FALSE, 8); gtk_widget_show(w);
      SET_TT("Show 3 dB beamwidth markers on the active 2D polar cut");

      botrow_polar->requisition.width=10;

      /* ----- create the bottom row of buttons for the currents display ----- */

      botrow_curr=gtk_hbox_new(FALSE,0);

      /* v1.23: hide the old distance-compensation yes/no menu and phase-lock
         button from Print Currents.  They are not useful in the current
         currents UI and mostly add confusion. */

      adj = gtk_adjustment_new( current_dbfloor, 20.0, 60.0, 1.0, 5.0, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_current_dbfloor), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_curr), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w), 0);
      SET_TT("Set current colour floor in dB below the maximum current (20 dB = 0.1*Imax, 60 dB = 0.001*Imax)");

      adj = gtk_adjustment_new( current_gamma, 0.3, 3.0, 0.05, 0.1, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_current_gamma), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_curr), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w), 2);
      SET_TT("Set current colour gamma / contrast");

      botrow_curr->requisition.width=10;  /* make sure that the window can later be resized to something "too" small, if the user wishes so */

      /* ----- create the bottom row for Animate Currents in the main structure window ----- */

      botrow_anim=gtk_hbox_new(FALSE,0);

      /* Animate Currents keeps its speed slider.  Near Field has its own
         controls in the Radiation Pattern window, without a Speed control. */
      w=gtk_label_new("Speed"); gtk_box_pack_start(GTK_BOX(botrow_anim), w, FALSE, FALSE, 6); gtk_widget_show(w);
      adj = gtk_adjustment_new( animfreq, 0.0, 2.0, 0.0, 0.0, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_animfreq), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_anim), w, TRUE, TRUE, 0); gtk_widget_show(w);
      SET_TT("Set Animate Currents speed");

      /* front peel zoom moved to File -> Settings */
      botrow_peel=NULL;

      /* ----- create vbox containing everything ----- */

      vbox1=gtk_vbox_new(FALSE,0);
      gtk_box_pack_start(GTK_BOX(vbox1), toprow, FALSE, FALSE, 0);
      gtk_box_pack_end(GTK_BOX(vbox1), botrow_curr, FALSE, FALSE, 0);
      gtk_box_pack_end(GTK_BOX(vbox1), botrow_anim, FALSE, FALSE, 0);
      gdraw1=w=gtk_drawing_area_new();
      gtk_drawing_area_size(GTK_DRAWING_AREA(w),winsizex,winsizey);
      gtk_box_pack_start(GTK_BOX(vbox1), w, TRUE, TRUE, 0);
      gtk_widget_show(w);

      gtk_signal_connect( GTK_OBJECT(w), "configure_event", GTK_SIGNAL_FUNC(resize_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "expose_event", GTK_SIGNAL_FUNC(expose_event1), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "button_press_event", GTK_SIGNAL_FUNC(buttonpress_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "button_release_event", GTK_SIGNAL_FUNC(buttonrelease_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "motion_notify_event", GTK_SIGNAL_FUNC(motion_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "scroll_event", GTK_SIGNAL_FUNC(scroll_event), NULL);
      gtk_signal_connect_after( GTK_OBJECT(w), "key_press_event", GTK_SIGNAL_FUNC(keypress_event), NULL);
      gtk_widget_set_events( w, GDK_EXPOSURE_MASK | GDK_BUTTON_PRESS_MASK | 
         GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_POINTER_MOTION_HINT_MASK |
         GDK_SCROLL_MASK | GDK_KEY_PRESS_MASK );
      GTK_WIDGET_SET_FLAGS(w, GTK_CAN_FOCUS);

      gtk_container_add(GTK_CONTAINER(win1), vbox1);
      gtk_widget_show(toprow);
      if (structplot==SPcurrents) gtk_widget_show(botrow_curr);
      if (structplot==SPanim) gtk_widget_show(botrow_anim);
      update_peel_row_visibility();
      gtk_widget_show(vbox1);
      if (really) gtk_widget_show(win1);
      else gtk_widget_realize(gdraw1);

      gtk_widget_grab_focus(gdraw1);

      gtk_window_add_accel_group(GTK_WINDOW(win1), acc);

      ggc = gdk_gc_new(w->window);

      if (toprow->requisition.width>winsizex) {
         winsizex=toprow->requisition.width;
         calcproj();
      }
      gbackg=gdk_pixmap_new(w->window,winsizex,winsizey,gdk_drawable_get_depth(w->window));

      upd_msg();

      set_gefans_window_icon(win1);
      win1_widget=win1;
      if (really) position_side_windows();
   }

   /* ----------- initialize window 3 (radiation pattern) ------------------------------------------------------------- */

   if (window1open) {
      GtkWidget *toprow3;
      win3=gtk_window_new(GTK_WINDOW_TOPLEVEL);
      set_gefans_window_icon(win3);
      gtk_window_set_title(GTK_WINDOW(win3),"GEFANS " VERSION " - Radiation Pattern");
      gtk_signal_connect(GTK_OBJECT(win3), "delete_event", GTK_SIGNAL_FUNC(gtk_widget_hide_on_delete), NULL);
      gtk_window_set_policy(GTK_WINDOW(win3),TRUE,TRUE,TRUE);
      gtk_window_set_default_size(GTK_WINDOW(win3),winsize3x,winsize3y);

      toprow3=gtk_hbox_new(FALSE,0);

      {
         GtkWidget *m,*item,*plotbtn;
         m=gtk_menu_new();
         item=gtk_menu_item_new_with_label("Far Field"); gtk_menu_append(GTK_MENU(m),item); gtk_widget_show(item);
         gtk_signal_connect(GTK_OBJECT(item), "activate", GTK_SIGNAL_FUNC(cmd_setgp_far), NULL);
         item=gtk_menu_item_new_with_label("Near Field"); gtk_menu_append(GTK_MENU(m),item); gtk_widget_show(item);
         gtk_signal_connect(GTK_OBJECT(item), "activate", GTK_SIGNAL_FUNC(cmd_setgp_nf), NULL);
         plotbtn=gtk_button_new_with_label("3D Plots");
         gtk_menu_attach_to_widget(GTK_MENU(m), plotbtn, NULL);
         apply_menu_bg_from_button(m,plotbtn);
         gtk_signal_connect(GTK_OBJECT(plotbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), m);
         gtk_box_pack_start(GTK_BOX(toprow3), plotbtn, FALSE, FALSE, 0); gtk_widget_show(plotbtn);
         gtk_tooltips_set_tip(tt,plotbtn,"Choose Far Field or automatic Near Field display. GEFANS selects rectangular or spherical NF from the NEC output.",NULL);
      }

      w=make_named_menu_button("2D Polar",GP2DNames,cmd_setgp2d); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Choose 2D far-field polar cut");

      w=make_option_menu(GSnames,cmd_setgs,gainscale); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Choose gain scale");

      w=make_option_menu(POLnames,cmd_setpol,polarization); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Choose polarisation");

      w=gtk_check_button_new_with_label("RealGAIN");
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), rp_realized_gain_mode ? TRUE : FALSE);
      gtk_signal_connect(GTK_OBJECT(w), "toggled", GTK_SIGNAL_FUNC(cmd_rp_realized_gain), NULL);
      gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 2); gtk_widget_show(w);
      SET_TT("Show radiation patterns as estimated realized gain to the Sim Results Z0. Applies to gain quantities only, not E(theta)/E(phi) field-component views.");

      w=gtk_button_new_with_label("X"); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_X3), (gpointer)NULL);
      SET_TT("Radiation Pattern view along X axis (independent of the structure window)");

      w=gtk_button_new_with_label("Y"); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_Y3), (gpointer)NULL);
      SET_TT("Radiation Pattern view along Y axis (independent of the structure window)");

      w=gtk_button_new_with_label("Z"); gtk_box_pack_start(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_Z3), (gpointer)NULL);
      SET_TT("Radiation Pattern view along Z axis (independent of the structure window)");

      swap_out_menu=gtk_option_menu_new(); gtk_box_pack_start(GTK_BOX(toprow3), swap_out_menu, FALSE, FALSE, 0);
      SET_TT("Select which loaded .out set is used for this radiation-pattern/current/near-field view");

      {
         GtkWidget *m,*exportbtn;
         m=gtk_menu_new();
         w=gtk_menu_item_new_with_label("PostScript"); gtk_menu_append(GTK_MENU(m),w); gtk_widget_show(w);
         gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_eps), (gpointer)cmd_export3_eps_ok);
#ifdef HAVE_LIBPNG
         w=gtk_menu_item_new_with_label("PNG"); gtk_menu_append(GTK_MENU(m),w); gtk_widget_show(w);
         gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_png), (gpointer)cmd_export3_png_ok);
#endif
         exportbtn=gtk_button_new_with_label("Export");
         gtk_menu_attach_to_widget(GTK_MENU(m), exportbtn, NULL);
         apply_menu_bg_from_button(m,exportbtn);
         gtk_signal_connect(GTK_OBJECT(exportbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), m);
         gtk_box_pack_start(GTK_BOX(toprow3), exportbtn, FALSE, FALSE, 0); gtk_widget_show(exportbtn);
         SET_TT("Export the Radiation Pattern / Near Field window as EPS or PNG");
      }

      w=gtk_button_new_with_label("Help"); gtk_box_pack_end(GTK_BOX(toprow3), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_help_radiation_window), NULL);
      SET_TT("Explain Radiation Pattern window menus, sliders and mouse controls");

      vbox3=gtk_vbox_new(FALSE,0);
      /* ----- create the Near Field controls in the RP window ----- */
      botrow_nf=gtk_hbox_new(FALSE,0);
      w=gtk_label_new("NF"); gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 4); gtk_widget_show(w);
      w=make_option_menu(NFFieldNames,cmd_set_nf_field,nearfield_field_mode);
      gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Near field: automatic, electric field, or magnetic field");
      w=make_option_menu(NFCompNames,cmd_set_nf_comp,nearfield_comp_mode);
      gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Near field component displayed as colour: total, X, Y or Z");
      w=make_option_menu(NFStyleNames,cmd_set_nf_style,nf_style_menu_index());
      gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Near field display style: surface+vectors, surface only, or vectors only");

      nf_nf_value_label=w=gtk_label_new(" slice"); gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 4); gtk_widget_show(w);
      NFValueNames[0]="slice 0"; NFValueNames[1]=NULL;
      nf_nf_value_menu=w=make_option_menu(NFValueNames,cmd_nearfield_sph_radius_menu,nearfield_sph_radius_index);
      gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Near-field selector: rectangular slice coordinate or spherical radius shell, depending on the NEC output.");

      w=gtk_label_new(" floor"); gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 4); gtk_widget_show(w);
      adj = gtk_adjustment_new( nearfield_floor_db, -80.0, -5.0, 1.0, 5.0, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_nearfield_floor), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_nf), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w), 0);
      SET_TT("Near field normalized surface floor in dB; lower values show weaker fields");

      w=gtk_label_new(" vec"); gtk_box_pack_start(GTK_BOX(botrow_nf), w, FALSE, FALSE, 4); gtk_widget_show(w);
      adj = gtk_adjustment_new( nearfield_vec_scale, 0.0, 20.0, 0.25, 1.0, 0.0 );
      gtk_signal_connect(adj, "value_changed", GTK_SIGNAL_FUNC(cmd_nearfield_vec_scale), (gpointer)NULL);
      w = gtk_hscale_new(GTK_ADJUSTMENT(adj)); gtk_box_pack_start(GTK_BOX(botrow_nf), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_scale_set_digits(GTK_SCALE(w), 2);
      SET_TT("Near field vector display scale (0..20). It affects E or H vectors according to the selected NF field mode.");
      botrow_nf->requisition.width=10;

      gtk_box_pack_start(GTK_BOX(vbox3), toprow3, FALSE, FALSE, 0);
      gtk_box_pack_end(GTK_BOX(vbox3), botrow_nf, FALSE, FALSE, 0);
      gtk_box_pack_end(GTK_BOX(vbox3), botrow_polar, FALSE, FALSE, 0);
      gtk_box_pack_end(GTK_BOX(vbox3), botrow_vgain, FALSE, FALSE, 0);
      gdraw3=w=gtk_drawing_area_new();
      gtk_drawing_area_size(GTK_DRAWING_AREA(w),winsize3x,winsize3y);
      gtk_box_pack_start(GTK_BOX(vbox3), w, TRUE, TRUE, 0);
      gtk_widget_show(w);
      gtk_signal_connect( GTK_OBJECT(w), "configure_event", GTK_SIGNAL_FUNC(resize_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "expose_event", GTK_SIGNAL_FUNC(expose_event3), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "button_press_event", GTK_SIGNAL_FUNC(buttonpress_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "button_release_event", GTK_SIGNAL_FUNC(buttonrelease_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "motion_notify_event", GTK_SIGNAL_FUNC(motion_event), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "scroll_event", GTK_SIGNAL_FUNC(scroll_event), NULL);
      gtk_signal_connect_after( GTK_OBJECT(w), "key_press_event", GTK_SIGNAL_FUNC(keypress_event), NULL);
      gtk_widget_set_events( w, GDK_EXPOSURE_MASK | GDK_BUTTON_PRESS_MASK |
         GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_POINTER_MOTION_HINT_MASK |
         GDK_SCROLL_MASK | GDK_KEY_PRESS_MASK );
      GTK_WIDGET_SET_FLAGS(w, GTK_CAN_FOCUS);

      gtk_container_add(GTK_CONTAINER(win3), vbox3);
      gtk_widget_show(toprow3);
      update_radiation_bottom_rows();
      update_nf_value_control();
      gtk_widget_show(vbox3);
      if (really) {
         gtk_widget_realize(win3);
         gtk_widget_realize(gdraw3);
      } else {
         gtk_widget_realize(gdraw3);
      }
      gtk_widget_grab_focus(gdraw3);
      ggc3 = gdk_gc_new(w->window);
      gbackg3=gdk_pixmap_new(w->window,winsize3x,winsize3y,gdk_drawable_get_depth(w->window));
      redraw3_pixmap_dirty=0;
      set_gefans_window_icon(win3);
      gtk_widget_hide(win3);
      win3_widget=win3;
      if (really) position_side_windows();
   }

   /* ----------- initialize window 2 (plots of gain, SWR etc. vs frequency) ----------------------------------------------- */

   if (window2open) {
      win2=gtk_window_new(GTK_WINDOW_TOPLEVEL);
      set_gefans_window_icon(win2);
      gtk_window_set_title(GTK_WINDOW(win2),"GEFANS " VERSION " - Sim Results");
      gtk_signal_connect(GTK_OBJECT(win2), "delete_event", GTK_SIGNAL_FUNC(gtk_widget_hide_on_delete), NULL);
      gtk_window_set_policy(GTK_WINDOW(win2),TRUE,TRUE,FALSE);
      gtk_window_set_default_size(GTK_WINDOW(win2),win2sizex,win2sizey);
      gtk_window_resize(GTK_WINDOW(win2),win2sizex,win2sizey);

      acc=gtk_accel_group_new();

      toprow=gtk_hbox_new(FALSE,0);
      sim_nec_controls=gtk_hbox_new(FALSE,0);
      sim_sparam_controls=gtk_hbox_new(FALSE,0);

      w=gtk_button_new_with_label("reload"); gtk_box_pack_start(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_reload), (gpointer)NULL);
      gtk_widget_add_accelerator(w, "clicked", acc, GDK_R, 0,0);
      gtk_widget_add_accelerator(w, "clicked", acc, GDK_period, 0,0);
      SET_TT("Reread the data files");

      {
         GtkWidget *m,*exportbtn;

         m=gtk_menu_new();
         w=gtk_menu_item_new_with_label("PostScript"); gtk_menu_append(GTK_MENU(m),w); gtk_widget_show(w);
         gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_eps), (gpointer)cmd_export2_eps_ok);
#ifdef HAVE_LIBPNG
         w=gtk_menu_item_new_with_label("PNG"); gtk_menu_append(GTK_MENU(m),w); gtk_widget_show(w);
         gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_export_png), (gpointer)cmd_export2_png_ok);
#endif
         exportbtn=gtk_button_new_with_label("export");
         gtk_menu_attach_to_widget(GTK_MENU(m), exportbtn, NULL);
         apply_menu_bg_from_button(m,exportbtn);
         gtk_signal_connect(GTK_OBJECT(exportbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), m);
         gtk_box_pack_start(GTK_BOX(toprow), exportbtn, FALSE, FALSE, 0); gtk_widget_show(exportbtn);
      }

      w=gtk_button_new_with_label("Help"); gtk_box_pack_end(GTK_BOX(toprow), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_signal_connect(GTK_OBJECT(w), "clicked", GTK_SIGNAL_FUNC(cmd_help_sim_results_window), NULL);
      SET_TT("Explain Sim Results tabs, plots, markers, S-parameter controls and exports");

      w=gtk_entry_new_with_max_length(7); gtk_box_pack_start(GTK_BOX(toprow), w, TRUE, TRUE, 0); gtk_widget_show(w);
      gtk_widget_set_usize(w,70,0);
      gtk_signal_connect(GTK_OBJECT(w), "activate", GTK_SIGNAL_FUNC(cmd_setZ0), (gpointer)NULL);
      gtk_signal_connect(GTK_OBJECT(w), "leave_notify_event", GTK_SIGNAL_FUNC(cmd_setZ0), NULL);
      cmd_setZ0(GTK_ENTRY(w));
      SET_TT("Reference impedance for SWR");

      {
         GtkWidget *srcbtn,*box,*lbl,*arrow;
         srcbtn=gtk_button_new();
         box=gtk_hbox_new(FALSE,2);
         lbl=gtk_label_new("V/I Source Sel");
         arrow=gtk_arrow_new(GTK_ARROW_DOWN, GTK_SHADOW_NONE);
         gtk_box_pack_start(GTK_BOX(box), lbl, FALSE, FALSE, 0);
         gtk_box_pack_start(GTK_BOX(box), arrow, FALSE, FALSE, 0);
         gtk_widget_show(lbl);
         gtk_widget_show(arrow);
         gtk_widget_show(box);
         gtk_container_add(GTK_CONTAINER(srcbtn), box);
         vi_source_button=srcbtn;
         rebuild_vi_source_menu();
         gtk_signal_connect(GTK_OBJECT(srcbtn), "clicked", GTK_SIGNAL_FUNC(popup_menu_button_clicked), NULL);
         gtk_box_pack_start(GTK_BOX(sim_nec_controls), srcbtn, FALSE, FALSE, 0); gtk_widget_show(srcbtn);
         SET_TT("Choose which source impedance to show in SWR/Re-Im/phi-abs/Smith");
      }

#define ADDTOGGLE2(label,p,s)  \
   w=gtk_toggle_button_new_with_label(label); gtk_box_pack_start(GTK_BOX(sim_nec_controls), w, FALSE, FALSE, 0); gtk_widget_show(w);  \
   gtk_signal_connect(GTK_OBJECT(w), "toggled", GTK_SIGNAL_FUNC(toggle2helper), (gpointer)p);  \
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), *p);  \
   SET_TT(s);

      gdraw2=w;  /* necessary since in the following toggle2helper() will be called, so gdraw2 should be valid */
      ADDTOGGLE2("GAIN",    &plot2_vgain,   "Toggle plot of gain toward viewer");
      ADDTOGGLE2("MaxGAIN", &plot2_maxgain, "Toggle plot of maximum gain");
      ADDTOGGLE2("RealGAIN", &plot2_realgain, "Toggle estimated realized maximum gain to Z0");
      ADDTOGGLE2("F/B ratio", &plot2_fb, "Toggle separate front/back ratio plot");
      plot2_dir=0;     /* v1.17: dir button removed from NEC .out tab */
      ADDTOGGLE2("SWR",     &plot2_swr,     "Toggle plot of SWR");
      ADDTOGGLE2("Re/Im",   &plot2_z,       "Toggle plot of impedance (Re/Im)");
      plot2_z2=0;      /* v1.17: phi/abs button removed from NEC .out tab */
      ADDTOGGLE2("Smith",   &plot2_smith,   "Toggle Smith chart of impedance");
      ADDTOGGLE2("NF-1D",   &plot2_nf1d,    "Toggle spherical 1-D near-field plot from NE/NH data");
      nf1d_button_widget=w;
      nf1d_field_menu_widget=make_option_menu(NF1DNames,cmd_set_nf1d_field,nf1d_field_mode);
      gtk_box_pack_start(GTK_BOX(sim_nec_controls), nf1d_field_menu_widget, FALSE, FALSE, 0);
      gtk_widget_hide(nf1d_field_menu_widget);
      SET_TT("Choose NE or NH spherical 1-D near-field data for the NF-1D plot");
      nf1d_log_button_widget=gtk_toggle_button_new_with_label("Log");
      gtk_box_pack_start(GTK_BOX(sim_nec_controls), nf1d_log_button_widget, FALSE, FALSE, 0);
      gtk_signal_connect(GTK_OBJECT(nf1d_log_button_widget), "toggled", GTK_SIGNAL_FUNC(toggle2helper), (gpointer)&nf1d_log_scale);
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(nf1d_log_button_widget), nf1d_log_scale);
      gtk_widget_hide(nf1d_log_button_widget);
      SET_TT("Use logarithmic Y scale for the NF-1D plot");
      refresh_nf1d_controls();
      w=make_sparam_trace_menu_button(); gtk_box_pack_start(GTK_BOX(sim_sparam_controls), w, FALSE, FALSE, 0); gtk_widget_show(w);
      SET_TT("Choose Sij traces for Touchstone S-parameter plots");
      w=gtk_toggle_button_new_with_label("S Inter"); gtk_box_pack_start(GTK_BOX(sim_sparam_controls), w, FALSE, FALSE, 0); gtk_widget_show(w);
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(w), sparam_use_inter);
      gtk_signal_connect(GTK_OBJECT(w), "toggled", GTK_SIGNAL_FUNC(cmd_sparam_inter_toggle), NULL);
      SET_TT("Overlay interpolated Touchstone _inter.sNp results on top of normal S-parameter files");

      swap_var_button=gtk_toggle_button_new_with_label("Swap Var"); gtk_box_pack_start(GTK_BOX(toprow), swap_var_button, FALSE, FALSE, 0);
      gtk_signal_connect(GTK_OBJECT(swap_var_button), "toggled", GTK_SIGNAL_FUNC(cmd_swap_var), NULL);
      SET_TT("Plot Y versus swept PA/SY variable at the selected frequency");
      swap_freq_menu=gtk_option_menu_new(); gtk_box_pack_start(GTK_BOX(toprow), swap_freq_menu, FALSE, FALSE, 0);
      SET_TT("Frequency used by Swap Var and by the radiation-pattern selection");
      refresh_swap_controls();

      sim_results_notebook=gtk_notebook_new();
      gtk_notebook_append_page(GTK_NOTEBOOK(sim_results_notebook),sim_nec_controls,gtk_label_new("NEC .out"));
      gtk_notebook_append_page(GTK_NOTEBOOK(sim_results_notebook),sim_sparam_controls,gtk_label_new("S parameter"));
      gtk_signal_connect(GTK_OBJECT(sim_results_notebook),"switch_page",GTK_SIGNAL_FUNC(cmd_sim_results_tab_switch),NULL);
      gtk_widget_show(sim_nec_controls);
      gtk_widget_show(sim_sparam_controls);
      gtk_box_pack_start(GTK_BOX(toprow), sim_results_notebook, FALSE, FALSE, 0);
      gtk_widget_show(sim_results_notebook);

      vbox=gtk_vbox_new(FALSE,0);
      gtk_box_pack_start(GTK_BOX(vbox), toprow, FALSE, FALSE, 0);
      gdraw2=w=gtk_drawing_area_new();
      gtk_drawing_area_size(GTK_DRAWING_AREA(w),win2sizex,win2sizey);
      gtk_widget_set_size_request(w, win2sizex, win2sizey);
      gtk_box_pack_start(GTK_BOX(vbox), w, TRUE, TRUE, 0);
      gtk_widget_show(w);
      GTK_WIDGET_SET_FLAGS(w, GTK_CAN_FOCUS);

      gtk_signal_connect( GTK_OBJECT(w), "configure_event", GTK_SIGNAL_FUNC(resize_event2), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "button_press_event", GTK_SIGNAL_FUNC(buttonpress_event2), NULL);
      gtk_signal_connect( GTK_OBJECT(w), "motion_notify_event", GTK_SIGNAL_FUNC(motion_event2), NULL);
      gtk_signal_connect_after( GTK_OBJECT(w), "key_press_event", GTK_SIGNAL_FUNC(keypress_event2), NULL);
      gtk_widget_set_events( w, GDK_EXPOSURE_MASK | GDK_BUTTON_PRESS_MASK | 
         GDK_BUTTON_MOTION_MASK | GDK_POINTER_MOTION_HINT_MASK |
         GDK_KEY_PRESS_MASK );

      gtk_container_add(GTK_CONTAINER(win2), vbox);
      gtk_widget_show(toprow);
      gtk_widget_show(vbox);
      if (really) {
         gtk_widget_realize(win2);
         gtk_widget_realize(gdraw2);
      } else gtk_widget_realize(gdraw2);

      gtk_widget_grab_focus(gdraw2);

      gtk_window_add_accel_group(GTK_WINDOW(win2), acc);

      ggc2 = gdk_gc_new(w->window);

      gbackg2=gdk_pixmap_new(w->window,win2sizex,win2sizey,gdk_drawable_get_depth(w->window));

      gtk_signal_connect( GTK_OBJECT(w), "expose_event", GTK_SIGNAL_FUNC(expose_event2), NULL);

      set_gefans_window_icon(win2);
      gtk_widget_hide(win2);
      win2_widget=win2;
      if (really) position_side_windows();
   }


   /* ----------- initialize some variables etc. that are needed for direct Xlib drawing ------------ */

   apply_bgmode_colors();
   getcolor(C_WIRE,&c_wire);
   getcolor(C_SURF,&c_surf);
   getcolor(C_BACK,&c_back);
   getcolor(C_GAIN,&c_gain);
   getcolor(C_EXCI,&c_exci); 
   getcolor(C_LOAD,&c_load); 
   getcolor(C_NETW,&c_netw); 
   getcolor(C_INACTIVE,&c_inactive); 
   getcolor(C_EFIELD,&c_efield); 
   getcolor(C_HFIELD,&c_hfield); 
   getcolor(C_POYNTING,&c_poynting); 
   getcolor(C_QPOS,&c_qpos); 
   getcolor(C_QNEG,&c_qneg); 
   getcolor(C_GAIN_LIN,&c_gain_lin);
   getcolor(C_GAIN_LHCP,&c_gain_lhcp);
   getcolor(C_GAIN_RHCP,&c_gain_rhcp);
   get_currents_colors();
   get_gain_colors();
  
   gfont=gdk_font_load(XFONT);
   if (!gfont) gfont=gdk_font_load("fixed");
   if (!gfont) { fprintf(stderr,"Can't load fonts '%s' or 'fixed'.\n",XFONT); exit(1); }
   gfont_small=gdk_font_load("6x10");
   if (!gfont_small) gfont_small=gdk_font_load("5x8");
   if (!gfont_small) gfont_small=gfont;
   gfont_med=gdk_font_load("7x13bold");
   if (!gfont_med) gfont_med=gdk_font_load("7x13");
   if (!gfont_med) gfont_med=gdk_font_load("8x13bold");
   if (!gfont_med) gfont_med=gfont;
   gfont_large=gdk_font_load("12x24");
   if (!gfont_large) gfont_large=gdk_font_load("10x20");
   if (!gfont_large) gfont_large=gdk_font_load("9x15");
   if (!gfont_large) gfont_large=gfont;

   gfont_sim_08=gdk_font_load("6x10");
   if (!gfont_sim_08) gfont_sim_08=gdk_font_load("5x8");
   if (!gfont_sim_08) gfont_sim_08=gfont_small ? gfont_small : gfont;
   gfont_sim_10=gdk_font_load("7x13");
   if (!gfont_sim_10) gfont_sim_10=gdk_font_load("6x13");
   if (!gfont_sim_10) gfont_sim_10=gfont;
   gfont_sim_12=gdk_font_load("8x13bold");
   if (!gfont_sim_12) gfont_sim_12=gdk_font_load("8x13");
   if (!gfont_sim_12) gfont_sim_12=gfont_med ? gfont_med : gfont;
   gfont_sim_14=gdk_font_load("9x15");
   if (!gfont_sim_14) gfont_sim_14=gdk_font_load("9x15bold");
   if (!gfont_sim_14) gfont_sim_14=gfont_sim_12 ? gfont_sim_12 : gfont_large;
   gfont_sim_16=gdk_font_load("10x20");
   if (!gfont_sim_16) gfont_sim_16=gdk_font_load("12x24");
   if (!gfont_sim_16) gfont_sim_16=gfont_large ? gfont_large : gfont_sim_14;

   fontheight=gfont->ascent+gfont->descent;
#ifdef _WIN32
   /* Keep drawing overlay layout close to the Linux 6x10 metric.  The actual
      text rendering on Win32 is handled by compact Pango fonts above. */
   fontheight=10;
#endif

   if (window1open) gdk_gc_set_font(ggc,gfont);
   if (window2open) gdk_gc_set_font(ggc2,gfont);

   if (gdraw1==NULL) gdraw1=gdraw2;
   else if (gdraw2==NULL) gdraw2=gdraw1;

   g_timeout_add( anim_update_interval, (GtkFunction) do_animation, NULL);
}


/* -------------------- main loop (wait for event, process event, redisplay) ------------ */

int *present_redraw=NULL;

int Pending(void)
{
   if (present_redraw==NULL) return 0;
   gtk_main_iteration_do(FALSE);
   return *present_redraw | quit;
}


void mainX(int really)
{
   maininitX(really);
   if (!really) return;
   while (!quit) {
      if (window1open && redraw) {
         present_redraw = &redraw;
         redraw=0;
         redraw_main_window();
      }
      /* Do not redraw hidden side windows.  On Win32/GTK2, keeping redraw2 or
         redraw3 pending for a hidden Sim Results/RP window can keep the custom
         main loop busy and make normal menus appear as Not Responding with
         large NL models loaded.  The show handlers set redraw2/redraw3 again
         when the corresponding side window is opened. */
      if (win3_widget && !GTK_WIDGET_VISIBLE(win3_widget) && redraw3)
         redraw3=0;
      if (win2_widget && !GTK_WIDGET_VISIBLE(win2_widget) && redraw2)
         redraw2=0;

      if (win3_widget && GTK_WIDGET_VISIBLE(win3_widget) && redraw3) {
         present_redraw = &redraw3;
         redraw3=0;
         redraw_radiation_window();
      }
      if (window2open && (!win2_widget || GTK_WIDGET_VISIBLE(win2_widget)) && redraw2) {
         int r=redraw2;
         present_redraw = &redraw2;
         redraw2=0;
         redraw_sim_window(r==2);
      }
      animbusy=0;
      gtk_main_iteration_do(!( (window1open && redraw) ||
                               (window2open && (!win2_widget || GTK_WIDGET_VISIBLE(win2_widget)) && redraw2) ||
                               (win3_widget && GTK_WIDGET_VISIBLE(win3_widget) && redraw3) ));
   }
}

void initX(int *argcp,char **argv)
{
   gtk_init(argcp,&argv);
   /* v1.45: restore v1.22 default window size numbers. */
   winsizex=2*ini_winsize;
   winsizey=2*ini_winsize;
   winsize=(winsizex<winsizey)?winsizex:winsizey;
   win2sizex=(int)(2.05*ini_winsize);
   win2sizey=winsizey;
   winsize3x=640;
   winsize3y=winsizey;
   load_settings_ini_if_present();
}

