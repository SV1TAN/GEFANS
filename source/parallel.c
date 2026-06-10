#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <direct.h>
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define SEP "- - - - - - FREQUENCY - - - - - -"

typedef struct { char **v; size_t n, cap; } StrList;
typedef struct { double *v; size_t n, cap; } DblList;
typedef struct { PROCESS_INFORMATION pi; int gpu; char *outpath; } ProcRec;
typedef struct { ProcRec *v; size_t n, cap; } ProcList;

static int g_debug = 0;

static char *xstrdup(const char *s) { size_t n; char *p; if (!s) s=""; n=strlen(s)+1; p=(char*)malloc(n); if (!p) { fprintf(stderr,"out of memory\n"); exit(2); } memcpy(p,s,n); return p; }
static void die(const char *s) { fprintf(stderr, "Error: %s\n", s); exit(1); }
static void die2(const char *a, const char *b) { fprintf(stderr, "Error: %s%s\n", a?a:"", b?b:""); exit(1); }
static void logmsg(const char *s) { if (g_debug) fprintf(stdout, "%s\n", s); }

static void sl_push(StrList *l, const char *s) { if (l->n==l->cap) { size_t nc=l->cap?l->cap*2:32; char **nv=(char**)realloc(l->v,nc*sizeof(char*)); if(!nv)die("out of memory"); l->v=nv; l->cap=nc; } l->v[l->n++]=xstrdup(s); }
static void sl_free(StrList *l) { size_t i; for(i=0;i<l->n;i++) free(l->v[i]); free(l->v); l->v=NULL; l->n=l->cap=0; }
static int sl_contains(StrList *l, const char *s) { size_t i; for(i=0;i<l->n;i++) if(!strcmp(l->v[i],s)) return 1; return 0; }
static void dl_push(DblList *l, double d) { if (l->n==l->cap) { size_t nc=l->cap?l->cap*2:32; double *nv=(double*)realloc(l->v,nc*sizeof(double)); if(!nv)die("out of memory"); l->v=nv; l->cap=nc; } l->v[l->n++]=d; }
static void dl_free(DblList *l) { free(l->v); l->v=NULL; l->n=l->cap=0; }
static void pl_push(ProcList *l, PROCESS_INFORMATION *pi, int gpu, const char *outpath) { if(l->n==l->cap){ size_t nc=l->cap?l->cap*2:16; ProcRec *nv=(ProcRec*)realloc(l->v,nc*sizeof(ProcRec)); if(!nv)die("out of memory"); l->v=nv; l->cap=nc;} l->v[l->n].pi=*pi; l->v[l->n].gpu=gpu; l->v[l->n].outpath=xstrdup(outpath); l->n++; }
static void pl_remove(ProcList *l, size_t idx) { CloseHandle(l->v[idx].pi.hProcess); CloseHandle(l->v[idx].pi.hThread); free(l->v[idx].outpath); if(idx+1<l->n) memmove(&l->v[idx],&l->v[idx+1],(l->n-idx-1)*sizeof(ProcRec)); l->n--; }
static void pl_free(ProcList *l) { while(l->n) pl_remove(l,0); free(l->v); }

static int starts_ci(const char *s, const char *tok) { size_t i; while(*s && isspace((unsigned char)*s)) s++; for(i=0; tok[i]; i++) if(tolower((unsigned char)s[i])!=tolower((unsigned char)tok[i])) return 0; return s[i]==0 || isspace((unsigned char)s[i]); }
static int is_int_s(const char *s) { if(!s||!*s) return 0; if(*s=='+'||*s=='-') s++; if(!*s) return 0; while(*s){ if(!isdigit((unsigned char)*s)) return 0; s++; } return 1; }
static int is_number_s(const char *s) { char *e=NULL; if(!s||!*s) return 0; strtod(s,&e); return e && *e==0; }

static char *trim_inplace(char *s) { char *e; while(*s && isspace((unsigned char)*s)) s++; e=s+strlen(s); while(e>s && isspace((unsigned char)e[-1])) *--e=0; return s; }

static int is_frequency_sep_line(const char *line) {
    int ndash = 0;
    if(!line || !strstr(line, "FREQUENCY")) return 0;
    for(const char *p=line; *p; ++p) if(*p=='-') ndash++;
    return ndash >= 6;
}

static void tokenize_ws(const char *line, StrList *toks) { char *tmp=xstrdup(line), *p=tmp; while(*p){ while(*p && isspace((unsigned char)*p)) p++; if(!*p) break; { char *st=p; while(*p && !isspace((unsigned char)*p)) p++; if(*p) *p++=0; sl_push(toks,st); } } free(tmp); }

static void tokenize_quoted_last(const char *line, StrList *toks) {
    const char *p=line;
    while(*p){
        while(*p && isspace((unsigned char)*p)) p++;
        if(!*p) break;
        if(*p=='"' || *p=='\'') { char q=*p++; const char *st=p; while(*p && *p!=q) p++; { size_t n=(size_t)(p-st); char *x=(char*)malloc(n+1); if(!x)die("out of memory"); memcpy(x,st,n); x[n]=0; sl_push(toks,x); free(x); } if(*p==q) p++; }
        else { const char *st=p; while(*p && !isspace((unsigned char)*p)) p++; { size_t n=(size_t)(p-st); char *x=(char*)malloc(n+1); if(!x)die("out of memory"); memcpy(x,st,n); x[n]=0; sl_push(toks,x); free(x); } }
    }
}

static char *path_dir_dup(const char *p) { const char *a=strrchr(p,'\\'), *b=strrchr(p,'/'), *s=a>b?a:b; if(!s) return xstrdup("."); { size_t n=(size_t)(s-p); char *r=(char*)malloc(n+1); if(!r)die("out of memory"); memcpy(r,p,n); r[n]=0; return r; } }
static char *path_join2(const char *a, const char *b) { size_t la=strlen(a), lb=strlen(b); int need=(la>0 && a[la-1]!='\\' && a[la-1]!='/'); char *r=(char*)malloc(la+need+lb+1); if(!r)die("out of memory"); sprintf(r,"%s%s%s",a,need?"\\":"",b); return r; }
static int path_exists(const char *p) { DWORD a=GetFileAttributesA(p); return a!=INVALID_FILE_ATTRIBUTES; }
static int is_dir(const char *p) { DWORD a=GetFileAttributesA(p); return a!=INVALID_FILE_ATTRIBUTES && (a&FILE_ATTRIBUTE_DIRECTORY); }
static char *fullpath_dup(const char *p) { DWORD n=GetFullPathNameA(p,0,NULL,NULL); char *buf; if(!n) return xstrdup(p); buf=(char*)malloc(n+2); if(!buf)die("out of memory"); if(!GetFullPathNameA(p,n+1,buf,NULL)){ free(buf); return xstrdup(p);} return buf; }
static int has_path_sep(const char *s) { return strchr(s,'\\') || strchr(s,'/') || strchr(s,':'); }
static char *change_ext_out(const char *p) { char *r=xstrdup(p); char *slash1=strrchr(r,'\\'), *slash2=strrchr(r,'/'), *slash=slash1>slash2?slash1:slash2; char *dot=strrchr(r,'.'); if(dot && (!slash || dot>slash)) strcpy(dot,".out"); else { r=(char*)realloc(r,strlen(r)+5); strcat(r,".out"); } return r; }
static char *quote_cmd_arg(const char *s) { size_t i,n=2; char *r,*o; for(i=0;s[i];i++){ if(s[i]=='"') n+=2; else n++; } r=(char*)malloc(n+1); if(!r)die("out of memory"); o=r; *o++='"'; for(i=0;s[i];i++){ if(s[i]=='"') *o++='\\'; *o++=s[i]; } *o++='"'; *o=0; return r; }
static char *self_exe_path_dup(void) { DWORD n; char buf[4096]; n=GetModuleFileNameA(NULL,buf,sizeof(buf)); if(n>0 && n<sizeof(buf)) return xstrdup(buf); return xstrdup("gefans.exe"); }
#define GEFANS_INTERNAL_NEC2_MARKER "__GEFANS_INTERNAL_NEC2__"
#define GEFANS_INTERNAL_NEC2_LAPACK_PREFIX "__GEFANS_INTERNAL_NEC2_LAPACK__:"

static int is_internal_nec2_lapack_marker(const char *s) { return s && !strncmp(s, GEFANS_INTERNAL_NEC2_LAPACK_PREFIX, strlen(GEFANS_INTERNAL_NEC2_LAPACK_PREFIX)); }
static int internal_nec2_lapack_threads(const char *s) { int n=1; if(is_internal_nec2_lapack_marker(s)) n=atoi(s+strlen(GEFANS_INTERNAL_NEC2_LAPACK_PREFIX)); if(n<1) n=1; if(n>256) n=256; return n; }

