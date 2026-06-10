/*  GEFANS - a program for visualizing NEC2 input and output data
 *
 *  Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com
 *
 *  Distributed on the conditions of version 2 of the GPL: see the files
 *  README and COPYING, which accompany this source file.
 *
 *  Main module, which mostly deals with initial setup, (re)reading of
 *  files, and parsing command line options.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <locale.h>
#include <dirent.h>
#ifdef _WIN32
  #include <glib.h>
#endif

#ifdef _WIN32
  #include <windows.h>
#endif

#ifndef NO_GETOPT
  #include <getopt.h>
#endif

#include "gefans.h"
#include "wiregrid_stl2nec_core.h"
#include "wiregrid_msh2nec.h"

extern int stl2nec5_cli_main(int argc, char **argv);
extern int gmsh2nec5_cli_main(int argc, char **argv);
extern int gefans_parallel_main(int argc, char **argv);
extern int gefans_snp_main(int argc, char **argv);
extern int gefans_nec2c_run_serial(const char *input_file, const char *output_file);
extern int gefans_nec2c_run_lapack(const char *input_file, const char *output_file);


#ifdef _WIN32
static void win_attach_parent_console_for_cli(void)
{
   static int done=0;
   if (done) return;
   done=1;
   if (AttachConsole(ATTACH_PARENT_PROCESS)) {
      FILE *f;
      f=freopen("CONOUT$","w",stdout);
      if (f) setvbuf(stdout,NULL,_IONBF,0);
      f=freopen("CONOUT$","w",stderr);
      if (f) setvbuf(stderr,NULL,_IONBF,0);
   }
}
#else
static void win_attach_parent_console_for_cli(void) { }
#endif

#ifdef _WIN32
static void win_ignore_gio_uwp_warning(const gchar *log_domain, GLogLevelFlags log_level, const gchar *message, gpointer user_data)
{
   (void)log_domain;
   (void)log_level;
   (void)message;
   (void)user_data;
}

static void win_suppress_gio_warnings_for_cli_helpers(void)
{
   g_log_set_handler("GLib-GIO", G_LOG_LEVEL_WARNING | G_LOG_FLAG_FATAL | G_LOG_FLAG_RECURSION,
                     win_ignore_gio_uwp_warning, NULL);
}
#else
static void win_suppress_gio_warnings_for_cli_helpers(void) { }
#endif


double extr=0;
double extr_str=0;

int gainscale=GSarrl;
double gainfloor=-35.0;
int gainplot;
double polar_phi_cut=0.0;
double polar_theta_cut=0.0;
int polar_show_3db_beamwidth=0;
char *SMnames[]={"wire","solid","solid+edges",NULL};
int structplot;
int surfacemode=SMsolidedges;
int show_edge_elem=0;
int show_node_elem=0;
int mesh_info_wire_elem=0;
int mesh_info_wire_tag=0;
int mesh_info_wire_seg=0;
int scaleplot=0;
int phasedirlock=0;
double phasephi, phasetheta;
int polarization=POLnone;
int distcor=1;
double phaseoffset=0;
int maxthickness=10;
double current_dbfloor=20.0;
double current_gamma=1.0;
int nearfield_field_mode=0;
int nearfield_comp_mode=0;
int rp_realized_gain_mode=0;
int nearfield_style_mode=2;
double nearfield_floor_db=-40.0;
double nearfield_vec_scale=3.0;
int nearfield_sph_radius_index=0;
double animphase=0;
double animfreq=1.0;
double anim_update_interval=Default_anim_update_interval;
double escale=1;
double hscale=1;
int show_p=1;
int darkbg=0;
double mouse_wheel_zoom_step=1.0;
int large_model_fast_threshold=20000;
int free_3d_trackball_rotation=0;
double gaindb_min=0;
double gaindb_max=0;
double qscale=1;
double iscale=1;

int polarization_is_field_component(void)
{
   return (polarization==POLetheta || polarization==POLephi);
}

const char *display_quantity_label(void)
{
   if (rp_realized_gain_mode && !polarization_is_field_component() && polarization!=POLcolour)
      return "RealGAIN";
   switch (polarization) {
      case POLetheta: return "E(theta)";
      case POLephi:   return "E(phi)";
      default:        return "Tot-gain";
   }
}

const char *display_quantity_units(void)
{
   return polarization_is_field_component() ? "V/m" : "dBi";
}

int g_argc;
char **g_argv;

char *inputfilename;

int vi_source_sel=0;

int window1open=0;
int window2open=0;

char *expeps=NULL;
char *exppng=NULL;


/*---------- global variables, together containing the antenna structure -------------*/

int numwires=0;
int maxwires=1;
Wire *wires=NULL;

int numsurfaces=0;
int maxsurfaces=1;
Surface *surfaces;
int has_ground_plane=0;

int numexcis=0;
int maxexcis=1;
Exci *excis=NULL;

int numloads=0;
int maxloads=1;
Load *loads=NULL;

int numnetws=0;
int maxnetws=1;
Netw *netws=NULL;

/*---------- global variables, together containing the gain distribution -------------*/

int numneco=0;
int maxfreqs=1;
NECoutput *neco=NULL;

int rp_index=-1;       /* index of the entry in neco[] whose radiation pattern is being shown in the 3D plot */
int freqplot_swap_var=0;
double freqplot_swap_freq=-1.0;
int rp_out_index_pref=-1;
int current_read_out_index=-1;
double current_read_sweep_value=0.0;
int current_read_has_sweep_value=0;
char current_read_sweep_var[64]="";
char current_read_sweep_label[128]="";
static int has_ext(const char *path,const char *ext);
static void set_current_output_metadata(const char *path,int outidx);
static int append_auto_outputs_for_nec(const char *necfile);

/*------------------------------------------------------------------------------------*/


void info()
{
   puts("Copyright (C) 2025-2026 Spyros Liolis -- spyros.liolis@gmail.com\n");
   puts("GEFANS comes with ABSOLUTELY NO WARRANTY. This is free software, and you are\n"
        "welcome to redistribute it under the conditions of version 2 of the GNU GPL.\n"
        "For more information: see the file COPYING which should accompany this software.\n");
}

void usage()
{
   puts("Usage: gefans [options] filenames\n"
        "filenames   : names of NEC input and/or output files and also .msh and .stl mesh files.\n"
        "options:\n"
        "  -h or --help : show this information\n"
        "  -i nec_input_file\n"
        "  --stl2nec5 stl_file nec_file\n"
        "  --msh2nec5 msh_file nec_file\n"
        "  --stl_msh2wg [-r wire_radius] [-f fminMHz fmaxMHz] [-n steps] stl_or_msh_file nec_file\n"
        "  -v or --version Version of the gefans\n");
}

static void version_only(void)
{
   printf("GEFANS %s\n", VERSION);
}


void readfile(char *s)
{
   FILE *f;
   f=fopen(s,"r");
   if (!f) {
      /* Missing result files are possible after switching simulation mode
         (for example, running S-parameters removes the old .out).  Treat this
         as no data instead of falling through with a NULL FILE* and crashing. */
      fprintf(stderr,"Can't open \"%s\" for reading\n",s);
      return;
   }
   if (has_ext(s,".out")) set_current_output_metadata(s,current_read_out_index+1);
   if (read_nec_output(f)==1) {    /* try interpreting as output data first */
      rewind(f);
      read_nec_input(f);           /* if data is not output data, try interpreting it as input data */
   }
   fclose(f);
}


void reread(void)
{
   int i;
   int old_rp_index;

   numwires=0;
   numsurfaces=0;
   numexcis=0;
   numloads=0;
   numnetws=0;
   has_ground_plane=0;
   extr=0;
   extr_str=0;
   reset_depth_clip_cache();
   globalmaxdb=-1e30;
   while (numneco>0) {  /* delete all old output data and free the associated Radpattern arrays */
      Radpattern *rp,*rp1;
      Nearfield *nf,*nf1;
      numneco--;
      rp=neco[numneco].rp;
      while (rp) {
         for (i=0;i<rp->numphi;i++) {
            free(rp->gain[i]);
            free(rp->gpo[i]);
         }
         free(rp->gain);
         free(rp->gpo);
         free(rp->gphi);
         free(rp->gtheta);
         free(rp->sin_gphi);
         free(rp->cos_gphi);
         free(rp->sin_gtheta);
         free(rp->cos_gtheta);
         rp1=rp;
         rp=rp->next;
         free(rp1);
      }
      if (neco[numneco].cu) {
         free(neco[numneco].cu->s);
         free(neco[numneco].cu);
      }
      nf=neco[numneco].nf;
      while (nf) {
         nf1=nf;
         nf=nf->next;
         free(nf1);
      }

   }
   old_rp_index=rp_index;
   rp_index=-1;

   current_read_out_index=-1;
   for (i=0;i<g_argc;i++) readfile(g_argv[i]);
   mark_gpo_invalid();
   if (rp_index>=0) {
      if (old_rp_index>=0 && old_rp_index<numneco
            && (neco[old_rp_index].rp || neco[old_rp_index].cu || neco[old_rp_index].nf) ) 
         rp_index=old_rp_index;
      if (rp_index>=0 && rp_index<numneco && (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf))
         process_nec_output(neco+rp_index);
   }
   calcproj();
   calc_vgain();
}