static void make_dir_p(const char *p) {
    char *tmp=xstrdup(p), *q;
    for(q=tmp; *q; q++) if(*q=='/') *q='\\';
    for(q=tmp; *q; q++) { if(*q=='\\') { char old=q[1]; *q=0; if(strlen(tmp)>2 && !is_dir(tmp)) CreateDirectoryA(tmp,NULL); *q='\\'; (void)old; } }
    if(!is_dir(tmp) && !CreateDirectoryA(tmp,NULL)) { if(GetLastError()!=ERROR_ALREADY_EXISTS) { fprintf(stderr,"Warning: failed to create directory: %s\n", tmp); } }
    free(tmp);
}

static void delete_tree(const char *dir) {
    char *pat; WIN32_FIND_DATAA fd; HANDLE h;
    DWORD attr;
    if(!dir || !*dir || !is_dir(dir)) return;
    attr=GetFileAttributesA(dir);
    if(attr!=INVALID_FILE_ATTRIBUTES) SetFileAttributesA(dir, attr & ~FILE_ATTRIBUTE_READONLY);
    pat=path_join2(dir,"*"); h=FindFirstFileA(pat,&fd); free(pat);
    if(h!=INVALID_HANDLE_VALUE){
        do {
            char *p;
            if(!strcmp(fd.cFileName,".")||!strcmp(fd.cFileName,"..")) continue;
            p=path_join2(dir,fd.cFileName);
            if(fd.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) {
                delete_tree(p);
                SetFileAttributesA(p,FILE_ATTRIBUTE_NORMAL);
                RemoveDirectoryA(p);
            } else {
                SetFileAttributesA(p,FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(p);
            }
            free(p);
        } while(FindNextFileA(h,&fd));
        FindClose(h);
    }
    SetFileAttributesA(dir,FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryA(dir);
}

static void cleanup_parallel_outdir(const char *outdir) {
    int tries;
    if(!outdir || !*outdir) return;
    for(tries=0; tries<3 && is_dir(outdir); tries++) {
        delete_tree(outdir);
        if(is_dir(outdir)) Sleep(150);
    }
}

static StrList read_lines(const char *path) { StrList lines={0}; FILE *f=fopen(path,"rb"); char buf[8192]; if(!f) die2("cannot open input: ",path); while(fgets(buf,sizeof(buf),f)){ size_t n=strlen(buf); while(n && (buf[n-1]=='\n'||buf[n-1]=='\r')) buf[--n]=0; sl_push(&lines,buf); } fclose(f); return lines; }

static int parse_fr(const char *line, int *N, double *F0, double *DF) {
    char *tmp=xstrdup(line), *t=trim_inplace(tmp); StrList toks={0}; int ok=0;
    if(!starts_ci(t,"FR")){ free(tmp); return 0; }
    tokenize_ws(t,&toks);
    if(toks.n>=7 && is_int_s(toks.v[2])) { *N=atoi(toks.v[2]); *F0=strtod(toks.v[5],NULL); *DF=strtod(toks.v[6],NULL); ok=(*N>0); }
    else if(toks.n>=6 && is_int_s(toks.v[1])) { *N=atoi(toks.v[1]); *F0=strtod(toks.v[4],NULL); *DF=strtod(toks.v[5],NULL); ok=(*N>0); }
    sl_free(&toks); free(tmp); return ok;
}

static void collect_freqs(StrList *lines, DblList *freqs) { size_t i; for(i=0;i<lines->n;i++){ int N=0,j; double F0=0,DF=0; if(parse_fr(lines->v[i],&N,&F0,&DF)) for(j=0;j<N;j++) dl_push(freqs,F0+DF*j); } }

static void collect_nl_files(StrList *lines, StrList *nl) { size_t i; for(i=0;i<lines->n;i++){ char *tmp=xstrdup(lines->v[i]), *t=trim_inplace(tmp); if(starts_ci(t,"NL")){ StrList toks={0}; tokenize_quoted_last(t,&toks); if(toks.n>=2){ const char *last=toks.v[toks.n-1]; if(last[0] && !is_number_s(last) && !sl_contains(nl,last)) sl_push(nl,last); } sl_free(&toks); } free(tmp); } }

static char *resolve_nl(const char *rel, const char *input_dir) {
    if(has_path_sep(rel) && (rel[1]==':' || rel[0]=='\\' || rel[0]=='/')) { if(path_exists(rel)) return xstrdup(rel); die2("NL file not found: ",rel); }
    { char *c1=path_join2(input_dir,rel); if(path_exists(c1)) return c1; free(c1); }
    { char *parent=path_dir_dup(input_dir); char *c2=path_join2(parent,rel); free(parent); if(path_exists(c2)) return c2; free(c2); }
    die2("NL file not found: ",rel); return NULL;
}

static int copy_file_simple(const char *src, const char *dst) { char *dd=path_dir_dup(dst); make_dir_p(dd); free(dd); return CopyFileA(src,dst,FALSE)!=0; }
static long long count_lines_file(const char *path) { FILE *f=fopen(path,"rb"); long long c=0; int ch; if(!f) return 0; while((ch=fgetc(f))!=EOF) if(ch=='\n') c++; fclose(f); return c; }

static void write_single_input(const char *path, StrList *lines, double freq) {
    FILE *f=fopen(path,"wb"); size_t i; if(!f) die2("cannot write: ",path);
    for(i=0;i<lines->n;i++){ int N=0; double F0=0,DF=0; if(parse_fr(lines->v[i],&N,&F0,&DF)) fprintf(f,"FR 0 1 0 0 %.10g 0 0 0 0 0\r\n",freq); else fprintf(f,"%s\r\n",lines->v[i]); }
    fclose(f);
}

static int estimate_segments(StrList *lines) { int in=0, seg=0; size_t i; for(i=0;i<lines->n;i++){ char *tmp=xstrdup(lines->v[i]), *t=trim_inplace(tmp); if(starts_ci(t,"CE")){ in=1; free(tmp); continue; } if(starts_ci(t,"GE")){ free(tmp); break; } if(in && starts_ci(t,"GW")){ StrList toks={0}; tokenize_ws(t,&toks); if(toks.n>=3 && is_int_s(toks.v[2])) seg+=atoi(toks.v[2]); sl_free(&toks); } free(tmp); } return seg>0?seg:1; }

static unsigned long long total_memory_bytes(void) { MEMORYSTATUSEX ms; ms.dwLength=sizeof(ms); if(GlobalMemoryStatusEx(&ms)) return (unsigned long long)ms.ullTotalPhys; return 8ULL*1024ULL*1024ULL*1024ULL; }
static int logical_processors(void) { SYSTEM_INFO si; GetSystemInfo(&si); return si.dwNumberOfProcessors>0?(int)si.dwNumberOfProcessors:1; }

static char *resolve_exe(const char *exe) {
    if(has_path_sep(exe)) { if(path_exists(exe)) return fullpath_dup(exe); die2("nec_exe not found: ",exe); }
    { char buf[4096]; DWORD n=SearchPathA(NULL,exe,NULL,sizeof(buf),buf,NULL); if(n>0 && n<sizeof(buf)) return xstrdup(buf); }
    die2("nec_exe not found in PATH: ",exe); return NULL;
}

static char *env_with_cuda(int gpu) {
    LPCH env=GetEnvironmentStringsA(), p; size_t total=0, addlen=64; char *block,*o; char add[64];
    snprintf(add,sizeof(add),"CUDA_VISIBLE_DEVICES=%d",gpu);
    if(!env) return NULL;
    for(p=env; *p; p+=strlen(p)+1) if(_strnicmp(p,"CUDA_VISIBLE_DEVICES=",21)!=0) total+=strlen(p)+1;
    block=(char*)malloc(total+addlen+2); if(!block) die("out of memory"); o=block;
    for(p=env; *p; p+=strlen(p)+1) if(_strnicmp(p,"CUDA_VISIBLE_DEVICES=",21)!=0) { size_t n=strlen(p)+1; memcpy(o,p,n); o+=n; }
    strcpy(o,add); o+=strlen(o)+1; *o++=0;
    FreeEnvironmentStringsA(env); return block;
}

static char *env_with_nec2_threads(int nth) {
    LPCH env=GetEnvironmentStringsA(), p; size_t total=0, addlen=256; char *block,*o; char a1[64],a2[64],a3[64],a4[80];
    if(nth < 1)
        nth = 1;
    if(nth > 256)
        nth = 256;
    snprintf(a1,sizeof(a1),"OPENBLAS_NUM_THREADS=%d",nth);
    snprintf(a2,sizeof(a2),"GOTO_NUM_THREADS=%d",nth);
    snprintf(a3,sizeof(a3),"OMP_NUM_THREADS=%d",nth);
    snprintf(a4,sizeof(a4),"GEFANS_INTERNAL_NEC2_THREADS=%d",nth);
    if(!env) return NULL;
    for(p=env; *p; p+=strlen(p)+1) {
        if(!_strnicmp(p,"OPENBLAS_NUM_THREADS=",21)) continue;
        if(!_strnicmp(p,"GOTO_NUM_THREADS=",17)) continue;
        if(!_strnicmp(p,"OMP_NUM_THREADS=",16)) continue;
        if(!_strnicmp(p,"GEFANS_INTERNAL_NEC2_THREADS=",28)) continue;
        total+=strlen(p)+1;
    }
    block=(char*)malloc(total+addlen+4); if(!block) die("out of memory"); o=block;
    for(p=env; *p; p+=strlen(p)+1) {
        if(!_strnicmp(p,"OPENBLAS_NUM_THREADS=",21)) continue;
        if(!_strnicmp(p,"GOTO_NUM_THREADS=",17)) continue;
        if(!_strnicmp(p,"OMP_NUM_THREADS=",16)) continue;
        if(!_strnicmp(p,"GEFANS_INTERNAL_NEC2_THREADS=",28)) continue;
        { size_t n=strlen(p)+1; memcpy(o,p,n); o+=n; }
    }
    strcpy(o,a1); o+=strlen(o)+1; strcpy(o,a2); o+=strlen(o)+1; strcpy(o,a3); o+=strlen(o)+1; strcpy(o,a4); o+=strlen(o)+1; *o++=0;
    FreeEnvironmentStringsA(env); return block;
}

static int launch_solver(const char *solver, const char *runDir, const char *inName, const char *outName, int gpu, ProcList *running, const char *outPath) {
    STARTUPINFOA si; PROCESS_INFORMATION pi; char *qsolver=NULL,*qin,*qout,*cmd; DWORD flags=CREATE_NO_WINDOW; char *env=NULL; BOOL ok;
    int solver_is_cmd = (strstr(solver,"--gefans-") || strchr(solver,' ') || strchr(solver,'\"'));
    memset(&si,0,sizeof(si)); memset(&pi,0,sizeof(pi)); si.cb=sizeof(si); si.dwFlags=STARTF_USESHOWWINDOW; si.wShowWindow=SW_HIDE;
    qin=quote_cmd_arg(inName); qout=quote_cmd_arg(outName);
    if(!strcmp(solver, GEFANS_INTERNAL_NEC2_MARKER) || is_internal_nec2_lapack_marker(solver)) {
        char *self=self_exe_path_dup();
        const char *helper = is_internal_nec2_lapack_marker(solver) ? " --gefans-nec2c-helper-lapack " : " --gefans-nec2c-helper ";
        qsolver=quote_cmd_arg(self);
        cmd=(char*)malloc(strlen(qsolver)+strlen(helper)+strlen(qin)+strlen(qout)+3); if(!cmd)die("out of memory");
        sprintf(cmd,"%s%s%s %s",qsolver,helper,qin,qout);
        if(is_internal_nec2_lapack_marker(solver)) env=env_with_nec2_threads(internal_nec2_lapack_threads(solver));
        free(self);
    } else if(solver_is_cmd) {
        cmd=(char*)malloc(strlen(solver)+strlen(qin)+strlen(qout)+3); if(!cmd)die("out of memory");
        sprintf(cmd,"%s %s %s",solver,qin,qout);
    } else {
        qsolver=quote_cmd_arg(solver);
        cmd=(char*)malloc(strlen(qsolver)+strlen(qin)+strlen(qout)+3); if(!cmd)die("out of memory");
        sprintf(cmd,"%s %s %s",qsolver,qin,qout);
    }
    if(gpu>=0 && !env) env=env_with_cuda(gpu);
    ok=CreateProcessA(NULL,cmd,NULL,NULL,FALSE,flags,env,runDir,&si,&pi);
    if(env) free(env);
    if(qsolver) free(qsolver);
    free(qin);
    free(qout);
    free(cmd);
    if(!ok){ fprintf(stderr,"Failed to launch solver in %s (error %lu)\n",runDir,(unsigned long)GetLastError()); return 0; }
    pl_push(running,&pi,gpu,outPath); return 1;
}

static void wait_one(ProcList *running, int *gpu_inflight) {
    size_t i; for(;;){ for(i=0;i<running->n;i++){ DWORD rc=WaitForSingleObject(running->v[i].pi.hProcess,50); if(rc==WAIT_OBJECT_0){ DWORD code=0; GetExitCodeProcess(running->v[i].pi.hProcess,&code); if(code!=0) fprintf(stderr,"Warning: solver process exited with code %lu for %s\n",(unsigned long)code,running->v[i].outpath); if(running->v[i].gpu>=0 && gpu_inflight) { int g=running->v[i].gpu; if(gpu_inflight[g]>0) gpu_inflight[g]--; } pl_remove(running,i); return; } } Sleep(50); } }

static void merge_outputs(const char *merged, const char *outdir, size_t total) {
    FILE *w,*r; char *firstdir,*firstout,buf[8192]; size_t i; int seen;
    w=fopen(merged,"wb"); if(!w) die2("cannot write merged output: ",merged);
    firstdir=(char*)malloc(strlen(outdir)+64); firstout=(char*)malloc(strlen(outdir)+80); if(!firstdir||!firstout)die("out of memory");
    sprintf(firstdir,"%s\\fr1",outdir); sprintf(firstout,"%s\\fr1.out",firstdir);
    r=fopen(firstout,"rb"); if(!r) die2("No fr*.out files produced to merge. Missing: ",firstout);
    while(fgets(buf,sizeof(buf),r)){ if(is_frequency_sep_line(buf)) break; fputs(buf,w); }
    fclose(r);
    for(i=1;i<=total;i++){ char dirbuf[64], outbuf[64]; sprintf(dirbuf,"fr%lu",(unsigned long)i); sprintf(outbuf,"fr%lu.out",(unsigned long)i); free(firstdir); firstdir=path_join2(outdir,dirbuf); free(firstout); firstout=path_join2(firstdir,outbuf); r=fopen(firstout,"rb"); if(!r){ fclose(w); die2("missing output: ",firstout); } seen=0; while(fgets(buf,sizeof(buf),r)){ if(!seen){ if(is_frequency_sep_line(buf)){ seen=1; fputs(buf,w); } } else fputs(buf,w); } fclose(r); }
    free(firstdir); free(firstout); fclose(w);
}

static void fix_fr_count_in_header(const char *merged, int total_steps) {
    StrList lines=read_lines(merged); FILE *f=fopen(merged,"wb"); size_t i; int done=0; char num[32]; snprintf(num,sizeof(num),"%d",total_steps); if(!f){ sl_free(&lines); return; }
    for(i=0;i<lines.n;i++){
        char *ln=lines.v[i];
        if(!done && !is_frequency_sep_line(ln) && strstr(ln,"INPUT LINE") && strstr(ln," FR ")){
            char *p=strstr(ln," FR "); char *q; if(p){ p+=4; while(*p&&isspace((unsigned char)*p))p++; while(*p&&!isspace((unsigned char)*p))p++; while(*p&&isspace((unsigned char)*p))p++; q=p; while(*q&&!isspace((unsigned char)*q))q++; if(q>p){ fwrite(ln,1,(size_t)(p-ln),f); fputs(num,f); fputs(q,f); fputs("\r\n",f); done=1; continue; } }
        }
        fputs(ln,f); fputs("\r\n",f);
    }
    fclose(f); sl_free(&lines);
}

static void usage(const char *p) { fprintf(stderr,"Usage: %s [nec_exe=NAME|nec_exe_cmd=COMMAND|internal_nec2] [threads=N] [debug] [gpu] [gpu_slots=N] input.nec [merged.out]\n",p); }

int main(int argc, char **argv)
{
    const char *nec_exe="nec", *nec_exe_cmd=NULL; char nec2_lapack_marker[96]={0}; int threads=0, gpu_mode=0, gpu_slots=0; const char *infile=NULL, *outfile=NULL; int i;
    char *infull,*inputDir,*outdir,*merged,*nec_path; StrList lines={0}, nl={0}; DblList freqs={0}; long long nl_lines=0; int segments, perCap, concurrency; unsigned long long mem,budget,matrix; ProcList running={0}; int total, queued=0; int numGPUs=2; int *gpu_inflight=NULL;

    for(i=1;i<argc;i++){
        char *a=argv[i];
        if(!strcmp(a,"internal_nec2")) nec_exe_cmd=GEFANS_INTERNAL_NEC2_MARKER;
        else if(!strncmp(a,"internal_nec2_lapack",20)) { int n=1; char *eq=strchr(a,'='); if(eq) n=atoi(eq+1); if(n<1)n=1; if(n>256)n=256; snprintf(nec2_lapack_marker,sizeof(nec2_lapack_marker),"%s%d",GEFANS_INTERNAL_NEC2_LAPACK_PREFIX,n); nec_exe_cmd=nec2_lapack_marker; }
        else if(!strncmp(a,"nec_exe_cmd=",12)) nec_exe_cmd=a+12;
        else if(!strncmp(a,"nec_exe=",8)) nec_exe=a+8;
        else if(!strncmp(a,"threads=",8)) threads=atoi(a+8);
        else if(!strcmp(a,"debug")||!strcmp(a,"DEBUG")) g_debug=1;
        else if(!strcmp(a,"gpu")||!strcmp(a,"-gpu")||!strcmp(a,"gpu=1")) gpu_mode=1;
        else if(!strncmp(a,"gpu_slots=",10)) gpu_slots=atoi(a+10);
        else if(!infile) infile=a;
        else if(!outfile) outfile=a;
        else { usage(argv[0]); return 2; }
    }
    if(!infile){ usage(argv[0]); return 2; }
    if(!path_exists(infile)) die2("Input file not found: ",infile);

    infull=fullpath_dup(infile); inputDir=path_dir_dup(infull); nec_path=nec_exe_cmd ? xstrdup(nec_exe_cmd) : resolve_exe(nec_exe);
    lines=read_lines(infull); collect_freqs(&lines,&freqs); if(freqs.n==0) die2("No FR steps parsed from ",infull);
    collect_nl_files(&lines,&nl);
    for(i=0;i<(int)nl.n;i++){ char *src=resolve_nl(nl.v[i],inputDir); nl_lines+=count_lines_file(src); free(src); }

    outdir=path_join2(inputDir,"sim_results"); cleanup_parallel_outdir(outdir); make_dir_p(outdir);
    if(g_debug){ char msg[256]; snprintf(msg,sizeof(msg),"Using sim_results folder: %s",outdir); logmsg(msg); snprintf(msg,sizeof(msg),"Total steps: %lu",(unsigned long)freqs.n); logmsg(msg); }

    for(i=0;i<(int)freqs.n;i++){
        char frd[64], fin[64]; char *runDir,*inPath; int j;
        snprintf(frd,sizeof(frd),"fr%d",i+1); snprintf(fin,sizeof(fin),"fr%d.in",i+1);
        runDir=path_join2(outdir,frd); make_dir_p(runDir);
        for(j=0;j<(int)nl.n;j++){ char *src=resolve_nl(nl.v[j],inputDir); char *dst=path_join2(runDir,nl.v[j]); if(!copy_file_simple(src,dst)) fprintf(stderr,"Warning: failed to copy NL file %s -> %s\n",src,dst); free(src); free(dst); }
        inPath=path_join2(runDir,fin); write_single_input(inPath,&lines,freqs.v[i]); free(inPath); free(runDir);
    }

    segments=estimate_segments(&lines); mem=total_memory_bytes(); budget=(unsigned long long)(mem*0.80); { long double eff=(long double)segments+(long double)nl_lines; long double mb=eff*eff*16.0L; matrix=(mb>(long double)~0ULL)?~0ULL:(unsigned long long)mb; }
    perCap = matrix? (int)(budget/matrix) : 1; if(perCap<1) perCap=1; if(threads<1) threads=logical_processors(); if(threads<1) threads=1;
    concurrency=threads; if(perCap<concurrency) concurrency=perCap; if((int)freqs.n<concurrency) concurrency=(int)freqs.n; if(concurrency<1) concurrency=1;
    if(gpu_mode){ if(gpu_slots<1) gpu_slots=(threads+numGPUs-1)/numGPUs; if(gpu_slots<1) gpu_slots=1; if(numGPUs*gpu_slots<concurrency) concurrency=numGPUs*gpu_slots; gpu_inflight=(int*)calloc((size_t)numGPUs,sizeof(int)); }

    printf("Windows parallel helper: steps=%lu threads=%d memcap=%d gpu=%s concurrency=%d\n",(unsigned long)freqs.n,threads,perCap,gpu_mode?"on":"off",concurrency); fflush(stdout);

    total=(int)freqs.n;
    while(queued<total || running.n>0){
        while(queued<total && (int)running.n<concurrency){
            int job=queued+1, gpu=-1; char frd[64], fin[64], fout[64]; char *runDir,*outPath;
            if(gpu_mode){ int t, pref=(job-1)%numGPUs, chosen=-1; for(t=0;t<numGPUs;t++){ int g=(pref+t)%numGPUs; if(gpu_inflight[g]<gpu_slots){ chosen=g; break; } } if(chosen<0) break; gpu=chosen; gpu_inflight[gpu]++; }
            snprintf(frd,sizeof(frd),"fr%d",job); snprintf(fin,sizeof(fin),"fr%d.in",job); snprintf(fout,sizeof(fout),"fr%d.out",job);
            runDir=path_join2(outdir,frd); outPath=path_join2(runDir,fout);
            if(g_debug){ char m[512]; snprintf(m,sizeof(m),"[RUN%s%d] %s -> %s",gpu_mode?" GPU":"",gpu,fin,fout); logmsg(m); }
            if(launch_solver(nec_path,runDir,fin,fout,gpu,&running,outPath)) queued++; else { if(gpu>=0) gpu_inflight[gpu]--; }
            free(runDir); free(outPath);
        }
        if(running.n>0) wait_one(&running,gpu_inflight);
    }
    printf("All parallel runs finished. Merging outputs...\n"); fflush(stdout);

    merged = outfile ? fullpath_dup(outfile) : change_ext_out(infull);
    merge_outputs(merged,outdir,freqs.n); fix_fr_count_in_header(merged,(int)freqs.n);
    if(!g_debug) cleanup_parallel_outdir(outdir); else { printf("Merged -> %s\nDebug mode ON - keeping sim_results\n",merged); }

    free(gpu_inflight); pl_free(&running); sl_free(&lines); sl_free(&nl); dl_free(&freqs); free(infull); free(inputDir); free(outdir); free(merged); free(nec_path);
    return 0;
}
#else


#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define SEP "- - - - - - FREQUENCY - - - - - -"

typedef struct {
    char **v;
    size_t n;
    size_t cap;
} StrList;

typedef struct {
    pid_t pid;
    int gpu;
    char *job;
    char *expected_out;
} Child;

typedef struct {
    Child *v;
    size_t n;
    size_t cap;
} ChildList;

static int g_debug = 0;
static pid_t g_pgid = -1;

static void die(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "Error: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s [nec_exe=NAME|nec_exe_cmd=COMMAND|internal_nec2] [threads=N] [debug] [gpu] [gpu_slots=N] input.nec [merged.out]\n", prog);
}

static void logmsg(const char *fmt, ...) {
    if (!g_debug) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    fputc('\n', stdout);
    va_end(ap);
}

static bool is_frequency_sep_line(const char *line) {
    int ndash = 0;
    if (!line || !strstr(line, "FREQUENCY")) return false;
    for (const char *p = line; *p; ++p) if (*p == '-') ndash++;
    return ndash >= 6;
}

static void on_signal(int sig) {
    (void)sig;
    const char msg[] = "\nInterrupted — stopping all jobs...\n";
    write(STDERR_FILENO, msg, sizeof(msg) - 1);
    if (g_pgid > 0) kill(-g_pgid, SIGTERM);
    _exit(130);
}

static void strlist_push(StrList *l, const char *s) {
    if (l->n == l->cap) {
        size_t nc = l->cap ? l->cap * 2 : 16;
        char **nv = realloc(l->v, nc * sizeof(*nv));
        if (!nv) die("out of memory");
        l->v = nv;
        l->cap = nc;
    }
    l->v[l->n] = strdup(s);
    if (!l->v[l->n]) die("out of memory");
    l->n++;
}

static bool strlist_contains(const StrList *l, const char *s) {
    for (size_t i = 0; i < l->n; i++) if (strcmp(l->v[i], s) == 0) return true;
    return false;
}

static void strlist_free(StrList *l) {
    for (size_t i = 0; i < l->n; i++) free(l->v[i]);
    free(l->v);
    l->v = NULL; l->n = l->cap = 0;
}

static void child_push(ChildList *l, pid_t pid, int gpu, const char *job, const char *expected_out) {
    if (l->n == l->cap) {
        size_t nc = l->cap ? l->cap * 2 : 16;
        Child *nv = realloc(l->v, nc * sizeof(*nv));
        if (!nv) die("out of memory");
        l->v = nv;
        l->cap = nc;
    }
    l->v[l->n].pid = pid;
    l->v[l->n].gpu = gpu;
    l->v[l->n].job = job ? strdup(job) : NULL;
    l->v[l->n].expected_out = expected_out ? strdup(expected_out) : NULL;
    if (job && !l->v[l->n].job) die("out of memory");
    if (expected_out && !l->v[l->n].expected_out) die("out of memory");
    l->n++;
}

static Child child_pop_front(ChildList *l) {
    Child c = l->v[0];
    if (l->n > 1) memmove(l->v, l->v + 1, (l->n - 1) * sizeof(*l->v));
    l->n--;
    return c;
}

static bool starts_with_ci_token(const char *line, const char *tok) {
    while (isspace((unsigned char)*line)) line++;
    for (size_t i = 0; tok[i]; i++) {
        if (tolower((unsigned char)line[i]) != tolower((unsigned char)tok[i])) return false;
    }
    char next = line[strlen(tok)];
    return next == '\0' || isspace((unsigned char)next);
}

static char *trim_inplace(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
    return s;
}

static bool is_integer_string(const char *s) {
    if (*s == '+' || *s == '-') s++;
    if (!*s) return false;
    while (*s) { if (!isdigit((unsigned char)*s)) return false; s++; }
    return true;
}

static bool is_number_string(const char *s) {
    if (!s || !*s) return false;
    char *end = NULL;
    errno = 0;
    (void)strtod(s, &end);
    return errno == 0 && end && *trim_inplace(end) == '\0';
}

static bool file_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static char *path_dirname_alloc(const char *path);

static void prepend_dir_to_path(const char *exe_path) {
    char *dir = path_dirname_alloc(exe_path);
    const char *old = getenv("PATH");
    size_t len = strlen(dir) + 1 + (old ? strlen(old) : 0) + 1;
    char *buf = malloc(len);
    if (!buf) {
        free(dir);
        return;
    }
    if (old && *old) snprintf(buf, len, "%s:%s", dir, old);
    else snprintf(buf, len, "%s", dir);
    setenv("PATH", buf, 1);
    free(buf);
    free(dir);
}

static void prepend_solver_lib_to_ldpath(const char *exe_path) {
    char *dir = path_dirname_alloc(exe_path);
    size_t liblen = strlen(dir) + strlen("/lib") + 1;
    char *lib = malloc(liblen);
    char *buf = NULL;
    const char *old = getenv("LD_LIBRARY_PATH");
    struct stat st;
    if (!lib) { free(dir); return; }
    snprintf(lib, liblen, "%s/lib", dir);
    if (stat(lib, &st) != 0 || !S_ISDIR(st.st_mode)) {
        free(lib);
        free(dir);
        return;
    }
    size_t len = strlen(lib) + 1 + (old ? strlen(old) : 0) + 1;
    buf = malloc(len);
    if (!buf) { free(lib); free(dir); return; }
    if (old && *old) snprintf(buf, len, "%s:%s", lib, old);
    else snprintf(buf, len, "%s", lib);
    setenv("LD_LIBRARY_PATH", buf, 1);
    free(buf);
    free(lib);
    free(dir);
}

static bool is_executable(const char *p) {
    return access(p, X_OK) == 0;
}

static void mkdir_p(const char *path) {
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    if (len == 0) return;
    if (tmp[len - 1] == '/') tmp[len - 1] = '\0';
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0775) != 0 && errno != EEXIST) die("cannot create directory %s: %s", tmp, strerror(errno));
            *p = '/';
        }
    }
    if (mkdir(tmp, 0775) != 0 && errno != EEXIST) die("cannot create directory %s: %s", tmp, strerror(errno));
}