#define Maxopts 100
char *myargv[Maxopts];
int myargc;
double frequency=-1;

static int has_ext(const char *path,const char *ext)
{
   size_t lp, le;
   if (!path || !ext) return 0;
   lp=strlen(path); le=strlen(ext);
   if (lp<le) return 0;
   return strcasecmp(path+lp-le,ext)==0;
}

static char *nec_to_outbase(const char *necfile)
{
   char *base;
   size_t n;
   if (!necfile) return NULL;
   n=strlen(necfile);
   base=mymalloc(n+1);
   strcpy(base,necfile);
   if (n>=4 && strcasecmp(base+n-4,".nec")==0) base[n-4]=0;
   return base;
}

static char *normalise_nec_output_name(const char *necfile)
{
   char *out;
   size_t n;
   if (!necfile) return NULL;
   n=strlen(necfile);
   if (n>=4 && strcasecmp(necfile+n-4,".nec")==0) {
      out=mymalloc(n+1);
      strcpy(out,necfile);
   } else {
      out=mymalloc(n+5);
      sprintf(out,"%s.nec",necfile);
   }
   return out;
}

static void set_current_output_metadata(const char *path,int outidx)
{
   const char *base,*dol,*eq,*dot;
   char tmp[128];
   size_t n;
   current_read_out_index=outidx;
   current_read_has_sweep_value=0;
   current_read_sweep_value=0.0;
   current_read_sweep_var[0]=0;
   current_read_sweep_label[0]=0;
   if (!path) return;
   base=strrchr(path,'/');
   if (!base) base=strrchr(path,'\\');
   base=base ? base+1 : path;
   dol=strchr(base,'$');
   eq=dol ? strchr(dol+1,'=') : NULL;
   dot=strrchr(base,'.');
   /* Default label for the non-parametric output: use the .out basename
      rather than a generic "main" label.  Swept files override it below
      with the shorter var=value label. */
   {
      size_t blen=(size_t)((dot?dot:base+strlen(base))-base);
      if (blen>=sizeof(current_read_sweep_label)) blen=sizeof(current_read_sweep_label)-1;
      memcpy(current_read_sweep_label,base,blen);
      current_read_sweep_label[blen]=0;
   }
   if (dol && eq && (!dot || eq<dot)) {
      n=(size_t)(eq-(dol+1));
      if (n>=sizeof(current_read_sweep_var)) n=sizeof(current_read_sweep_var)-1;
      memcpy(current_read_sweep_var,dol+1,n);
      current_read_sweep_var[n]=0;
      n=(size_t)((dot?dot:base+strlen(base))-(eq+1));
      if (n>=sizeof(tmp)) n=sizeof(tmp)-1;
      memcpy(tmp,eq+1,n);
      tmp[n]=0;
      current_read_sweep_value=atof(tmp);
      current_read_has_sweep_value=1;
      {
         size_t avail = sizeof(current_read_sweep_label);
         snprintf(current_read_sweep_label, avail, "%.*s=%.*s",
                  63, current_read_sweep_var,
                  (int)(avail > 65 ? avail - 65 : 0), tmp);
      }
   }
}

static char *make_out_name_from_nec(const char *necfile)
{
   char *out,*p;
   out=mymalloc(strlen(necfile)+8);
   strcpy(out,necfile);
   p=strrchr(out,'.');
   if (!p) p=out+strlen(out);
   strcpy(p,".out");
   return out;
}