static char *path_dirname_alloc(const char *path) {
    char *copy = strdup(path);
    if (!copy) die("out of memory");
    char *slash = strrchr(copy, '/');
    if (!slash) { free(copy); return strdup("."); }
    if (slash == copy) { slash[1] = '\0'; return copy; }
    *slash = '\0';
    return copy;
}

static const char *path_basename_ptr(const char *path) {
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

static char *real_dir_alloc(const char *path) {
    char *dir = path_dirname_alloc(path);
    char *real = realpath(dir, NULL);
    if (!real) die("cannot resolve directory %s: %s", dir, strerror(errno));
    free(dir);
    return real;
}

static char *join2(const char *a, const char *b) {
    char *r = NULL;
    if (asprintf(&r, "%s/%s", a, b) < 0 || !r) die("out of memory");
    return r;
}

static char *shell_quote_arg(const char *s) {
    size_t n=2;
    const char *p;
    char *r,*o;
    for(p=s; *p; ++p) n += (*p=='\'') ? 4 : 1;
    r=(char*)malloc(n+1);
    if(!r) die("out of memory");
    o=r;
    *o++='\'';
    for(p=s; *p; ++p) {
        if(*p=='\'') { memcpy(o,"'\\''",4); o+=4; }
        else *o++=*p;
    }
    *o++='\'';
    *o=0;
    return r;
}


#define GEFANS_INTERNAL_NEC2_MARKER "__GEFANS_INTERNAL_NEC2__"
#define GEFANS_INTERNAL_NEC2_LAPACK_PREFIX "__GEFANS_INTERNAL_NEC2_LAPACK__:"
static int is_internal_nec2_lapack_marker(const char *s) { return s && !strncmp(s, GEFANS_INTERNAL_NEC2_LAPACK_PREFIX, strlen(GEFANS_INTERNAL_NEC2_LAPACK_PREFIX)); }
static int internal_nec2_lapack_threads(const char *s) { int n=1; if(is_internal_nec2_lapack_marker(s)) n=atoi(s+strlen(GEFANS_INTERNAL_NEC2_LAPACK_PREFIX)); if(n<1) n=1; if(n>256) n=256; return n; }
static char *self_exe_path_dup_posix(void) { char buf[4096]; ssize_t n=readlink("/proc/self/exe",buf,sizeof(buf)-1); if(n>0){ buf[n]=0; return strdup(buf); } return strdup("gefans"); }

static char *dirname_path_alloc(const char *p) {
    char *d = path_dirname_alloc(p);
    char *r = strdup(d);
    free(d);
    if (!r) die("out of memory");
    return r;
}

static char *shell_command_first_line(const char *cmd) {
    FILE *fp = popen(cmd, "r");
    if (!fp) return NULL;
    char *line = NULL;
    size_t len = 0;
    ssize_t n = getline(&line, &len, fp);
    pclose(fp);
    if (n < 0) { free(line); return NULL; }
    char *t = trim_inplace(line);
    char *ret = strdup(t);
    free(line);
    return ret;
}


static char *resolve_in_path(const char *name) {
    if (strchr(name, '/')) return is_executable(name) ? realpath(name, NULL) : NULL;
    const char *path = getenv("PATH");
    if (!path) return NULL;
    char *paths = strdup(path);
    if (!paths) die("out of memory");
    char *save = NULL;
    for (char *dir = strtok_r(paths, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
        char *cand = join2(*dir ? dir : ".", name);
        if (is_executable(cand)) {
            char *ret = realpath(cand, NULL);
            if (!ret) ret = strdup(cand);
            free(cand); free(paths);
            return ret;
        }
        free(cand);
    }
    free(paths);
    return NULL;
}

static void copy_file(const char *src, const char *dst) {
    int in = open(src, O_RDONLY);
    if (in < 0) die("failed to open %s: %s", src, strerror(errno));
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0664);
    if (out < 0) die("failed to create %s: %s", dst, strerror(errno));
    char buf[65536];
    ssize_t n;
    while ((n = read(in, buf, sizeof(buf))) > 0) {
        char *p = buf;
        ssize_t rem = n;
        while (rem > 0) {
            ssize_t w = write(out, p, (size_t)rem);
            if (w < 0) die("write failed to %s: %s", dst, strerror(errno));
            p += w; rem -= w;
        }
    }
    if (n < 0) die("read failed from %s: %s", src, strerror(errno));
    close(in); close(out);
}

static int natural_fr_cmp(const void *pa, const void *pb) {
    const char *a = *(const char * const *)pa;
    const char *b = *(const char * const *)pb;
    const char *ba = path_basename_ptr(a);
    const char *bb = path_basename_ptr(b);
    int ia = 0, ib = 0;
    sscanf(ba, "fr%d", &ia);
    sscanf(bb, "fr%d", &ib);
    if (ia != ib) return ia - ib;
    return strcmp(a, b);
}

static void tokenize_ws(char *line, StrList *toks) {
    char *save = NULL;
    for (char *t = strtok_r(line, " \t\r\n", &save); t; t = strtok_r(NULL, " \t\r\n", &save)) strlist_push(toks, t);
}

static void parse_nl_files(const char *infile, StrList *nl_files) {
    FILE *fp = fopen(infile, "r");
    if (!fp) die("cannot open %s", infile);
    char *line = NULL;
    size_t len = 0;
    while (getline(&line, &len, fp) >= 0) {
        if (!starts_with_ci_token(line, "NL")) continue;
        char *lastq = NULL;
        char *p = line;
        while ((p = strchr(p, '"')) != NULL) {
            char *q = strchr(p + 1, '"');
            if (!q) break;
            free(lastq);
            lastq = strndup(p + 1, (size_t)(q - p - 1));
            p = q + 1;
        }
        char *tok = NULL;
        if (lastq) {
            tok = lastq;
        } else {
            char *copy = strdup(line);
            StrList toks = {0};
            tokenize_ws(copy, &toks);
            if (toks.n) tok = strdup(toks.v[toks.n - 1]);
            strlist_free(&toks);
            free(copy);
        }
        if (tok) {
            char *tt = trim_inplace(tok);
            if (*tt && !is_number_string(tt) && !strlist_contains(nl_files, tt)) strlist_push(nl_files, tt);
            free(tok);
        }
    }
    free(line);
    fclose(fp);
}

static void copy_nl_into_dir(const StrList *nl_files, const char *run_dir, const char *input_dir, const char *input_parent) {
    for (size_t i = 0; i < nl_files->n; i++) {
        const char *rel = nl_files->v[i];
        char *src = NULL;
        char *dst = NULL;
        if (rel[0] == '/') {
            if (!file_exists(rel)) die("NL file not found (absolute): %s", rel);
            src = strdup(rel);
            dst = join2(run_dir, rel);  /* matches original script behavior */
        } else {
            char *src1 = join2(input_dir, rel);
            char *src2 = join2(input_parent, rel);
            if (file_exists(src1)) src = strdup(src1);
            else if (file_exists(src2)) src = strdup(src2);
            else die("NL file not found: '%s' (tried '%s' and '%s')", rel, src1, src2);
            dst = join2(run_dir, rel);
            free(src1); free(src2);
        }
        char *dd = dirname_path_alloc(dst);
        mkdir_p(dd);
        copy_file(src, dst);
        free(dd); free(src); free(dst);
    }
}

static void build_frequency_list(const char *infile, double **freqs, size_t *nfreq) {
    FILE *fp = fopen(infile, "r");
    if (!fp) die("cannot open %s", infile);
    char *line = NULL;
    size_t len = 0, cap = 0, n = 0;
    double *arr = NULL;
    while (getline(&line, &len, fp) >= 0) {
        if (!starts_with_ci_token(line, "FR")) continue;
        char *copy = strdup(line);
        StrList toks = {0};
        tokenize_ws(copy, &toks);
        long N = 0;
        double F0 = 0.0, DF = 0.0;
        bool ok = false;
        /* Script-compatible indexing: tokens are zero-based here.
           FR I1 N I2 I3 F0 DF => toks[2], toks[5], toks[6]
           compact form fallback    => toks[1], toks[4], toks[5]
        */
        if (toks.n >= 7 && is_integer_string(toks.v[2])) {
            N = strtol(toks.v[2], NULL, 10);
            if (N > 0) { F0 = strtod(toks.v[5], NULL); DF = strtod(toks.v[6], NULL); ok = true; }
        } else if (toks.n >= 6 && is_integer_string(toks.v[1])) {
            N = strtol(toks.v[1], NULL, 10);
            if (N > 0) { F0 = strtod(toks.v[4], NULL); DF = strtod(toks.v[5], NULL); ok = true; }
        }
        if (ok) {
            for (long i = 0; i < N; i++) {
                if (n == cap) {
                    size_t nc = cap ? cap * 2 : 64;
                    double *nv = realloc(arr, nc * sizeof(*nv));
                    if (!nv) die("out of memory");
                    arr = nv; cap = nc;
                }
                arr[n++] = F0 + DF * (double)i;
            }
        }
        strlist_free(&toks); free(copy);
    }
    free(line); fclose(fp);
    if (n == 0) die("no FR steps parsed from %s", infile);
    *freqs = arr; *nfreq = n;
}

static void create_single_input(const char *infile, const char *outpath, double freq) {
    FILE *in = fopen(infile, "r");
    if (!in) die("cannot open %s", infile);
    FILE *out = fopen(outpath, "w");
    if (!out) die("cannot write %s", outpath);
    char *line = NULL;
    size_t len = 0;
    while (getline(&line, &len, in) >= 0) {
        if (starts_with_ci_token(line, "FR")) {
            fprintf(out, "FR 0 1 0 0 %.10g 0 0 0 0 0\n", freq);
        } else {
            fputs(line, out);
        }
    }
    free(line); fclose(in); fclose(out);
}

static unsigned long long estimate_segments(const char *infile) {
    FILE *fp = fopen(infile, "r");
    if (!fp) die("cannot open %s", infile);
    char *line = NULL;
    size_t len = 0;
    bool in_geom = false;
    unsigned long long segs = 0;
    while (getline(&line, &len, fp) >= 0) {
        if (starts_with_ci_token(line, "CE")) { in_geom = true; continue; }
        if (starts_with_ci_token(line, "GE")) break;
        if (in_geom && starts_with_ci_token(line, "GW")) {
            char *copy = strdup(line);
            StrList toks = {0}; tokenize_ws(copy, &toks);
            if (toks.n >= 3 && is_integer_string(toks.v[2])) segs += strtoull(toks.v[2], NULL, 10);
            strlist_free(&toks); free(copy);
        }
    }
    free(line); fclose(fp);
    return segs ? segs : 1;
}

static unsigned long long get_mem_total_bytes(void) {
    FILE *fp = fopen("/proc/meminfo", "r");
    if (!fp) return 1024ULL * 1024ULL * 1024ULL;
    char key[64]; unsigned long long kb = 0;
    while (fscanf(fp, "%63s %llu", key, &kb) == 2) {
        if (strcmp(key, "MemTotal:") == 0) { fclose(fp); return kb * 1024ULL; }
        int c; while ((c = fgetc(fp)) != '\n' && c != EOF) {}
    }
    fclose(fp);
    return 1024ULL * 1024ULL * 1024ULL;
}

static long get_nproc_all(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? n : 1;
}

static int get_num_gpus(void) {
    FILE *fp = popen("nvidia-smi -L 2>/dev/null", "r");
    if (!fp) return 2;
    char buf[1024]; int n = 0;
    while (fgets(buf, sizeof(buf), fp)) n++;
    pclose(fp);
    return n > 0 ? n : 2;
}

static unsigned long long get_first_gpu_mem_bytes_80pct(void) {
    char *line = shell_command_first_line("nvidia-smi --query-gpu=memory.total --format=csv,noheader,nounits 2>/dev/null | head -n1");
    if (!line || !is_integer_string(line)) { free(line); return (unsigned long long)(12.0 * 1024.0 * 1024.0 * 1024.0); }
    unsigned long long mb = strtoull(line, NULL, 10);
    free(line);
    if (mb == 0) return (unsigned long long)(12.0 * 1024.0 * 1024.0 * 1024.0);
    return (unsigned long long)((double)mb * 1024.0 * 1024.0 * 0.80);
}

static void find_files_two_levels(const char *root, const char *ext, StrList *out) {
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char *sub = join2(root, de->d_name);
        struct stat st;
        if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) {
            DIR *d2 = opendir(sub);
            if (d2) {
                struct dirent *de2;
                while ((de2 = readdir(d2))) {
                    if (de2->d_name[0] == '.') continue;
                    const char *dot = strrchr(de2->d_name, '.');
                    if (dot && strcmp(dot, ext) == 0) {
                        char *p = join2(sub, de2->d_name);
                        strlist_push(out, p);
                        free(p);
                    }
                }
                closedir(d2);
            }
        }
        free(sub);
    }
    closedir(d);
    qsort(out->v, out->n, sizeof(char *), natural_fr_cmp);
}

static int launch_job(const char *nec_exe, const char *in_abs, int debug, int gpu_mode,
                      int num_gpus, int gpu_slots, int *gpu_inflight, int *selected_gpu,
                      char **expected_out_ret) {
    char *run_dir_rel = path_dirname_alloc(in_abs);
    char *run_dir = realpath(run_dir_rel, NULL);
    if (!run_dir) die("cannot resolve run directory %s: %s", run_dir_rel, strerror(errno));
    free(run_dir_rel);
    const char *in_base = path_basename_ptr(in_abs);
    char out_base[256];
    snprintf(out_base, sizeof(out_base), "%s", in_base);
    char *dot = strrchr(out_base, '.');
    /* Request the conventional frN.out output.  Wrappers such as
       aegnec2_wrapper already handle the case where the solver creates the
       same default output name internally. */
    if (dot) strcpy(dot, ".out");
    else strncat(out_base, ".out", sizeof(out_base) - strlen(out_base) - 1);

    int idxnum = 1;
    sscanf(in_base, "fr%d", &idxnum);
    int gsel = -1;
    if (gpu_mode) {
        int pref = (idxnum - 1) % num_gpus;
        for (int t = 0; t < num_gpus; t++) {
            int g = (pref + t) % num_gpus;
            if (gpu_inflight[g] < gpu_slots) { gsel = g; break; }
        }
        if (gsel < 0) { free(run_dir); return 1; }
    }

    char *in_arg = join2(run_dir, in_base);
    char *out_arg = join2(run_dir, out_base);
    if (expected_out_ret) *expected_out_ret = strdup(out_arg);
    if (expected_out_ret && !*expected_out_ret) die("out of memory");

    if (debug) {
        if (gpu_mode) printf("[GPU%d] RUN %s -> %s\n", gsel, in_arg, out_arg);
        else printf("[RUN] %s -> %s\n", in_arg, out_arg);
        fflush(stdout);
    }

    pid_t pid = fork();
    if (pid < 0) die("fork failed: %s", strerror(errno));
    if (pid == 0) {
        if (chdir(run_dir) != 0) { perror("chdir"); _exit(127); }
        /* Avoid stale default outputs from wrapper-based solvers. */
        {
            char stale[256];
            char *stale_abs;
            snprintf(stale, sizeof(stale), "%s", in_base);
            char *sdot = strrchr(stale, '.');
            if (sdot) strcpy(sdot, ".out");
            else strncat(stale, ".out", sizeof(stale)-strlen(stale)-1);
            stale_abs = join2(run_dir, stale);
            unlink(stale_abs);
            unlink(out_arg);
            free(stale_abs);
            {
                char alt[256];
                char *alt_abs;
                snprintf(alt, sizeof(alt), "%s", in_base);
                char *adot = strrchr(alt, '.');
                if (adot) strcpy(adot, "_part.out");
                else strncat(alt, "_part.out", sizeof(alt)-strlen(alt)-1);
                alt_abs = join2(run_dir, alt);
                unlink(alt_abs);
                free(alt_abs);
            }
        }
        if (gpu_mode) {
            char envbuf[64];
            snprintf(envbuf, sizeof(envbuf), "%d", gsel);
            setenv("CUDA_VISIBLE_DEVICES", envbuf, 1);
        }
        /* Wrappers such as aegnec2_wrapper.sh often call the real solver by
           basename (for example "aegnec2").  The GUI command may be launched
           from any directory, so ensure the directory containing the selected
           wrapper/solver is visible in every split-job child. */
        if (!debug) {
            int devnull = open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
        }
        if (!strcmp(nec_exe, GEFANS_INTERNAL_NEC2_MARKER) || is_internal_nec2_lapack_marker(nec_exe)) {
            char *self=self_exe_path_dup_posix();
            if(is_internal_nec2_lapack_marker(nec_exe)) {
                char nbuf[32]; int nth=internal_nec2_lapack_threads(nec_exe);
                snprintf(nbuf,sizeof(nbuf),"%d",nth);
                setenv("OPENBLAS_NUM_THREADS",nbuf,1);
                setenv("GOTO_NUM_THREADS",nbuf,1);
                setenv("OMP_NUM_THREADS",nbuf,1);
                setenv("GEFANS_INTERNAL_NEC2_THREADS",nbuf,1);
                execl(self, self, "--gefans-nec2c-helper-lapack", in_arg, out_arg, (char *)NULL);
            } else {
                execl(self, self, "--gefans-nec2c-helper", in_arg, out_arg, (char *)NULL);
            }
            perror("exec internal nec2");
            free(self);
            _exit(127);
        }
        if (strstr(nec_exe,"--gefans-") || strchr(nec_exe,' ') || strchr(nec_exe,'\"')) {
            char *qin=shell_quote_arg(in_arg);
            char *qout=shell_quote_arg(out_arg);
            char *fullcmd=(char*)malloc(strlen(nec_exe)+strlen(qin)+strlen(qout)+3);
            if(!fullcmd) { perror("malloc"); _exit(127); }
            sprintf(fullcmd,"%s %s %s",nec_exe,qin,qout);
            execl("/bin/sh","sh","-c",fullcmd,(char *)NULL);
            perror("exec sh");
            _exit(127);
        } else {
            prepend_dir_to_path(nec_exe);
            prepend_solver_lib_to_ldpath(nec_exe);
            execl(nec_exe, nec_exe, in_arg, out_arg, (char *)NULL);
            perror("exec");
            _exit(127);
        }
    }
    if (gpu_mode) gpu_inflight[gsel]++;
    *selected_gpu = gsel;
    free(in_arg);
    free(out_arg);
    free(run_dir);
    return (int)pid;
}