static void add_arg_copy(const char *s)
{
   char *p;
   if (!s || !*s) return;
   p=mymalloc(strlen(s)+1);
   strcpy(p,s);
   g_argv[g_argc++]=p;
}

static int file_exists_readable(const char *s)
{
   FILE *f=fopen(s,"r");
   if (!f) return 0;
   fclose(f);
   return 1;
}

static int cmpstrp(const void *a,const void *b)
{
   const char * const *pa=(const char * const *)a;
   const char * const *pb=(const char * const *)b;
   return strcmp(*pa,*pb);
}

static int append_auto_outputs_for_nec(const char *necfile)
{
   char *exact,*dir,*base_noext,*slash,*name_noext;
   DIR *d;
   struct dirent *de;
   char **matches=NULL;
   int nmatch=0, maxmatch=0, added=0, i;
   size_t prefix_len;

   if (!necfile) return 0;
   exact=make_out_name_from_nec(necfile);
   if (file_exists_readable(exact)) {
      add_arg_copy(exact);
      added++;
   }

   base_noext=nec_to_outbase(necfile);
   slash=strrchr(base_noext,'/');
   if (!slash) slash=strrchr(base_noext,'\\');
   if (slash) {
      size_t dl=(size_t)(slash-base_noext);
      dir=mymalloc(dl+1);
      memcpy(dir,base_noext,dl);
      dir[dl]=0;
      name_noext=slash+1;
      if (!*dir) { free(dir); dir=mymalloc(2); strcpy(dir,"/"); }
   } else {
      dir=mymalloc(2); strcpy(dir,".");
      name_noext=base_noext;
   }
   prefix_len=strlen(name_noext);
   d=opendir(dir);
   if (d) {
      while ((de=readdir(d))!=NULL) {
         const char *nm=de->d_name;
         size_t ln=strlen(nm);
         char *full;
         if (strncmp(nm,name_noext,prefix_len)!=0) continue;
         if (nm[prefix_len]!='$') continue;
         if (ln<5 || strcasecmp(nm+ln-4,".out")!=0) continue;
         full=mymalloc(strlen(dir)+strlen(nm)+3);
         if (!strcmp(dir,".")) sprintf(full,"%s",nm);
         else sprintf(full,"%s/%s",dir,nm);
         if (maxmatch<=nmatch) { maxmatch=maxmatch?2*maxmatch:8; matches=myrealloc(matches,maxmatch*sizeof(char*)); }
         matches[nmatch++]=full;
      }
      closedir(d);
   }
   qsort(matches,nmatch,sizeof(char*),cmpstrp);
   for (i=0;i<nmatch;i++) { add_arg_copy(matches[i]); added++; free(matches[i]); }
   free(matches);
   free(exact); free(base_noext); free(dir);
   return added;
}
static int run_stl2nec5_default(const char *stlfile,const char *necfile)
{
   char *outbase;
   char *argv[4];
   int rc;
   outbase=nec_to_outbase(necfile);
   argv[0]="stl2nec5";
   argv[1]=(char*)stlfile;
   argv[2]=outbase;
   argv[3]=NULL;
   rc=stl2nec5_cli_main(3,argv);
   free(outbase);
   return rc;
}

static int run_msh2nec5_default(const char *mshfile,const char *necfile)
{
   char *outbase;
   char *argv[4];
   int rc;
   outbase=nec_to_outbase(necfile);
   argv[0]="msh2nec5";
   argv[1]=(char*)mshfile;
   argv[2]=outbase;
   argv[3]=NULL;
   rc=gmsh2nec5_cli_main(3,argv);
   free(outbase);
   return rc;
}

static int run_wiregrid_default(const char *meshfile,const char *necfile,double manual_radius,double fmin,double fmax,int steps)
{
   StringBuf sb={0};
   int rc;
   if (steps<1) steps=1;
   if (fmin<=0.0) fmin=30.0;
   if (fmax<=0.0) fmax=fmin;
   if (has_ext(meshfile,".msh"))
      rc=msh_to_nec2(meshfile,necfile,fmin,fmax,steps,"m",0.0,manual_radius,&sb);
   else
      rc=stl_to_nec2(meshfile,necfile,fmin,fmax,steps,"m",0.0,manual_radius,&sb);
   if (sb.data && *sb.data) fputs(sb.data,stderr);
   stringbuf_free(&sb);
   return rc;
}

void process_options(void)
{
   int i;

   if (myargc<=1) return;

   for (i=1;i<myargc;i++) {
      if (!strcmp(myargv[i],"-h") || !strcmp(myargv[i],"--help")) {
         usage();
         exit(0);
      } else if (!strcmp(myargv[i],"-v") || !strcmp(myargv[i],"--version")) {
         version_only();
         exit(0);
      } else if (!strcmp(myargv[i],"-i")) {
         if (i+1>=myargc) {
            fprintf(stderr,"-i requires nec_input_file\n");
            usage();
            exit(1);
         }
         g_argv[g_argc++]=myargv[++i];
         readfile(myargv[i]);
         if (!inputfilename) inputfilename=myargv[i];
         append_auto_outputs_for_nec(myargv[i]);
         reread();
      } else if (!strcmp(myargv[i],"--stl2nec5")) {
         const char *stlfile,*necfile;
         if (i+2>=myargc) {
            fprintf(stderr,"--stl2nec5 requires stl_file and nec_file\n");
            usage();
            exit(1);
         }
         stlfile=myargv[++i];
         necfile=myargv[++i];
         if (run_stl2nec5_default(stlfile,necfile)!=0) {
            fprintf(stderr,"STL to NEC5 conversion failed\n");
            exit(1);
         }
         {
            char *actual_nec=normalise_nec_output_name(necfile);
            g_argv[g_argc++]=actual_nec;
            readfile(actual_nec);
            if (!inputfilename) inputfilename=actual_nec;
         }
      } else if (!strcmp(myargv[i],"--msh2nec5")) {
         const char *mshfile,*necfile;
         if (i+2>=myargc) {
            fprintf(stderr,"--msh2nec5 requires msh_file and nec_file\n");
            usage();
            exit(1);
         }
         mshfile=myargv[++i];
         necfile=myargv[++i];
         if (run_msh2nec5_default(mshfile,necfile)!=0) {
            fprintf(stderr,"MSH to NEC5 conversion failed\n");
            exit(1);
         }
         {
            char *actual_nec=normalise_nec_output_name(necfile);
            g_argv[g_argc++]=actual_nec;
            readfile(actual_nec);
            if (!inputfilename) inputfilename=actual_nec;
         }
      } else if (!strcmp(myargv[i],"--stl_msh2wg")) {
         const char *meshfile,*necfile;
         double manual_radius=0.0, fmin=30.0, fmax=30.0;
         int steps=1;

         while (i+1<myargc && myargv[i+1][0]=='-') {
            if (!strcmp(myargv[i+1],"-r")) {
               char *endp=NULL;
               if (i+2>=myargc) { fprintf(stderr,"--stl_msh2wg -r requires <value>\n"); usage(); exit(1); }
               manual_radius=strtod(myargv[i+2],&endp);
               if (endp==myargv[i+2] || *endp!='\0' || manual_radius<=0.0) {
                  fprintf(stderr,"Invalid wire radius for --stl_msh2wg -r: %s\n", myargv[i+2]); usage(); exit(1);
               }
               i += 2;
            } else if (!strcmp(myargv[i+1],"-f")) {
               char *e1=NULL,*e2=NULL;
               if (i+3>=myargc) { fprintf(stderr,"--stl_msh2wg -f requires fminMHz fmaxMHz\n"); usage(); exit(1); }
               fmin=strtod(myargv[i+2],&e1);
               fmax=strtod(myargv[i+3],&e2);
               if (e1==myargv[i+2] || *e1!='\0' || e2==myargv[i+3] || *e2!='\0' || fmin<=0.0 || fmax<=0.0) {
                  fprintf(stderr,"Invalid frequency range for --stl_msh2wg -f\n"); usage(); exit(1);
               }
               i += 3;
            } else if (!strcmp(myargv[i+1],"-n")) {
               char *endp=NULL;
               long v;
               if (i+2>=myargc) { fprintf(stderr,"--stl_msh2wg -n requires steps\n"); usage(); exit(1); }
               v=strtol(myargv[i+2],&endp,10);
               if (endp==myargv[i+2] || *endp!='\0' || v<1 || v>100000) {
                  fprintf(stderr,"Invalid steps for --stl_msh2wg -n: %s\n", myargv[i+2]); usage(); exit(1);
               }
               steps=(int)v;
               i += 2;
            } else break;
         }

         if (i+2>=myargc) {
            fprintf(stderr,"--stl_msh2wg requires stl_or_msh_file and nec_file\n");
            usage();
            exit(1);
         }
         meshfile=myargv[++i];
         necfile=myargv[++i];
         if (run_wiregrid_default(meshfile,necfile,manual_radius,fmin,fmax,steps)!=0) {
            fprintf(stderr,"MSH/STL to WireGrid conversion failed\n");
            exit(1);
         }
         g_argv[g_argc++]=(char*)necfile;
         readfile((char*)necfile);
         if (!inputfilename) inputfilename=(char*)necfile;
      } else if (myargv[i][0]=='-') {
         fprintf(stderr,"Unknown option: %s\n", myargv[i]);
         usage();
         exit(1);
      } else {
         g_argv[g_argc++]=myargv[i];
         readfile(myargv[i]);
         if (!inputfilename) inputfilename=myargv[i];
         if (has_ext(myargv[i],".nec")) { append_auto_outputs_for_nec(myargv[i]); reread(); }
      }
   }

   if ((theta==0 || theta==90) && (phi==0 || phi==90)) scaleplot=1;
}