static void wait_oldest_child(ChildList *children, int gpu_mode, int *gpu_inflight) {
    Child c = child_pop_front(children);
    int status = 0;
    while (waitpid(c.pid, &status, 0) < 0 && errno == EINTR) {}
    if (gpu_mode && c.gpu >= 0) gpu_inflight[c.gpu]--;
    if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        if (c.expected_out && file_exists(c.expected_out)) {
            logmsg("solver job returned %d for %s, but output exists: %s", WEXITSTATUS(status), c.job ? c.job : "(unknown)", c.expected_out);
        } else {
            die("solver job failed for %s with exit status %d", c.job ? c.job : "(unknown)", WEXITSTATUS(status));
        }
    }
    if (WIFSIGNALED(status)) {
        die("solver job failed for %s with signal %d", c.job ? c.job : "(unknown)", WTERMSIG(status));
    }
    free(c.job);
    free(c.expected_out);
}

static void append_until_sep(FILE *dst, const char *srcfile) {
    FILE *src = fopen(srcfile, "r");
    if (!src) die("cannot open %s", srcfile);
    char *line = NULL; size_t len = 0;
    while (getline(&line, &len, src) >= 0) {
        if (is_frequency_sep_line(line)) break;
        fputs(line, dst);
    }
    free(line); fclose(src);
}