void process_optionstring(char *s)
{
   (void)s;
}




void load_selected_files(const char *necfile,const char *outfile)
{
   char *p;
   int different_design;

   different_design = 0;
   if (necfile && *necfile) {
      if (!inputfilename || strcmp(inputfilename,necfile)!=0) different_design = 1;
   } else if (inputfilename) different_design = 1;

   g_argc=0;
   if (necfile && *necfile) {
      p=mymalloc(strlen(necfile)+1);
      strcpy(p,necfile);
      g_argv[g_argc++]=p;
      inputfilename=p;
   } else inputfilename=NULL;

   if (different_design) {
      reset_view_state_for_new_design();
      sparam_mark_dirty();
   }

   (void)outfile;
   if (necfile && *necfile) append_auto_outputs_for_nec(necfile);

   structplot=-1;
   gainplot=-1;
   rp_index=-1;
   rp_out_index_pref=-1;
   freqplot_swap_var=0;
   freqplot_swap_freq=-1.0;
   reread();

   if (rp_index>=0 && rp_index<numneco) {
      if (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf)
         process_nec_output(neco+rp_index);
      if (gainplot<0) {
         if (neco[rp_index].rp==NULL && neco[rp_index].nf!=NULL) gainplot=GPnearfield;
         else {
            int i, foundrp=0, foundnf=0;
            for (i=0;i<numneco;i++) {
               if (neco[i].rp) foundrp=1;
               if (neco[i].nf) foundnf=1;
            }
            if (foundrp) gainplot=GPopaque;
            else if (foundnf) gainplot=GPnearfield;
            else gainplot=GPnone;
         }
      }
   } else {
      gainplot=GPnone;
   }

   if (numwires+numsurfaces>0) {
      if (structplot<0) {
         if (numsurfaces>0) {
            /* For NEC5/NL surface decks, open directly in Surface Mesh so
               surface-specific controls such as front peel zoom are visible
               immediately after loading the file. */
            structplot=SPwires;
            surfacemode=SMsolidedges;
         } else if (rp_index>=0) structplot=SPwires;
         else structplot=SPwires;
      }
   } else {
      int i;
      for (i=0;i<numneco;i++)
         if (neco[i].cu) {
            if (structplot<0 && gainplot<0) structplot=SPcurrents;
            break;
         }
      if (structplot<0) structplot=SPnone;
   }

   if (numneco>1 && rp_index>=0 && neco[rp_index].rp==NULL) { plot2_maxgain=0; plot2_z=1; }

   calcproj();
   calc_vgain();
}