static void append_from_sep(FILE *dst, const char *srcfile) {
    FILE *src = fopen(srcfile, "r");
    if (!src) die("cannot open %s", srcfile);
    char *line = NULL; size_t len = 0; bool p = false;
    while (getline(&line, &len, src) >= 0) {
        if (!p && is_frequency_sep_line(line)) p = true;
        if (p) fputs(line, dst);
    }
    free(line); fclose(src);
}

static bool line_has_fr_header_pattern(const char *line, char **head, char **tail) {
    const char *p = strstr(line, "FR");
    if (!p) return false;
    const char *q = p + 2;
    while (isspace((unsigned char)*q)) q++;
    char *end1 = NULL;
    (void)strtol(q, &end1, 10);
    if (end1 == q) return false;
    while (isspace((unsigned char)*end1)) end1++;
    char *end2 = NULL;
    (void)strtol(end1, &end2, 10);
    if (end2 == end1) return false;
    *head = strndup(line, (size_t)(p + 2 - line));
    *tail = strdup(end2);
    if (!*head || !*tail) die("out of memory");
    return true;
}

static void finalize_fr_header(const char *merged, size_t total_steps) {
    char *tmp = NULL;
    if (asprintf(&tmp, "%s.tmp", merged) < 0) die("out of memory");
    FILE *in = fopen(merged, "r");
    if (!in) die("cannot open %s", merged);
    FILE *out = fopen(tmp, "w");
    if (!out) die("cannot write %s", tmp);
    char nbuf[64];
    snprintf(nbuf, sizeof(nbuf), "%zu", total_steps);
    char *line = NULL; size_t len = 0;
    bool header = true, fr_done = false;
    while (getline(&line, &len, in) >= 0) {
        if (header && is_frequency_sep_line(line)) {
            header = false;
            fputs(line, out);
            continue;
        }
        if (header) {
            char *head = NULL, *tail = NULL;
            if (!fr_done && line_has_fr_header_pattern(line, &head, &tail)) {
                int headLen = (int)strlen(head);
                int L = (int)strlen(nbuf);
                int spaces = 33 - headLen - L;
                if (spaces < 1) spaces = 1;
                fputs(head, out);
                for (int i = 0; i < spaces; i++) fputc(' ', out);
                fputs(nbuf, out);
                fputs(tail, out);
                fr_done = true;
                free(head); free(tail);
                continue;
            }
            if (strstr(line, " FR ")) continue;
            fputs(line, out);
            continue;
        }
        fputs(line, out);
    }
    free(line); fclose(in); fclose(out);
    if (rename(tmp, merged) != 0) die("failed to finalize %s: %s", merged, strerror(errno));
    free(tmp);
}