static int geometry_check_count_frequencies(const char *filename)
{
   FILE *f;
   char line[1024];
   int total=0;

   f=fopen(filename,"r");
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

static void geometry_check_reset(void)
{
   numwires=0;
   numsurfaces=0;
   numexcis=0;
   numloads=0;
   numnetws=0;
   has_ground_plane=0;
   extr=0;
   extr_str=0;
}

static void geometry_check_init_storage(void)
{
   if (!wires) wires=mymalloc(maxwires*sizeof(Wire));
   if (!surfaces) surfaces=mymalloc(maxsurfaces*sizeof(Surface));
   if (!excis) excis=mymalloc(maxexcis*sizeof(Exci));
   if (!loads) loads=mymalloc(maxloads*sizeof(Load));
   if (!netws) netws=mymalloc(maxnetws*sizeof(Netw));
   if (!neco) neco=mymalloc(maxfreqs*sizeof(NECoutput));
}

static void geometry_check_update_bbox_point(Point *p,int *have,double *xmin,double *ymin,double *zmin,double *xmax,double *ymax,double *zmax)
{
   if (!*have) {
      *xmin=*xmax=p->x;
      *ymin=*ymax=p->y;
      *zmin=*zmax=p->z;
      *have=1;
      return;
   }
   if (p->x < *xmin) *xmin=p->x;
   if (p->x > *xmax) *xmax=p->x;
   if (p->y < *ymin) *ymin=p->y;
   if (p->y > *ymax) *ymax=p->y;
   if (p->z < *zmin) *zmin=p->z;
   if (p->z > *zmax) *zmax=p->z;
}

static int geometry_check_one(const char *filename)
{
   FILE *f;
   int i,have=0;
   double xmin=0.0,ymin=0.0,zmin=0.0,xmax=0.0,ymax=0.0,zmax=0.0;
   int frequencies;

   geometry_check_reset();
   inputfilename=(char*)filename;
   f=fopen(filename,"r");
   if (!f) {
      fprintf(stderr,"GEOMETRY_CHECK file=%s error=open_failed\n",filename);
      return 1;
   }
   read_nec_input(f);
   fclose(f);

   for (i=0;i<numwires;i++) {
      geometry_check_update_bbox_point(&wires[i].p0,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
      geometry_check_update_bbox_point(&wires[i].p1,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
   }
   for (i=0;i<numsurfaces;i++) {
      geometry_check_update_bbox_point(&surfaces[i].p0,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
      geometry_check_update_bbox_point(&surfaces[i].p1,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
      geometry_check_update_bbox_point(&surfaces[i].p2,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
      if (surfaces[i].type==SU_quad || surfaces[i].type==SU_rect)
         geometry_check_update_bbox_point(&surfaces[i].p3,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
      if (surfaces[i].type==SU_arb)
         geometry_check_update_bbox_point(&surfaces[i].pc,&have,&xmin,&ymin,&zmin,&xmax,&ymax,&zmax);
   }
   frequencies=geometry_check_count_frequencies(filename);

   printf("GEOMETRY_CHECK file=%s segments=%d patches=%d frequencies=%d excitations=%d loads=%d networks=%d ground=%d bbox_min=%.9g,%.9g,%.9g bbox_max=%.9g,%.9g,%.9g\n",
          filename,numwires,numsurfaces,frequencies,numexcis,numloads,numnetws,has_ground_plane,xmin,ymin,zmin,xmax,ymax,zmax);
   return 0;
}

static int geometry_check_main(int argc,char **argv)
{
   int i,ret=0;
   win_attach_parent_console_for_cli();
   setlocale(LC_NUMERIC,"C");
   geometry_check_init_storage();
   if (argc<3) {
      fprintf(stderr,"--geometry-check requires at least one NEC input file\n");
      return 1;
   }
   for (i=2;i<argc;i++) if (geometry_check_one(argv[i])!=0) ret=1;
   fflush(stdout);
   fflush(stderr);
   return ret;
}

int main(int argc,char **argv)
{
   int i;

   if (argc>=2 && !strcmp(argv[1],"--gefans-parallel-helper")) {
      win_suppress_gio_warnings_for_cli_helpers();
      return gefans_parallel_main(argc-1, argv+1);
   }
   if (argc>=2 && !strcmp(argv[1],"--gefans-snp-helper")) {
      win_suppress_gio_warnings_for_cli_helpers();
      return gefans_snp_main(argc-1, argv+1);
   }
   if (argc>=2 && (!strcmp(argv[1],"--gefans-nec2c-helper") || !strcmp(argv[1],"--gefans-nec2c-helper-lapack"))) {
      int use_lapack = !strcmp(argv[1],"--gefans-nec2c-helper-lapack");
      win_attach_parent_console_for_cli();
      if (argc != 4) {
         fprintf(stderr,"Usage: %s %s <input.nec> <output.out>\n", argv[0], argv[1]);
         return 2;
      }
      return use_lapack ? gefans_nec2c_run_lapack(argv[2], argv[3]) : gefans_nec2c_run_serial(argv[2], argv[3]);
   }
   if (argc>=2 && !strcmp(argv[1],"--geometry-check")) {
      return geometry_check_main(argc, argv);
   }

   if (argc==2 && (!strcmp(argv[1],"-h") || !strcmp(argv[1],"--help"))) {
      win_attach_parent_console_for_cli();
      printf("GEFANS %s\n\n",VERSION);
      info();
      usage();
      fflush(stdout);
      fflush(stderr);
      return 0;
   }
   if (argc==2 && (!strcmp(argv[1],"-v") || !strcmp(argv[1],"--version"))) {
      win_attach_parent_console_for_cli();
      version_only();
      fflush(stdout);
      fflush(stderr);
      return 0;
   }

   printf("GEFANS %s\n\n",VERSION);

   inputfilename=NULL;

   setlocale(LC_NUMERIC,"C");

   wires=mymalloc(maxwires*sizeof(Wire));
   surfaces=mymalloc(maxsurfaces*sizeof(Surface));
   excis=mymalloc(maxexcis*sizeof(Exci));
   loads=mymalloc(maxloads*sizeof(Load));
   netws=mymalloc(maxnetws*sizeof(Netw));
   neco=mymalloc(maxfreqs*sizeof(NECoutput));

   structplot=-1;
   gainplot=-1;
   g_argc=0;
   g_argv=mymalloc(Maxopts*sizeof(char*));
   for (i=0;i<argc;i++) myargv[i]=argv[i];
   myargc=argc;
   process_options();

   {
      int gtk_argc=1;
      char *gtk_argv[2];
      gtk_argv[0]=argv[0];
      gtk_argv[1]=NULL;
      initX(&gtk_argc,gtk_argv);
   }

   if (rp_index>=0) {
      if (frequency>=0) rp_index=freqindex(frequency);
      if (rp_index>=0 && rp_index<numneco && (neco[rp_index].rp || neco[rp_index].cu || neco[rp_index].nf))
         process_nec_output(neco+rp_index);
      if (rp_index>=0 && rp_index<numneco && gainplot<0) {
         if (neco[rp_index].rp==NULL && neco[rp_index].nf!=NULL) gainplot=GPnearfield;
         else {
            int foundrp=0, foundnf=0;
            for (i=0;i<numneco;i++) {
               if (neco[i].rp) foundrp=1;
               if (neco[i].nf) foundnf=1;
            }
            if (foundrp) gainplot=GPopaque;
            else if (foundnf) gainplot=GPnearfield;
            else gainplot=GPnone;
         }
      }
   } else {
      gainplot=GPnone;
   }

   window1open=1;
   if (numwires+numsurfaces>0) {
      if (structplot<0) {
         if (rp_index>=0) structplot=SPwires;
         else structplot=SPwires;
      }
   } else {
      for (i=0;i<numneco;i++)
         if (neco[i].cu) {
            if (structplot<0 && gainplot<0) structplot=SPcurrents;
            break;
         }
      if (structplot<0) structplot=SPnone;
   }

   window2open=1;
   if (numneco>1 && rp_index>=0 && neco[rp_index].rp==NULL) { plot2_maxgain=0; plot2_z=1; }

   calcproj();
   calc_vgain();

   mainX(!expeps && !exppng);

   if (expeps) {
      int err;
      if (!window1open && window2open) err=write_postscript(expeps,draw_all2,win2sizex,win2sizey);
      else err=write_postscript(expeps,draw_all,winsizex,winsizey);
      if (err) {
         fprintf(stderr,"Error writing postscript\n");
         return 1;
      }
   }
#ifdef HAVE_LIBPNG
   if (exppng) {
      int err;
      if (!window1open && window2open) {
         err=write_png(2,exppng);
      } else {
         err=write_png(1,exppng);
      }
      if (err) {
         fprintf(stderr,"Error writing PNG file\n");
         return 1;
      }
   }
#endif

   return 0;
}