static void rm_rf(const char *path) {
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        char *p = join2(path, de->d_name);
        struct stat st;
        if (lstat(p, &st) == 0) {
            if (S_ISDIR(st.st_mode)) rm_rf(p);
            else unlink(p);
        }
        free(p);
    }
    closedir(d);
    rmdir(path);
}

int main(int argc, char **argv) {
    const char *nec_exe_arg = "nec";
    const char *nec_exe_cmd_arg = NULL;
    char nec2_lapack_marker[96]={0};
    const char *threads_arg = NULL;
    int gpu_mode = 0;
    const char *gpu_slots_arg = NULL;
    const char *infile = NULL;
    const char *outfile_custom = NULL;

    if (setpgid(0, 0) == 0) g_pgid = getpid();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "internal_nec2") == 0) nec_exe_cmd_arg = GEFANS_INTERNAL_NEC2_MARKER;
        else if (!strncmp(arg, "internal_nec2_lapack", 20)) { int n=1; const char *eq=strchr(arg,'='); if(eq) n=atoi(eq+1); if(n<1)n=1; if(n>256)n=256; snprintf(nec2_lapack_marker,sizeof(nec2_lapack_marker),"%s%d",GEFANS_INTERNAL_NEC2_LAPACK_PREFIX,n); nec_exe_cmd_arg=nec2_lapack_marker; }
        else if (strncmp(arg, "nec_exe_cmd=", 12) == 0) nec_exe_cmd_arg = arg + 12;
        else if (strncmp(arg, "nec_exe=", 8) == 0) nec_exe_arg = arg + 8;
        else if (strncmp(arg, "threads=", 8) == 0) threads_arg = arg + 8;
        else if (strcmp(arg, "gpu") == 0 || strcmp(arg, "-gpu") == 0 || strcmp(arg, "GPU") == 0 || strcmp(arg, "Gpu") == 0 || strcmp(arg, "gpu=1") == 0) gpu_mode = 1;
        else if (strncmp(arg, "gpu_slots=", 10) == 0) gpu_slots_arg = arg + 10;
        else if (strcmp(arg, "debug") == 0 || strcmp(arg, "DEBUG") == 0 || strcmp(arg, "Debug") == 0) g_debug = 1;
        else {
            if (!infile) infile = arg;
            else if (!outfile_custom) outfile_custom = arg;
            else { usage(argv[0]); return 1; }
        }
    }

    if (!infile) { usage(argv[0]); return 1; }
    if (!file_exists(infile)) die("input file not found: %s", infile);

    char *nec_exe = NULL;
    if (nec_exe_cmd_arg) {
        nec_exe = strdup(nec_exe_cmd_arg);
        if (!nec_exe) die("out of memory");
    } else if (!strchr(nec_exe_arg, '/')) {
        nec_exe = resolve_in_path(nec_exe_arg);
        if (!nec_exe) {
            char *script_dir = real_dir_alloc(argv[0]);
            char *cand = join2(script_dir, nec_exe_arg);
            if (is_executable(cand)) nec_exe = realpath(cand, NULL);
            free(cand); free(script_dir);
        }
        if (!nec_exe) die("nec_exe '%s' not found in PATH or program directory.", nec_exe_arg);
    } else {
        if (!is_executable(nec_exe_arg)) die("nec_exe '%s' not executable.", nec_exe_arg);
        nec_exe = realpath(nec_exe_arg, NULL);
        if (!nec_exe) nec_exe = strdup(nec_exe_arg);
    }

    const char *outdir = "sim_results";
    rm_rf(outdir);
    mkdir_p(outdir);

    char *input_dir = real_dir_alloc(infile);
    char *input_parent = real_dir_alloc(input_dir);

    StrList nl_files = {0};
    parse_nl_files(infile, &nl_files);
    if (nl_files.n) {
        logmsg("Found NL card(s). Will copy NL file(s) into each run folder:");
        for (size_t i = 0; i < nl_files.n; i++) logmsg("  NL: %s", nl_files.v[i]);
    }

    double *freqs = NULL;
    size_t total_steps = 0;
    build_frequency_list(infile, &freqs, &total_steps);
    logmsg("Total steps: %zu", total_steps);

    for (size_t i = 0; i < total_steps; i++) {
        char *run_dir = NULL;
        char *in_path = NULL;
        if (asprintf(&run_dir, "%s/fr%zu", outdir, i + 1) < 0 || !run_dir) die("out of memory");
        if (asprintf(&in_path, "%s/fr%zu.nec", run_dir, i + 1) < 0 || !in_path) die("out of memory");
        mkdir_p(run_dir);
        create_single_input(infile, in_path, freqs[i]);
        if (nl_files.n) copy_nl_into_dir(&nl_files, run_dir, input_dir, input_parent);
        free(in_path);
        free(run_dir);
    }
    free(freqs);
    logmsg("Created %zu inputs in %s (per-folder frN/frN.nec).", total_steps, outdir);

    unsigned long long segments = estimate_segments(infile);
    unsigned long long matrix_bytes = segments * segments * 16ULL;
    if (segments != 0 && matrix_bytes / segments / 16ULL != segments) matrix_bytes = ULLONG_MAX / 2;
    unsigned long long mem_bytes = get_mem_total_bytes();
    unsigned long long budget_bytes = (unsigned long long)((double)mem_bytes * 0.80);
    long per_cap = matrix_bytes ? (long)(budget_bytes / matrix_bytes) : 1;
    if (per_cap < 1) per_cap = 1;

    long threads = threads_arg ? strtol(threads_arg, NULL, 10) : get_nproc_all();
    if (threads < 1) threads = 1;

    int num_gpus = 0, gpu_slots = 0;
    if (gpu_mode) {
        num_gpus = get_num_gpus();
        if (gpu_slots_arg) gpu_slots = atoi(gpu_slots_arg);
        else {
            unsigned long long gpu_mem = get_first_gpu_mem_bytes_80pct();
            gpu_slots = matrix_bytes ? (int)(gpu_mem / matrix_bytes) : 1;
            if (gpu_slots < 1) gpu_slots = 1;
            logmsg("Auto gpu_slots from GPU mem: gpu_mem_bytes=%llu matrix_bytes=%llu -> gpu_slots=%d", gpu_mem, matrix_bytes, gpu_slots);
        }
        if (gpu_slots < 1) gpu_slots = 1;
    }

    long concurrency = threads;
    if (per_cap < concurrency) concurrency = per_cap;
    if (gpu_mode) {
        long gpu_cap = (long)num_gpus * (long)gpu_slots;
        if (gpu_cap < concurrency) concurrency = gpu_cap;
    }
    if (concurrency > (long)total_steps) concurrency = (long)total_steps;
    if (concurrency < 1) concurrency = 1;

    logmsg("Threads=%ld  MemCap=%ld  GPUmode=%d (GPUs=%d, slots/GPU=%d)  => Concurrency=%ld", threads, per_cap, gpu_mode, num_gpus, gpu_slots, concurrency);

    StrList jobs = {0};
    find_files_two_levels(outdir, ".nec", &jobs);
    if (jobs.n == 0) die("job list is empty");

    int *gpu_inflight = NULL;
    if (gpu_mode) {
        gpu_inflight = calloc((size_t)num_gpus, sizeof(int));
        if (!gpu_inflight) die("out of memory");
    }
    ChildList children = {0};
    size_t queued = 0, idx = 0, total = jobs.n;

    while (queued < total || children.n > 0) {
        while (queued < total && children.n < (size_t)concurrency) {
            int gsel = -1;
            char *expected_out = NULL;
            int pid_or_slot = launch_job(nec_exe, jobs.v[idx], g_debug, gpu_mode, num_gpus, gpu_slots, gpu_inflight, &gsel, &expected_out);
            if (pid_or_slot == 1) { free(expected_out); break; }
            child_push(&children, (pid_t)pid_or_slot, gsel, jobs.v[idx], expected_out);
            free(expected_out);
            queued++; idx++;
        }
        if (children.n > 0) wait_oldest_child(&children, gpu_mode, gpu_inflight);
    }
    logmsg("All runs finished");

    StrList outs = {0};
    find_files_two_levels(outdir, ".out", &outs);
    if (outs.n == 0) die("no fr*.out files produced to merge.");

    char *merged = NULL;
    if (outfile_custom) merged = strdup(outfile_custom);
    else {
        char *base = strdup(infile);
        char *dot = strrchr(base, '.');
        if (dot) *dot = '\0';
        if (asprintf(&merged, "%s.out", base) < 0) die("out of memory");
        free(base);
    }
    if (!merged) die("out of memory");

    FILE *m = fopen(merged, "w");
    if (!m) die("failed to write header to %s", merged);
    append_until_sep(m, outs.v[0]);
    for (size_t i = 0; i < outs.n; i++) append_from_sep(m, outs.v[i]);
    fclose(m);
    finalize_fr_header(merged, total_steps);

    if (!g_debug) {
        rm_rf(outdir);
    } else {
        logmsg("Merged -> %s", merged);
        logmsg("Debug mode ON — keeping %s", outdir);
    }

    free(merged); free(gpu_inflight); free(children.v);
    strlist_free(&outs); strlist_free(&jobs); strlist_free(&nl_files);
    free(input_dir); free(input_parent); free(nec_exe);
    return 0;
}

#endif /* !_WIN32 */
