// NEC_SnP_extract.c (Linux build)
// Auto-named Touchstone as <nec_basename>.s<N>p
// Default args when omitted:
//   Vz  = 1e-9
//   Z0  = 50
//   inter = cauchy:401:7:1   (also creates <basename>_inter.sNp)
// Disable interpolation with: inter=none  or inter=off
//
// NEW: If you pass inter=cauchy:NP:NF:NS:s (note trailing ":s"),
// the interpolated Touchstone is computed by **interpolating S directly**
// (using the same local Cauchy method) rather than interpolating Y and then
// converting to S. A debug CSV "s_parameters_inter.csv" is dropped in temp/.
//
// Build (Linux):
//   gcc -O2 -std=c11 -D_DEFAULT_SOURCE -o NEC_SnP_extract NEC_SnP_extract.c -lm
//
// Usage:
//   ./NEC_SnP_extract <nec_solver_exe> <input.nec> [<Vz>] [<Z0>] [debug]
//                     [inter=mid|lin:<dMHz>|spline:<dMHz>|cauchy[:np[:nf[:ns][:s]]] | inter=none]
//
// Examples:
//   ./NEC_SnP_extract ./NEC42CL_fast_omp ./design.nec                 # defaults
//   ./NEC_SnP_extract ./NEC42CL_fast_omp ./design.nec inter=cauchy:401:7:1:s

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#ifdef _WIN32
  #include <direct.h>
  #include <io.h>
  #include <windows.h>
  #include <process.h>
  #include <fcntl.h>
  #include <sys/types.h>
  #include <sys/stat.h>
  #ifndef F_OK
  #define F_OK 0
  #endif
  #define MKDIR(path) _mkdir(path)
  #define PATHSEP '\\'
  #define strcasecmp _stricmp
  #define strncasecmp _strnicmp
  #define RMDIR _rmdir
#else
  #include <sys/stat.h>
  #include <unistd.h>
  #include <strings.h>
  #include <dirent.h>
  #define MKDIR(path) mkdir(path, 0775)
  #define PATHSEP '/'
  #define RMDIR rmdir
#endif


#define GEFANS_SNP_INTERNAL_NEC2_MARKER "__GEFANS_SNP_INTERNAL_NEC2__"
#define GEFANS_SNP_INTERNAL_NEC2_PARALLEL_MARKER "__GEFANS_SNP_INTERNAL_NEC2_PARALLEL__"
#define GEFANS_SNP_INTERNAL_NEC2_LAPACK_MARKER "__GEFANS_SNP_INTERNAL_NEC2_LAPACK__"
#define GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK_MARKER "__GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK__"

static int is_internal_nec2_marker(const char *solver)
{
    return solver && (!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_MARKER) ||
                      !strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_MARKER) ||
                      !strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_LAPACK_MARKER) ||
                      !strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK_MARKER));
}

static int internal_nec2_threads_from_env(void)
{
    const char *e = getenv("GEFANS_INTERNAL_NEC2_THREADS");
    int n = e ? atoi(e) : 0;
    if(n < 1) {
        e = getenv("OPENBLAS_NUM_THREADS");
        n = e ? atoi(e) : 0;
    }
    if(n < 1) n = 1;
    if(n > 256) n = 256;
    return n;
}


#ifdef _WIN32
static void win_quote_arg(char* dst, size_t dstsz, const char* src)
{
    size_t i=0,j=0;
    if(!dst || dstsz==0) return;
    dst[j++]='"';
    if(src){
        for(i=0; src[i] && j+3<dstsz; i++){
            if(src[i]=='"') { dst[j++]='\\'; dst[j++]='"'; }
            else dst[j++]=src[i];
        }
    }
    if(j+1<dstsz) dst[j++]='"';
    dst[j]=0;
}

static int run_solver_hidden_win32(const char* solver_abs, const char* in_abs, const char* out_abs)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char qsolver[1600], qin[1600], qout[1600];
    char cmdline[5200];
    DWORD exit_code=1;

    win_quote_arg(qsolver,sizeof(qsolver),solver_abs);
    win_quote_arg(qin,sizeof(qin),in_abs);
    win_quote_arg(qout,sizeof(qout),out_abs);
    snprintf(cmdline,sizeof(cmdline),"%s %s %s",qsolver,qin,qout);

    memset(&si,0,sizeof(si));
    si.cb=sizeof(si);
    HANDLE hnul=CreateFileA("NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);

    si.dwFlags=STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE;
    si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_ERROR_HANDLE);
    memset(&pi,0,sizeof(pi));

    if(!CreateProcessA(solver_abs,cmdline,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){
        DWORD e=GetLastError();
        if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
        fprintf(stderr,"ERROR: CreateProcessA solver failed, GetLastError=%lu: %s\n",(unsigned long)e,solver_abs);
        return -1;
    }
    WaitForSingleObject(pi.hProcess,INFINITE);
    if(!GetExitCodeProcess(pi.hProcess,&exit_code)) exit_code=1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
    return (int)exit_code;
}

static int run_solver_command_hidden_win32(const char* solver_cmd, const char* in_abs, const char* out_abs)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char qin[1600], qout[1600];
    char cmdline[7000];
    DWORD exit_code=1;

    win_quote_arg(qin,sizeof(qin),in_abs);
    win_quote_arg(qout,sizeof(qout),out_abs);
    snprintf(cmdline,sizeof(cmdline),"%s %s %s", solver_cmd, qin, qout);

    memset(&si,0,sizeof(si));
    si.cb=sizeof(si);
    HANDLE hnul=CreateFileA("NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);

    si.dwFlags=STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE;
    si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_ERROR_HANDLE);
    memset(&pi,0,sizeof(pi));

    /* applicationName=NULL is intentional here: solver_cmd may be a full
       command such as "gefans.exe" --gefans-parallel-helper nec_exe=... */
    if(!CreateProcessA(NULL,cmdline,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){
        DWORD e=GetLastError();
        if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
        fprintf(stderr,"ERROR: CreateProcessA solver command failed, GetLastError=%lu: %s\n",(unsigned long)e,cmdline);
        return -1;
    }
    WaitForSingleObject(pi.hProcess,INFINITE);
    if(!GetExitCodeProcess(pi.hProcess,&exit_code)) exit_code=1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
    return (int)exit_code;
}
#endif

// ---------- mkdir -p parent ----------
static void ensure_parent_dir(const char* filepath){
    char tmp[1400]; snprintf(tmp, sizeof(tmp), "%s", filepath);
    char* last_sep = strrchr(tmp, PATHSEP);
#ifdef _WIN32
    char* last_sep2 = strrchr(tmp, '/');
    if(!last_sep || (last_sep2 && last_sep2 > last_sep)) last_sep = last_sep2;
#endif
    if(!last_sep) return;
    *last_sep = '\0';
    if(tmp[0] == '\0') return;

    char cur[1400]; size_t cur_len = 0; cur[0] = '\0';
    const char* p = tmp;
#ifdef _WIN32
    if(strlen(p) >= 2 && p[1] == ':'){
        if (cur_len + 2 < sizeof(cur)) { cur[0] = p[0]; cur[1] = ':'; cur[2] = '\0'; cur_len = 2; }
        p += 2;
    }
#endif
    if (*p == '/' || *p == PATHSEP) {
        if (cur_len + 1 < sizeof(cur)) { cur[cur_len++] = PATHSEP; cur[cur_len] = '\0'; }
        while (*p == '/' || *p == PATHSEP) p++;
    }
    while (*p) {
        const char* next = strchr(p, PATHSEP);
#ifdef _WIN32
        const char* next2 = strchr(p, '/'); if (!next || (next2 && next2 < next)) next = next2;
#endif
        size_t seglen = next ? (size_t)(next - p) : strlen(p);
        if (seglen == 0){ if (next) { p = next + 1; continue; } else break; }
        if (cur_len && cur[cur_len-1] != PATHSEP){ if (cur_len + 1 >= sizeof(cur)) break; cur[cur_len++] = PATHSEP; }
        if (cur_len + seglen >= sizeof(cur)) break;
        memcpy(cur + cur_len, p, seglen); cur_len += seglen; cur[cur_len] = '\0';
        MKDIR(cur);
        if (!next) break; p = next + 1; while (*p == '/' || *p == PATHSEP) p++;
    }
}

#ifndef _WIN32
#include <limits.h>
#endif

static int make_abs_path(const char* in, char* out, size_t cap){
#ifdef _WIN32
    char* r = _fullpath(out, in, (unsigned int)cap);
    return r != NULL;
#else
    char* r = realpath(in, out);
    if(r) return 1;
    char cwd[1024];
    if(!getcwd(cwd, sizeof(cwd))) return 0;
    if (snprintf(out, cap, "%s%c%s", cwd, PATHSEP, in) >= (int)cap) return 0;
    return 1;
#endif
}

// ---------------- utils ----------------
static char* my_strdup(const char* s){ size_t n=strlen(s); char* p=(char*)malloc(n+1); if(!p) return NULL; memcpy(p,s,n+1); return p; }
static char* trim_inplace(char* s){ while(isspace((unsigned char)*s)) s++; if(*s==0) return s; char* e=s+strlen(s)-1; while(e>s&&isspace((unsigned char)*e)) *e--=0; return s; }
static int starts_with_ci(const char* s, const char* p){ while(*p && *s){ if(tolower((unsigned char)*s)!=tolower((unsigned char)*p)) return 0; ++s; ++p; } return *p==0; }

static char* strstr_ci_local(const char* hay, const char* needle){
    if(!hay || !needle) return NULL;
    size_t nl=strlen(needle);
    if(nl==0) return (char*)hay;
    for(const char* p=hay; *p; ++p){
        size_t i=0;
        while(i<nl && p[i] && tolower((unsigned char)p[i])==tolower((unsigned char)needle[i])) i++;
        if(i==nl) return (char*)p;
    }
    return NULL;
}
static int parse_frequency_line_mhz(const char* s, double* fMHz){
    char *p, *q, buf[128];
    int bi=0;
    if(!s || !fMHz) return 0;
    p=strstr_ci_local(s,"FREQUENCY");
    if(!p || !strstr_ci_local(s,"MHZ")) return 0;
    q=strchr(p,'=');
    if(!q) q=strchr(p,':');
    if(!q) return 0;
    q++;
    while(*q && isspace((unsigned char)*q)) q++;
    while(*q && bi<(int)sizeof(buf)-1){
        if(strncasecmp(q,"MHZ",3)==0) break;
        buf[bi++]=*q++;
    }
    buf[bi]=0;
    if(bi==0) return 0;
    *fMHz=strtod(buf,NULL);
    return 1;
}
static void join_path(char *dest, size_t cap, const char *base, const char *name){ if(base&&base[0]) snprintf(dest,cap,"%s%c%s", base, PATHSEP, name); else snprintf(dest,cap,"%s", name); }
static char* slurp(const char* path){ FILE* f=fopen(path,"rb"); if(!f) return NULL; fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); char* b=(char*)malloc((size_t)n+1); if(!b){ fclose(f); return NULL; } if(fread(b,1,(size_t)n,f)!=(size_t)n){ fclose(f); free(b); return NULL; } b[n]=0; fclose(f); return b; }
static int spit(const char* path, const char* text){ FILE* f=fopen(path,"wb"); if(!f) return -1; size_t n=strlen(text); size_t w=fwrite(text,1,n,f); fclose(f); return (int)(w==n?0:-2); }
static int file_exists_nonempty(const char* path){ FILE* f=fopen(path,"rb"); if(!f) return 0; fseek(f,0,SEEK_END); long sz=ftell(f); fclose(f); return sz>0; }
static void make_inter_path(char* out, size_t cap, const char* in){ const char* dot = strrchr(in, '.'); if(!dot){ snprintf(out,cap,"%s_inter", in); return; } size_t stem=(size_t)(dot-in); if(stem>=cap) stem=cap-1; memcpy(out,in,stem); out[stem]=0; snprintf(out+stem,cap-stem,"_inter%s",dot); }
static int tokenize_ws(const char* line, char** toks, int max){
    int c=0; const char* p=line;
    while(*p){
        while(*p && isspace((unsigned char)*p)) p++;
        if(!*p) break; const char* s=p;
        while(*p && !isspace((unsigned char)*p)) p++;
        int len=(int)(p-s);
        if(len>0 && c<max){ toks[c]=(char*)malloc((size_t)len+1); memcpy(toks[c], s, (size_t)len); toks[c][len]=0; c++; }
    }
    return c;
}
static void free_tokens(char** toks, int n){ for(int i=0;i<n;i++) free(toks[i]); }
static int token_is_strict_int(const char* s){
    if(!s || !*s) return 0;
    if(*s=='+' || *s=='-') s++;
    if(!*s) return 0;
    while(*s){ if(!isdigit((unsigned char)*s)) return 0; s++; }
    return 1;
}
static void insert_spaces_before_new_numbers(char* dst, size_t cap, const char* src){
    size_t di=0; for(size_t si=0; src[si] && di+2 < cap; ++si){ char c = src[si];
        if((c=='+' || c=='-') && si>0){ char prev = src[si-1]; if(prev!='e' && prev!='E'){ if(di+1 < cap) dst[di++]=' '; } }
        dst[di++] = c; }
    dst[di]=0;
}


// ---------------- NEC5 shim: blank the extra 3rd field (NO.) in ANTENNA INPUT PARAMETERS without reformatting ----------------
static int nec5_shim_blank_no_field(const char* path){
    // Rewrites file in-place by writing a temp file then replacing original.
    // Only affects numeric data rows inside "ANTENNA INPUT PARAMETERS" section:
    //    TAG  SEG  NO  Vre Vim Ire Iim ...
    // It blanks the 3rd token (NO) by replacing its characters with spaces,
    // preserving fixed-column formatting for 4nec2 / xnecview.
    FILE* fi = fopen(path, "rb");
    if(!fi) return 0;

    char tmp_path[1600];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmpfix", path);
    FILE* fo = fopen(tmp_path, "wb");
    if(!fo){ fclose(fi); return 0; }

    int in_aip = 0;
    int parsed_any = 0;

    char line[4096];
    while(fgets(line, (int)sizeof(line), fi)){
        if(strstr(line, "ANTENNA INPUT PARAMETERS")){
            in_aip = 1;
            parsed_any = 0;
            fputs(line, fo);
            continue;
        }

        if(in_aip){
            // End AIP section when another major section starts (e.g. Wire Currents) after we've seen data.
            if(parsed_any && (strstr(line, "Wire Currents") || (strstr(line, "- - -") && !strstr(line, "ANTENNA INPUT PARAMETERS")))){
                in_aip = 0;
                fputs(line, fo);
                continue;
            }

            // Try to blank the 3rd token only for numeric data rows.
            // We DO NOT trim/rebuild the line; we keep it exactly and just overwrite token3 chars with spaces.
            int i = 0, tok = 0;
            int s3 = -1, e3 = -1;

            // Skip leading spaces
            while(line[i] && (line[i]==' ' || line[i]=='\t')) i++;

            // Data rows should start with digit/+/- (tag)
            if(line[i] && (isdigit((unsigned char)line[i]) || line[i]=='+' || line[i]=='-')){
                while(line[i] && tok < 3){
                    // start token
                    int s = i;
                    while(line[i] && !(line[i]==' ' || line[i]=='\t' || line[i]=='\r' || line[i]=='\n')) i++;
                    int e = i;
                    tok++;
                    if(tok == 3){ s3 = s; e3 = e; break; }
                    while(line[i] && (line[i]==' ' || line[i]=='\t')) i++;
                }
                if(s3 >= 0 && e3 > s3){
                    // Ensure token3 looks like an integer (NO.) and not already a float
                    int okint = 1;
                    for(int k=s3;k<e3;k++){
                        if(!isdigit((unsigned char)line[k]) && line[k] != '+' && line[k] != '-'){
                            okint = 0; break;
                        }
                    }
                    if(okint){
                        for(int k=s3;k<e3;k++) line[k] = ' ';
                        parsed_any = 1;
                    }
                }
            }
        }

        fputs(line, fo);
    }

    fclose(fi);
    fclose(fo);

    // Replace original
#ifdef _WIN32
    remove(path);
    if(rename(tmp_path, path) != 0){
        // fallback: keep tmp
        return 0;
    }
#else
    remove(path);
    if(rename(tmp_path, path) != 0){
        return 0;
    }
#endif
    return 1;
}
// ---------------- complex helpers ----------------
typedef struct { double re, im; } cplx;
static inline cplx C(double r,double i){ cplx z; z.re=r; z.im=i; return z; }
static inline cplx c_add(cplx a,cplx b){ return C(a.re+b.re, a.im+b.im); }
static inline cplx c_sub(cplx a,cplx b){ return C(a.re-b.re, a.im-b.im); }
static inline cplx c_mul(cplx a,cplx b){ return C(a.re*b.re - a.im*b.im, a.re*b.im + a.im*b.re); }
static inline cplx c_div(cplx a,cplx b){ double d=b.re*b.re+b.im*b.im; return C((a.re*b.re+a.im*b.im)/d, (a.im*b.re-a.re*b.im)/d); }
static inline cplx c_lerp(cplx a, cplx b, double t){ return C(a.re + (b.re - a.re)*t, a.im + (b.im - a.im)*t); }

// ---------------- small dense complex matrix inverse (Gauss-Jordan) ----------------
static int cmat_inv(const cplx* Ain, cplx* Ainv, int N){
    int i,j,k; cplx* aug = (cplx*)malloc(sizeof(cplx)*N*(2*N)); if(!aug) return 0;
    for(i=0;i<N;i++) for(j=0;j<N;j++){ aug[i*(2*N)+j] = Ain[i*N+j]; aug[i*(2*N)+N+j] = (i==j)? C(1,0) : C(0,0); }
    for(i=0;i<N;i++){
        int piv=i; double best=aug[i*(2*N)+i].re*aug[i*(2*N)+i].re + aug[i*(2*N)+i].im*aug[i*(2*N)+i].im;
        for(k=i+1;k<N;k++){ cplx v=aug[k*(2*N)+i]; double m=v.re*v.re+v.im*v.im; if(m>best){ best=m; piv=k; } }
        if(best==0){ free(aug); return 0; }
        if(piv!=i){ for(j=0;j<2*N;j++){ cplx tmp=aug[i*(2*N)+j]; aug[i*(2*N)+j]=aug[piv*(2*N)+j]; aug[piv*(2*N)+j]=tmp; } }
        cplx pv = aug[i*(2*N)+i];
        for(j=0;j<2*N;j++) aug[i*(2*N)+j] = c_div(aug[i*(2*N)+j], pv);
        for(k=0;k<N;k++){ if(k==i) continue; cplx f = aug[k*(2*N)+i];
            for(j=0;j<2*N;j++) aug[k*(2*N)+j] = c_sub(aug[k*(2*N)+j], c_mul(f, aug[i*(2*N)+j])); }
    }
    for(i=0;i<N;i++) for(j=0;j<N;j++) Ainv[i*N+j] = aug[i*(2*N)+N+j];
    free(aug); return 1;
}
static int Y_to_S(const cplx* Y, int N, double Z0, cplx* S){
    int i,j,k; cplx *A=(cplx*)malloc(sizeof(cplx)*N*N), *B=(cplx*)malloc(sizeof(cplx)*N*N), *Binv=(cplx*)malloc(sizeof(cplx)*N*N);
    if(!A||!B||!Binv){ free(A); free(B); free(Binv); return 0; }
    for(i=0;i<N;i++) for(j=0;j<N;j++){
        cplx zy = C(Z0*Y[i*N+j].re, Z0*Y[i*N+j].im);
        if(i==j){ A[i*N+j] = c_sub(C(1,0), zy); B[i*N+j] = c_add(C(1,0), zy); }
        else    { A[i*N+j] = C(-zy.re, -zy.im);  B[i*N+j] = zy; }
    }
    cplx* Bwork=(cplx*)malloc(sizeof(cplx)*N*N); memcpy(Bwork,B,sizeof(cplx)*N*N);
    if(!cmat_inv(Bwork, Binv, N)){ free(A); free(B); free(Binv); free(Bwork); return 0; }
    free(Bwork);
    for(i=0;i<N;i++) for(j=0;j<N;j++){
        cplx sum=C(0,0); for(k=0;k<N;k++) sum=c_add(sum,c_mul(A[i*N+k],Binv[k*N+j])); S[i*N+j]=sum; }
    free(A); free(B); free(Binv); return 1;
}

// ---------------- EX parsing ----------------
typedef struct { int line_index; int tag, seg; double Vre, Vim; char ex_t1[64], ex_t2[64], ex_t3[64], ex_t4[64]; int has_std; } EXCard;
typedef struct { EXCard* arr; int n; } EXList;

static int tokenize_ws_one(const char* line, char** t1,char** t2,char** t3,char** t4,double* Vre,double* Vim,int* ok_std){
    char* tmp=my_strdup(line); char* t=trim_inplace(tmp); char* toks[32]={0}; int nt=tokenize_ws(t,toks,32); int ok=0;
    if(nt>=7){ *t1=my_strdup(toks[1]); *t2=my_strdup(toks[2]); *t3=my_strdup(toks[3]); *t4=my_strdup(toks[4]); *Vre=strtod(toks[5],NULL); *Vim=strtod(toks[6],NULL); ok=1; }
    for(int i=0;i<nt;i++) free(toks[i]); free(tmp); *ok_std=ok; return ok;
}
static EXList find_ex_cards(char** lines,int nlines){
    EXList L={0}; int cap=8; L.arr=(EXCard*)malloc(sizeof(EXCard)*cap);
    for(int i=0;i<nlines;i++){
        char* dup=my_strdup(lines[i]); char* t=trim_inplace(dup);
        if(starts_with_ci(t,"EX")){
            EXCard c; memset(&c,0,sizeof(c)); c.line_index=i;
            char *t1=NULL,*t2=NULL,*t3=NULL,*t4=NULL; double Vre=0,Vim=0; int okstd=0;
            okstd=tokenize_ws_one(t,&t1,&t2,&t3,&t4,&Vre,&Vim,&okstd);
            if(okstd){
                snprintf(c.ex_t1,sizeof(c.ex_t1),"%s",t1);
                snprintf(c.ex_t2,sizeof(c.ex_t2),"%s",t2);
                snprintf(c.ex_t3,sizeof(c.ex_t3),"%s",t3);
                snprintf(c.ex_t4,sizeof(c.ex_t4),"%s",t4);
                c.Vre=Vre; c.Vim=Vim; c.tag=(int)strtol(c.ex_t2,NULL,10); c.seg=(int)strtol(c.ex_t3,NULL,10); c.has_std=1;
            }else{
                char* toks[32]={0}; int nt=tokenize_ws(t,toks,32); int ints=0;
                for(int k=1;k<nt;k++){
                    char* e=NULL; long v=strtol(toks[k],&e,10);
                    if(e!=toks[k]){ if(ints==0)c.tag=(int)v; else if(ints==1)c.seg=(int)v; if(++ints>=2) break; }
                }
                if(nt>=3){ c.Vre=strtod(toks[nt-2],NULL); c.Vim=strtod(toks[nt-1],NULL); }
                snprintf(c.ex_t1,sizeof(c.ex_t1),"0"); snprintf(c.ex_t2,sizeof(c.ex_t2),"%d",c.tag); snprintf(c.ex_t3,sizeof(c.ex_t3),"%d",c.seg); snprintf(c.ex_t4,sizeof(c.ex_t4),"0"); c.has_std=1;
                free_tokens(toks,nt);
            }
            if(t1) free(t1); if(t2) free(t2); if(t3) free(t3); if(t4) free(t4);
            if(L.n>=cap){ cap*=2; L.arr=(EXCard*)realloc(L.arr,sizeof(EXCard)*cap); }
            L.arr[L.n++]=c;
        }
        free(dup);
    }
    return L;
}
static char* build_input_srcK(char** lines, int nlines, const EXList exlist, double Vz, int K /*1-based*/){
    size_t total=0; for(int i=0;i<nlines;i++) total += strlen(lines[i]) + 4;
    char* out=(char*)malloc(total+1); out[0]=0;
    for(int i=0;i<nlines;i++){
        char* dup=my_strdup(lines[i]); char* t=trim_inplace(dup);
        if(starts_with_ci(t,"EX")){
            int ex_idx=-1; for(int e=0;e<exlist.n;e++){ if(exlist.arr[e].line_index==i){ ex_idx=e; break; } }
            if(ex_idx>=0 && exlist.arr[ex_idx].has_std){
                double Vre=(ex_idx==(K-1))?exlist.arr[ex_idx].Vre:Vz; double Vim=(ex_idx==(K-1))?exlist.arr[ex_idx].Vim:0.0;
                char buf[512]; snprintf(buf,sizeof(buf),"EX %s %s %s %s %.12g %.12g",
                         exlist.arr[ex_idx].ex_t1,exlist.arr[ex_idx].ex_t2,exlist.arr[ex_idx].ex_t3,exlist.arr[ex_idx].ex_t4,Vre,Vim);
                strcat(out,buf); strcat(out,"\n");
            } else { strcat(out,lines[i]); size_t L=strlen(lines[i]); if(L==0||lines[i][L-1]!='\n') strcat(out,"\n"); }
        } else { strcat(out,lines[i]); size_t L=strlen(lines[i]); if(L==0||lines[i][L-1]!='\n') strcat(out,"\n"); }
        free(dup);
    }
    return out;
}

// -------- Accumulator for Y(f) --------
typedef struct { double fMHz; cplx* Y; int cols_set; } FreqBin;
typedef struct { FreqBin* arr; int n, cap; int N; } FreqAcc;

static void freqacc_init(FreqAcc* A, int N){ A->arr=NULL; A->n=0; A->cap=0; A->N=N; }
static int freqacc_find(FreqAcc* A, double f){ for(int i=0;i<A->n;i++){ if(fabs(A->arr[i].fMHz - f) < 1e-6) return i; } return -1; }
static int freqacc_add(FreqAcc* A, double f){
    if(A->n>=A->cap){ A->cap=A->cap?A->cap*2:16; A->arr=(FreqBin*)realloc(A->arr,sizeof(FreqBin)*A->cap); }
    int N=A->N; A->arr[A->n].fMHz=f; A->arr[A->n].Y=(cplx*)malloc(sizeof(cplx)*N*N);
    for(int i=0;i<N*N;i++) A->arr[A->n].Y[i]=C(NAN,NAN); A->arr[A->n].cols_set=0; return A->n++;
}
static void freqacc_set_col(FreqAcc* A, int idx, int col, const cplx* colvec){ int N=A->N; for(int r=0;r<N;r++) A->arr[idx].Y[r*N+col]=colvec[r]; A->arr[idx].cols_set++; }
static void freqacc_free(FreqAcc* A){ for(int i=0;i<A->n;i++) free(A->arr[i].Y); free(A->arr); }
static int cmp_freqbin(const void* a,const void* b){ const FreqBin* A=(const FreqBin*)a; const FreqBin* B=(const FreqBin*)b; return (A->fMHz>B->fMHz)-(A->fMHz<B->fMHz); }
static void freqacc_sort(FreqAcc* A){ if(A->n>1) qsort(A->arr,(size_t)A->n,sizeof(FreqBin),cmp_freqbin); }

// ---------------- parse output.srcK → Iij / Yij ----------------
static void parse_output_file_Iij(const char* out_path, int i_index, int Nports, double Vre_i, double Vim_i, FILE* fcsv, FreqAcc* accum){
    char* txt=slurp(out_path); if(!txt){ fprintf(stderr,"Warning: cannot read %s\n", out_path); return; }
    int cap=1024,nlines=0; char** lines=(char**)malloc(sizeof(char*)*cap);
    char* p=txt,*st=txt; while(*p){ if(*p=='\n'){ int len=(int)(p-st); char* ln=(char*)malloc((size_t)len+1); memcpy(ln,st,(size_t)len); ln[len]=0;
            if(nlines>=cap){ cap*=2; lines=(char**)realloc(lines,sizeof(char*)*cap);} lines[nlines++]=ln; st=p+1; } p++; }
    if(st<txt+strlen(txt)){ int len=(int)((txt+strlen(txt))-st); char* ln=(char*)malloc((size_t)len+1); memcpy(ln,st,(size_t)len); ln[len]=0;
        if(nlines>=cap){ cap*=2; lines=(char**)realloc(lines,sizeof(char*)*cap);} lines[nlines++]=ln; }

    double cur_freq=0.0; int have_freq=0, in_AIP=0, j_row=0;
    double den=Vre_i*Vre_i + Vim_i*Vim_i; cplx* colY=(cplx*)malloc(sizeof(cplx)*Nports);

    for(int li=0; li<nlines; ++li){
        char* s=lines[li];
        if(parse_frequency_line_mhz(s, &cur_freq)){
            have_freq=1; in_AIP=0; j_row=0; continue;
        }
        if(strstr(s,"ANTENNA INPUT PARAMETERS")){ in_AIP=1; j_row=0; continue; }
        if(in_AIP){
            if(j_row>=Nports){ in_AIP=0; continue; }
            char* dup=my_strdup(s); char* t=trim_inplace(dup);
            if(!*t){ free(dup); continue; }
            if(!isdigit((unsigned char)*t) && *t!='+' && *t!='-'){ free(dup); continue; }
            char spaced[2048]; insert_spaces_before_new_numbers(spaced,sizeof(spaced),t);
            char* toks[128]={0}; int nt=tokenize_ws(spaced,toks,128);
            if(nt>=6){
                /* NEC4 rows are normally:
                   TAG SEG Vre Vim Ire Iim ...
                   NEC5 rows add a NO. field after SEG:
                   TAG SEG NO Vre Vim Ire Iim ...
                   Earlier code relied on nec5_shim_blank_no_field() to rewrite
                   the output before parsing.  On Windows, especially when the
                   hidden internal parallel helper is used, that rewrite can be
                   skipped/fail if the file is still briefly locked.  Then the
                   parser reads Vim/Ire as Ire/Iim and produces an almost-|S|=1
                   bogus Touchstone result.  Detect the NEC5 NO. token directly
                   so parsing is correct even if the shim does not run. */
                int cur_idx = 4;
                if(nt>=7 && token_is_strict_int(toks[2])) cur_idx = 5;
                if(cur_idx+1 < nt){
                    double Ire=strtod(toks[cur_idx],NULL), Iim=strtod(toks[cur_idx+1],NULL);
                    j_row++; double Yre=NAN,Yim=NAN; if(den>0){ Yre=(Ire*Vre_i+Iim*Vim_i)/den; Yim=(Iim*Vre_i-Ire*Vim_i)/den; }
                    if(have_freq && fcsv){ fprintf(fcsv,"%.6f,%d,%d,%.12e,%.12e,%.12e,%.12e,%.12e,%.12e\n",cur_freq,i_index,j_row,Vre_i,Vim_i,Ire,Iim,Yre,Yim); }
                    if(have_freq){ int idx=freqacc_find(accum,cur_freq); if(idx<0) idx=freqacc_add(accum,cur_freq); colY[j_row-1]=C(Yre,Yim); if(j_row==Nports){ freqacc_set_col(accum,idx,i_index-1,colY); } }
                }
            }
            free_tokens(toks,nt); free(dup);
        }
    }
    free(colY); for(int i=0;i<nlines;i++) free(lines[i]); free(lines); free(txt);
}


// -------- recursive temp cleanup --------
static int path_is_dir_snp(const char *path)
{
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    return (a != INVALID_FILE_ATTRIBUTES) && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static void delete_tree_snp(const char *dir)
{
    if(!dir || !*dir || !path_is_dir_snp(dir)) return;
#ifdef _WIN32
    {
        char pat[1600];
        WIN32_FIND_DATAA fd;
        HANDLE h;
        DWORD attr = GetFileAttributesA(dir);
        if(attr != INVALID_FILE_ATTRIBUTES) SetFileAttributesA(dir, attr & ~FILE_ATTRIBUTE_READONLY);
        snprintf(pat, sizeof(pat), "%s%c*", dir, PATHSEP);
        h = FindFirstFileA(pat, &fd);
        if(h != INVALID_HANDLE_VALUE){
            do {
                char child[1600];
                if(!strcmp(fd.cFileName,".") || !strcmp(fd.cFileName,"..")) continue;
                snprintf(child, sizeof(child), "%s%c%s", dir, PATHSEP, fd.cFileName);
                if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY){
                    delete_tree_snp(child);
                    SetFileAttributesA(child, FILE_ATTRIBUTE_NORMAL);
                    RemoveDirectoryA(child);
                } else {
                    SetFileAttributesA(child, FILE_ATTRIBUTE_NORMAL);
                    DeleteFileA(child);
                }
            } while(FindNextFileA(h, &fd));
            FindClose(h);
        }
        SetFileAttributesA(dir, FILE_ATTRIBUTE_NORMAL);
        RemoveDirectoryA(dir);
    }
#else
    {
        DIR *d = opendir(dir);
        struct dirent *de;
        if(d){
            while((de = readdir(d)) != NULL){
                char child[1600];
                if(!strcmp(de->d_name,".") || !strcmp(de->d_name,"..")) continue;
                snprintf(child, sizeof(child), "%s%c%s", dir, PATHSEP, de->d_name);
                if(path_is_dir_snp(child)) delete_tree_snp(child);
                else unlink(child);
            }
            closedir(d);
        }
        rmdir(dir);
    }
#endif
}

static void cleanup_snp_tempdir_tree(const char *tempdir)
{
    int tries;
    if(!tempdir || !*tempdir) return;
#ifdef _WIN32
    for(tries=0; tries<3 && path_is_dir_snp(tempdir); tries++){
        delete_tree_snp(tempdir);
        if(path_is_dir_snp(tempdir)) Sleep(150);
    }
#else
    (void)tries;
    delete_tree_snp(tempdir);
#endif
}

// -------- temp cleanup & CSV dumps --------
static void remove_temp_files(const char* tempdir, int N){
    (void)N;
    cleanup_snp_tempdir_tree(tempdir);
}
static void dump_Y_csv(const char* path, const FreqAcc* A){
    FILE* fy=fopen(path,"wb"); if(!fy){ fprintf(stderr,"Cannot write %s\n", path); return; }
    fprintf(fy,"Freq_MHz,i,j,Y_real,Y_imag\n"); int N=A->N;
    for(int b=0;b<A->n;b++){
        double f=A->arr[b].fMHz; const cplx* Y=A->arr[b].Y; int bad=0;
        for(int q=0;q<N*N;q++){ if(isnan(Y[q].re)||isnan(Y[q].im)){ bad=1; break; } }
        if(bad) continue;
        for(int i=0;i<N;i++) for(int j=0;j<N;j++) fprintf(fy,"%.6f,%d,%d,%.12e,%.12e\n",f,i+1,j+1,Y[i*N+j].re,Y[i*N+j].im);
    }
    fclose(fy);
}
static void dump_S_csv(const char* path, const FreqAcc* A){
    FILE* fs=fopen(path,"wb"); if(!fs){ fprintf(stderr,"Cannot write %s\n", path); return; }
    fprintf(fs,"Freq_MHz,i,j,S_real,S_imag\n"); int N=A->N;
    for(int b=0;b<A->n;b++){
        double f=A->arr[b].fMHz; const cplx* S=A->arr[b].Y; int bad=0;
        for(int q=0;q<N*N;q++){ if(isnan(S[q].re)||isnan(S[q].im)){ bad=1; break; } }
        if(bad) continue;
        for(int i=0;i<N;i++) for(int j=0;j<N;j++) fprintf(fs,"%.6f,%d,%d,%.12e,%.12e\n",f,i+1,j+1,S[i*N+j].re,S[i*N+j].im);
    }
    fclose(fs);
}

// ================== Interpolation helpers ==================
typedef enum { INTER_NONE=0, INTER_MID=1, INTER_LIN=2, INTER_SPLINE=3, INTER_CAUCHY=4 } InterMode;
typedef struct { InterMode mode; double stepMHz; int np; int nf; int ns; int on_S; } InterSpec; // on_S=1 → interpolate S directly

static InterSpec parse_inter_arg(const char* s){
    InterSpec sp;
    sp.mode   = INTER_MID;
    sp.stepMHz= 0.0;
    sp.np     = 200;
    sp.nf     = 7;
    sp.ns     = 1;
    sp.on_S   = 0;

    if(!s || !*s) return sp;

    const char* eq = strchr(s, '=');
    if(!eq) return sp;
    const char* kind = eq + 1;

    if(strncasecmp(kind,"none",4)==0 || strncasecmp(kind,"off",3)==0){
        sp.mode = INTER_NONE;
        return sp;
    }
    if(strncasecmp(kind,"mid",3)==0){
        sp.mode = INTER_MID;
        return sp;
    }
    if(strncasecmp(kind,"lin:",4)==0){
        sp.mode    = INTER_LIN;
        sp.stepMHz = atof(kind + 4);
        return sp;
    }
    if(strncasecmp(kind,"spline:",7)==0){
        sp.mode    = INTER_SPLINE;
        sp.stepMHz = atof(kind + 7);
        return sp;
    }

    if(strncasecmp(kind,"cauchy",6)==0){
        sp.mode = INTER_CAUCHY;
        const char* p = kind + 6; /* expect :np[:nf[:ns[:s]]] */

        if(*p == ':'){
            ++p; /* now at np or 's' or empty */

            char buf[256];
            snprintf(buf, sizeof(buf), "%s", p);

            int field = 0;
            char *ctx = NULL;
            char *tok = NULL;

            /* cross-platform tokenization */
#ifdef _WIN32
            tok = strtok_s(buf, ":", &ctx);
#else
            tok = strtok_r(buf, ":", &ctx);
#endif

            while(tok){
                if(strcasecmp(tok, "s") == 0){
                    sp.on_S = 1;   /* inter=cauchy:...:s → interpolate S directly */
                } else {
                    /* numeric fields in order: np, nf, ns */
                    if(field == 0)      sp.np = atoi(tok);
                    else if(field == 1) sp.nf = atoi(tok);
                    else if(field == 2) sp.ns = atoi(tok);
                    field++;
                }

#ifdef _WIN32
                tok = strtok_s(NULL, ":", &ctx);
#else
                tok = strtok_r(NULL, ":", &ctx);
#endif
            }
        }

        if(sp.nf < 2)  sp.nf = 7;
        if(sp.np < 2)  sp.np = 200;
        if(sp.ns < 1)  sp.ns = 1;

        return sp;
    }

    return sp;
}

// Natural cubic spline (used in non-Cauchy modes)
static int spline_precompute(const double* x,const double* y,int n,double* y2){
    if(n<2) return 0; if(n==2){ y2[0]=y2[1]=0.0; return 1; }
    double* u=(double*)malloc(sizeof(double)*(n-1)); if(!u) return 0;
    y2[0]=u[0]=0.0;
    for(int i=1;i<n-1;i++){
        double sig=(x[i]-x[i-1])/(x[i+1]-x[i-1]); double p=sig*y2[i-1]+2.0; y2[i]=(sig-1.0)/p;
        double d=(y[i+1]-y[i])/(x[i+1]-x[i]) - (y[i]-y[i-1])/(x[i]-x[i-1]);
        u[i]=(6.0*d/(x[i+1]-x[i-1]) - sig*u[i-1])/p;
    }
    y2[n-1]=0.0; for(int k=n-2;k>=0;k--) y2[k]=y2[k]*y2[k+1]+u[k]; free(u); return 1;
}
static double spline_eval(const double* x,const double* y,const double* y2,int n,double xx){
    int klo=0,khi=n-1; while(khi-klo>1){ int k=(khi+klo)>>1; if(x[k]>xx) khi=k; else klo=k; }
    double h=x[khi]-x[klo]; if(h==0) return y[klo]; double a=(x[khi]-xx)/h, b=(xx-x[klo])/h;
    return a*y[klo]+b*y[khi]+((a*a*a-a)*y2[klo]+(b*b*b-b)*y2[khi])*(h*h)/6.0;
}
static void build_target_freqs_uniform(const FreqAcc* A,double stepMHz,double** outF,int* outM){
    *outF=NULL; *outM=0; if(A->n<2) return; double fmin=A->arr[0].fMHz,fmax=A->arr[A->n-1].fMHz;
    if(stepMHz<=0) stepMHz=(fmax-fmin)/(A->n-1);
    int M=(int)floor((fmax-fmin)/stepMHz+0.5)+1; if(M<2) M=2;
    double* F=(double*)malloc(sizeof(double)*M);
    for(int i=0;i<M;i++) F[i]=fmin+i*stepMHz; if(F[M-1]>fmax+1e-9) F[M-1]=fmax;
    *outF=F; *outM=M;
}
static FreqAcc interpolate_Y(const FreqAcc* A, InterSpec sp){
    FreqAcc B; freqacc_init(&B, A->N); if(A->n<2) return B;
    double* Fgrid=NULL; int M=0;
    if(sp.mode==INTER_MID){ M=A->n-1; if(M<=0) return B; Fgrid=(double*)malloc(sizeof(double)*M); for(int k=0;k<M;k++) Fgrid[k]=0.5*(A->arr[k].fMHz + A->arr[k+1].fMHz); }
    else { build_target_freqs_uniform(A, sp.stepMHz, &Fgrid, &M); if(!Fgrid) return B; }
    for(int m=0;m<M;m++) (void)freqacc_add((FreqAcc*)&B, Fgrid[m]);

    int N=A->N; double* x=(double*)malloc(sizeof(double)*A->n); double* yr=(double*)malloc(sizeof(double)*A->n);
    double* yi=(double*)malloc(sizeof(double)*A->n); double* y2r=(double*)malloc(sizeof(double)*A->n); double* y2i=(double*)malloc(sizeof(double)*A->n);
    for(int k=0;k<A->n;k++) x[k]=A->arr[k].fMHz;

    for(int i=0;i<N;i++){
        for(int j=0;j<N;j++){
            int bad=0; for(int k=0;k<A->n;k++){ cplx v=A->arr[k].Y[i*N+j]; if(isnan(v.re)||isnan(v.im)){ bad=1; break; } yr[k]=v.re; yi[k]=v.im; }
            if(bad){ for(int m=0;m<M;m++) B.arr[m].Y[i*N+j]=C(NAN,NAN); continue; }
            if(sp.mode==INTER_LIN || A->n==2){
                for(int m=0;m<M;m++){
                    double f=Fgrid[m]; int lo=0,hi=1;
                    if(f<=x[0]){ lo=0; hi=1; }
                    else if(f>=x[A->n-1]){ lo=A->n-2; hi=A->n-1; }
                    else{ int L=0,H=A->n-1; while(H-L>1){ int mid=(H+L)>>1; if(x[mid]>f) H=mid; else L=mid; } lo=L; hi=H; }
                    double t=(f-x[lo])/(x[hi]-x[lo]);
                    B.arr[m].Y[i*N+j]=C(yr[lo]+(yr[hi]-yr[lo])*t, yi[lo]+(yi[hi]-yi[lo])*t);
                }
            }else{
                spline_precompute(x,yr,A->n,y2r); spline_precompute(x,yi,A->n,y2i);
                for(int m=0;m<M;m++){
                    double f=Fgrid[m]; if(f<=x[0]) f=x[0]; if(f>=x[A->n-1]) f=x[A->n-1];
                    B.arr[m].Y[i*N+j]=C(spline_eval(x,yr,y2r,A->n,f), spline_eval(x,yi,y2i,A->n,f));
                }
            }
        }
        for(int m=0;m<M;m++) B.arr[m].cols_set=A->N;
    }
    free(x); free(yr); free(yi); free(y2r); free(y2i); free(Fgrid); freqacc_sort(&B); return B;
}

// ================== Cauchy (local rational) ==================
static int c_solve_N_by_N(cplx* A, cplx* b, int N){
    for(int k=0;k<N;k++){
        int piv=k; double best=0.0;
        for(int i=k;i<N;i++){ cplx v=A[i*N+k]; double mag=v.re*v.re+v.im*v.im; if(mag>best){ best=mag; piv=i; } }
        if(best<=1e-30) return 0;
        if(piv!=k){ for(int j=k;j<N;j++){ cplx tmp=A[k*N+j]; A[k*N+j]=A[piv*N+j]; A[piv*N+j]=tmp; } cplx tb=b[k]; b[k]=b[piv]; b[piv]=tb; }
        cplx akk=A[k*N+k]; for(int j=k;j<N;j++) A[k*N+j]=c_div(A[k*N+j], akk); b[k]=c_div(b[k], akk);
        for(int i=k+1;i<N;i++){ cplx f=A[i*N+k]; if((f.re!=0)||(f.im!=0)){ for(int j=k;j<N;j++) A[i*N+j]=c_sub(A[i*N+j], c_mul(f, A[k*N+j])); b[i]=c_sub(b[i], c_mul(f, b[k])); } }
    }
    for(int i=N-1;i>=0;i--) for(int j=i+1;j<N;j++) b[i]=c_sub(b[i], c_mul(A[i*N+j], b[j]));
    return 1;
}
static int cauchy_eval_at(const double* fk, const cplx* Yk, int W, double f_eval, cplx* out){
    int m=W/2, n=W-m-1; if(m<0||n<0) return 0; int N=W;
    cplx* A=(cplx*)malloc(sizeof(cplx)*N*N); cplx* rhs=(cplx*)malloc(sizeof(cplx)*N);
    if(!A||!rhs){ free(A); free(rhs); return 0; }
    int Pmax=(m>n?m:n); double* powers_eval=(double*)malloc(sizeof(double)*(Pmax+1)); double* powers_k=(double*)malloc(sizeof(double)*(Pmax+1)*W);
    if(!powers_eval||!powers_k){ free(A); free(rhs); free(powers_eval); free(powers_k); return 0; }
    double p=1.0; for(int i=0;i<=Pmax;i++){ powers_eval[i]=p; p*=f_eval; }
    for(int k=0;k<W;k++){ double pk=1.0; for(int i=0;i<=Pmax;i++){ powers_k[k*(Pmax+1)+i]=pk; pk*=fk[k]; } }
    for(int k=0;k<W;k++){
        for(int i=0;i<=m;i++) A[k*N+i]=C(powers_k[k*(Pmax+1)+i],0.0);
        for(int j=1;j<=n;j++){ cplx term=C(powers_k[k*(Pmax+1)+j],0.0); term=c_mul(C(-1.0,0.0), c_mul(Yk[k], term)); A[k*N+(m+j)]=term; }
        rhs[k]=Yk[k];
    }
    int ok=c_solve_N_by_N(A,rhs,N); if(!ok){ free(A); free(rhs); free(powers_eval); free(powers_k); return 0; }
    cplx num=C(0,0); for(int i=0;i<=m;i++){ cplx ai=rhs[i]; num=c_add(num, c_mul(ai, C(powers_eval[i],0.0))); }
    cplx den=C(1,0); for(int j=1;j<=n;j++){ cplx bj=rhs[m+j]; den=c_add(den, c_mul(bj, C(powers_eval[j],0.0))); }
    *out=c_div(num,den);
    free(A); free(rhs); free(powers_eval); free(powers_k); return 1;
}
static void pick_window(const double* F, int N, double f_eval, int W, int* s_out){
    if(f_eval<=F[0]){ *s_out=0; return; } if(f_eval>=F[N-1]){ int s=N-W; if(s<0)s=0; *s_out=s; return; }
    int lo=0,hi=N-1; while(hi-lo>1){ int mid=(hi+lo)>>1; if(F[mid]>f_eval) hi=mid; else lo=mid; }
    int s=lo - W/2 + 1; if(s<0) s=0; if(s> N-W) s=N-W; *s_out=s;
}
static FreqAcc interpolate_Y_cauchy(const FreqAcc* A, int np, int nf){
    FreqAcc B; freqacc_init(&B, A->N); if(A->n<2) return B; if(nf<2) nf=7; if(nf>A->n) nf=A->n; if(np<2) np=2;
    double fmin=A->arr[0].fMHz, fmax=A->arr[A->n-1].fMHz, df=(fmax-fmin)/(np-1);
    double* Fgrid=(double*)malloc(sizeof(double)*np); for(int i=0;i<np;i++) Fgrid[i]=fmin+i*df;
    int N=A->N; double* Fsrc=(double*)malloc(sizeof(double)*A->n); for(int k=0;k<A->n;k++) Fsrc[k]=A->arr[k].fMHz;
    double* fk=(double*)malloc(sizeof(double)*nf); cplx* yk=(cplx*)malloc(sizeof(cplx)*nf);
    for(int i=0;i<np;i++){ (void)freqacc_add((FreqAcc*)&B, Fgrid[i]); B.arr[i].cols_set=0; }
    for(int r=0;r<N;r++){
        for(int c=0;c<N;c++){
            for(int t=0;t<np;t++){
                double f_eval=Fgrid[t]; int s=0; pick_window(Fsrc,A->n,f_eval,nf,&s);
                for(int w=0;w<nf;w++){ fk[w]=Fsrc[s+w]; yk[w]=A->arr[s+w].Y[r*N+c]; }
                cplx yval; int ok=cauchy_eval_at(fk,yk,nf,f_eval,&yval);
                if(!ok){ int lo=0,hi=1; if(f_eval<=fk[0]){ lo=0; hi=1; }
                         else if(f_eval>=fk[nf-1]){ lo=nf-2; hi=nf-1; }
                         else{ int L=0,H=nf-1; while(H-L>1){ int mid=(H+L)>>1; if(fk[mid]>f_eval) H=mid; else L=mid; } lo=L; hi=H; }
                         double tlin=(f_eval-fk[lo])/(fk[hi]-fk[lo]); yval=c_lerp(yk[lo],yk[hi],tlin); }
                B.arr[t].Y[r*N+c]=yval;
            }
        }
        for(int t=0;t<np;t++) B.arr[t].cols_set=N;
    }
    free(Fgrid); free(Fsrc); free(fk); free(yk); freqacc_sort(&B); return B;
}

// -------- filename helpers --------
static void path_split(const char* path, char* dir, size_t dcap, char* base, size_t bcap){
    const char* last = strrchr(path, PATHSEP);
#ifdef _WIN32
    const char* last2 = strrchr(path, '/'); if(!last || (last2 && last2 > last)) last = last2;
#endif
    if(last){ size_t n=(size_t)(last-path); if(n>=dcap) n=dcap-1; memcpy(dir,path,n); dir[n]=0; snprintf(base,bcap,"%s", last+1); }
    else{ dir[0]=0; snprintf(base,bcap,"%s", path); }
}
static void base_without_ext(const char* base, char* stem, size_t scap){
    const char* dot = strrchr(base,'.'); if(!dot){ snprintf(stem,scap,"%s",base); return; }
    size_t n=(size_t)(dot-base); if(n>=scap) n=scap-1; memcpy(stem,base,n); stem[n]=0;
}
static void build_sNp_paths_auto(const char* nec_in, int Nports, char* out_main, size_t mcap, char* out_inter, size_t icap){
    char dir[1024], base[1024], stem[1024];
    path_split(nec_in, dir, sizeof(dir), base, sizeof(base));
    base_without_ext(base, stem, sizeof(stem));
    char fname[1200]; snprintf(fname, sizeof(fname), "%s.s%dp", stem, Nports);
    if(dir[0]) join_path(out_main, mcap, dir, fname); else snprintf(out_main, mcap, "%s", fname);
    char fname_i[1200]; snprintf(fname_i, sizeof(fname_i), "%s_inter.s%dp", stem, Nports);
    if(dir[0]) join_path(out_inter, icap, dir, fname_i); else snprintf(out_inter, icap, "%s", fname_i);
}

// -------- helper: convert Y(f) accumulator → S(f) accumulator --------
static FreqAcc convert_Yacc_to_Sacc(const FreqAcc* A, double Z0){
    FreqAcc B; freqacc_init(&B, A->N);
    int N=A->N; cplx* S=(cplx*)malloc(sizeof(cplx)*N*N);
    for(int b=0;b<A->n;b++){
        int idx=freqacc_add(&B, A->arr[b].fMHz);
        if(!idx && B.n==0) (void)idx; // silence warning
        int bad=0; for(int q=0;q<N*N;q++){ cplx v=A->arr[b].Y[q]; if(isnan(v.re)||isnan(v.im)){ bad=1; break; } }
        if(!bad && Y_to_S(A->arr[b].Y, N, Z0, S)){
            for(int i=0;i<N;i++) for(int j=0;j<N;j++) B.arr[idx].Y[i*N+j]=S[i*N+j];
            B.arr[idx].cols_set = N;
        } else {
            for(int q=0;q<N*N;q++) B.arr[idx].Y[q]=C(NAN,NAN);
            B.arr[idx].cols_set = 0;
        }
    }
    free(S); freqacc_sort(&B); return B;
}



#ifndef _WIN32
static void shell_quote_nec(char *dst, size_t dstsz, const char *src)
{
    size_t j=0;
    if(!dst || dstsz==0) return;
    dst[j++]='\'';
    if(src){
        for(size_t i=0; src[i] && j+5<dstsz; i++){
            if(src[i]=='\'') { dst[j++]='\''; dst[j++]='\\'; dst[j++]='\''; dst[j++]='\''; }
            else dst[j++]=src[i];
        }
    }
    if(j+1<dstsz) dst[j++]='\'';
    dst[j]=0;
}

static const char *gefans_self_exe_unix(const char *argv0, char *buf, size_t bufsz)
{
#if defined(__linux__)
    ssize_t n;
    if(buf && bufsz>0) {
        n = readlink("/proc/self/exe", buf, bufsz-1);
        if(n>0 && (size_t)n<bufsz) { buf[n]=0; return buf; }
    }
#endif
    return argv0 ? argv0 : "gefans";
}
#endif

#ifdef _WIN32
static const char* gefans_self_exe_win32(const char *argv0, char *buf, size_t bufsz)
{
    DWORD n;
    if(!buf || bufsz==0) return argv0 ? argv0 : "gefans.exe";
    n = GetModuleFileNameA(NULL, buf, (DWORD)bufsz);
    if(n > 0 && n < bufsz) { buf[n] = 0; return buf; }
    return argv0 ? argv0 : "gefans.exe";
}

static int run_internal_nec2_marker_win32(const char* self_exe, const char* solver_marker, const char* in_abs, const char* out_abs)
{
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char qself[1600], qin[1600], qout[1600];
    char cmdline[7000];
    char selfbuf[4096];
    DWORD exit_code=1;

    self_exe = gefans_self_exe_win32(self_exe, selfbuf, sizeof(selfbuf));
    win_quote_arg(qself,sizeof(qself),self_exe);
    win_quote_arg(qin,sizeof(qin),in_abs);
    win_quote_arg(qout,sizeof(qout),out_abs);
    if(!strcmp(solver_marker, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_MARKER)) {
        snprintf(cmdline,sizeof(cmdline),"%s --gefans-parallel-helper internal_nec2 %s %s", qself, qin, qout);
    } else if(!strcmp(solver_marker, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK_MARKER)) {
        int nth = internal_nec2_threads_from_env();
        snprintf(cmdline,sizeof(cmdline),"%s --gefans-parallel-helper internal_nec2_lapack=%d %s %s", qself, nth, qin, qout);
    } else if(!strcmp(solver_marker, GEFANS_SNP_INTERNAL_NEC2_LAPACK_MARKER)) {
        snprintf(cmdline,sizeof(cmdline),"%s --gefans-nec2c-helper-lapack %s %s", qself, qin, qout);
    } else {
        snprintf(cmdline,sizeof(cmdline),"%s --gefans-nec2c-helper %s %s", qself, qin, qout);
    }

    memset(&si,0,sizeof(si));
    si.cb=sizeof(si);
    HANDLE hnul=CreateFileA("NUL",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);

    si.dwFlags=STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE;
    si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError=(hnul!=INVALID_HANDLE_VALUE) ? hnul : GetStdHandle(STD_ERROR_HANDLE);
    memset(&pi,0,sizeof(pi));

    if(!CreateProcessA(NULL,cmdline,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi)){
        DWORD e=GetLastError();
        if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
        fprintf(stderr,"ERROR: CreateProcessA internal NEC2 marker failed, GetLastError=%lu: %s\n",(unsigned long)e,cmdline);
        return -1;
    }
    WaitForSingleObject(pi.hProcess,INFINITE);
    if(!GetExitCodeProcess(pi.hProcess,&exit_code)) exit_code=1;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if(hnul!=INVALID_HANDLE_VALUE) CloseHandle(hnul);
    return (int)exit_code;
}
#endif

// ---------------- main ----------------
int main(int argc, char** argv){
    if(argc < 3){
        fprintf(stderr,
            "Usage:\n"
            "  %s <nec_solver_exe> <input.nec> [<Vz=1e-9>] [<Z0=50>] [debug] [inter=mid|lin:<dMHz>|spline:<dMHz>|cauchy[:np[:nf[:ns][:s]]] | inter=none]\n"
            "Examples:\n"
            "  %s ./NEC42CL_fast_omp ./design.nec\n"
            "  %s ./NEC42CL_fast_omp ./design.nec 2e-9 75 debug inter=cauchy:801:9:1:s\n",
            argv[0], argv[0], argv[0]);
        return 1;
    }

    const char* solver = argv[1];
    const char* nec_in = argv[2];

    // Defaults (as requested)
    double Vz  = 1e-9;
    double Z0  = 50.0;
    int nec5_mode = 1; /* default: NEC5 shim ON; use -nec4 to disable */
    int vz_set = 0, z0_set = 0;

    int keep_temp = 0;
    int want_inter = 1; // default ON
    InterSpec interspec; interspec.mode=INTER_CAUCHY; interspec.stepMHz=0.0; interspec.np=401; interspec.nf=7; interspec.ns=1; interspec.on_S=1;

    // Parse remaining args in any order
    for(int i=3;i<argc;i++){
        const char* a = argv[i];

        if(strcasecmp(a,"-nec4")==0 || strcasecmp(a,"nec4")==0){ nec5_mode = 0; continue; }
        if(strcasecmp(a,"-nec5")==0 || strcasecmp(a,"nec5")==0){ nec5_mode = 1; continue; }
        if(strcasecmp(a,"debug")==0){ keep_temp = 1; continue; }

        if(strncasecmp(a,"inter",5)==0){
            InterSpec sp = parse_inter_arg(a);
            if(sp.mode==INTER_NONE){ want_inter = 0; }
            else { want_inter = 1; interspec = sp; }
            continue;
        }

        // numeric positional → Vz then Z0
        char* endp = NULL; double val = strtod(a, &endp);
        if(endp && *endp=='\0'){
            if(!vz_set){ Vz = val; vz_set = 1; continue; }
            if(!z0_set){ Z0 = val; z0_set = 1; continue; }
        }
        // else ignore unknown token
    }

    fprintf(stderr,"Settings: mode=%s, Vz=%.4g, Z0=%.6g, inter=%s",
            nec5_mode ? "NEC5" : "NEC4",
            Vz, Z0, want_inter ? "on" : "off");
    if(want_inter){
        if(interspec.mode==INTER_CAUCHY){
            fprintf(stderr," (cauchy:%d:%d:%d%s)", interspec.np, interspec.nf, interspec.ns,
                    interspec.on_S?":s":"");
        } else if(interspec.mode==INTER_MID) fprintf(stderr," (midpoints)");
        else if(interspec.mode==INTER_LIN)   fprintf(stderr," (linear)");
        else if(interspec.mode==INTER_SPLINE)fprintf(stderr," (spline)");
    }
    fprintf(stderr,"\n");

    char* nec_txt = slurp(nec_in);
    if(!nec_txt){ fprintf(stderr,"Cannot read NEC file: %s\n", nec_in); return 2; }

    // base temp dir next to NEC file
    char basedir[1024]={0};
    const char* last = strrchr(nec_in, PATHSEP);
#ifdef _WIN32
    const char* last2 = strrchr(nec_in, '/'); if(!last || (last2 && last2 > last)) last = last2;
#endif
    if(last){ size_t n=(size_t)(last - nec_in); if(n >= sizeof(basedir)) n = sizeof(basedir)-1; memcpy(basedir, nec_in, n); basedir[n]=0; }
    else strcpy(basedir,".");
    char tempdir[1200]; join_path(tempdir,sizeof(tempdir), basedir, "temp");
    cleanup_snp_tempdir_tree(tempdir);
    MKDIR(tempdir);

    // split NEC into lines
    int cap=1024, nlines=0; char** lines=(char**)malloc(sizeof(char*)*cap);
    char* p=nec_txt,*st=nec_txt; while(*p){ if(*p=='\n'){ int len=(int)(p-st); char* ln=(char*)malloc((size_t)len+1); memcpy(ln,st,(size_t)len); ln[len]=0; if(nlines>=cap){ cap*=2; lines=(char**)realloc(lines,sizeof(char*)*cap);} lines[nlines++]=ln; st=p+1; } p++; }
    if(st<nec_txt+strlen(nec_txt)){ int len=(int)((nec_txt+strlen(nec_txt))-st); char* ln=(char*)malloc((size_t)len+1); memcpy(ln,st,(size_t)len); ln[len]=0; if(nlines>=cap){ cap*=2; lines=(char**)realloc(lines,sizeof(char*)*cap);} lines[nlines++]=ln; }

    // EX cards (ports)
    EXList ex = find_ex_cards(lines, nlines);
    if(ex.n<=0){
        fprintf(stderr,"No EX cards (ports) found in %s\n", nec_in);
        for(int i=0;i<nlines;i++) free(lines[i]); free(lines); free(nec_txt); return 3;
    }
    fprintf(stderr,"Detected %d EX cards (ports)\n", ex.n);

    // auto build output paths based on NEC filename and Nports
    char sNpPath[1400], sNpPathInter[1400];
    build_sNp_paths_auto(nec_in, ex.n, sNpPath, sizeof(sNpPath), sNpPathInter, sizeof(sNpPathInter));
    fprintf(stderr,"Touchstone (auto): %s\n", sNpPath);
    if(want_inter) fprintf(stderr,"Touchstone (auto, inter): %s\n", sNpPathInter);

    // ports_map.csv
    char map_path[1400]; join_path(map_path,sizeof(map_path), tempdir, "ports_map.csv");
    FILE* fmap=fopen(map_path,"wb");
    if(fmap){
        fprintf(fmap,"Port,Tag,Seg,Vre,Vim\n");
        for(int i=0;i<ex.n;i++) fprintf(fmap,"%d,%d,%d,%.12g,%.12g\n", i+1, ex.arr[i].tag, ex.arr[i].seg, ex.arr[i].Vre, ex.arr[i].Vim);
        fclose(fmap);
    }

    // Build source variants and run solver
    for(int k=1; k<=ex.n; k++){
        char* src_txt = build_input_srcK(lines, nlines, ex, Vz, k);
        char in_path[1400], out_path[1400];
        snprintf(in_path,sizeof(in_path), "%s%cinput.src%d", tempdir, PATHSEP, k);
        snprintf(out_path,sizeof(out_path), "%s%coutput.src%d", tempdir, PATHSEP, k);
        if(spit(in_path, src_txt)!=0){ fprintf(stderr,"Failed to write %s\n", in_path); free(src_txt); continue; }
        free(src_txt);

#ifdef _WIN32
        char solver_abs[1400], in_abs[1400], out_abs[1400];
        int rc;
        if(!make_abs_path(in_path,  in_abs,  sizeof(in_abs))) snprintf(in_abs,sizeof(in_abs), "%s", in_path);
        if(!make_abs_path(out_path, out_abs, sizeof(out_abs))) snprintf(out_abs,sizeof(out_abs), "%s", out_path);
        remove(out_abs); /* never let a failed/partial run be parsed from a stale output.srcN */
        if(is_internal_nec2_marker(solver)){
            fprintf(stderr, "Running hidden internal NEC2%s solver run %d/%d\n",
                    (!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_MARKER) || !strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK_MARKER)) ? " parallel" : (!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_LAPACK_MARKER) ? " LAPACK" : ""), k, ex.n);
            rc = run_internal_nec2_marker_win32(argv[0], solver, in_abs, out_abs);
        } else if(strstr(solver,"--gefans-parallel-helper") || strstr(solver,"--gefans-nec2c-helper")){
            fprintf(stderr, "Running hidden internal command solver run %d/%d\n", k, ex.n);
            rc = run_solver_command_hidden_win32(solver, in_abs, out_abs);
        } else {
            if(!make_abs_path(solver, solver_abs, sizeof(solver_abs))) snprintf(solver_abs,sizeof(solver_abs), "%s", solver);
            if(_access(solver_abs, F_OK) != 0) fprintf(stderr,"ERROR: Solver not found: %s\n", solver_abs);
            fprintf(stderr, "Running hidden internal solver run %d/%d\n", k, ex.n);
            rc = run_solver_hidden_win32(solver_abs, in_abs, out_abs);
        }
        if(rc!=0){ fprintf(stderr,"Warning: solver returned %d for run %d\n", rc, k); }
        if(nec5_mode){ nec5_shim_blank_no_field(out_abs); }
#else
        char cmd[9000];
        remove(out_path); /* never parse stale output.srcN if solver fails */
        if(is_internal_nec2_marker(solver)){
            char selfbuf[1600];
            const char *self_exe = gefans_self_exe_unix(argv[0], selfbuf, sizeof(selfbuf));
            char qself[1600], qin[1400], qout[1400];
            shell_quote_nec(qself,sizeof(qself),self_exe);
            shell_quote_nec(qin,sizeof(qin),in_path);
            shell_quote_nec(qout,sizeof(qout),out_path);
            if(!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_MARKER)) {
                snprintf(cmd,sizeof(cmd), "%s --gefans-parallel-helper internal_nec2 %s %s", qself, qin, qout);
            } else if(!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_PARALLEL_LAPACK_MARKER)) {
                int nth = internal_nec2_threads_from_env();
                snprintf(cmd,sizeof(cmd), "GEFANS_INTERNAL_NEC2_THREADS=%d OPENBLAS_NUM_THREADS=%d GOTO_NUM_THREADS=%d OMP_NUM_THREADS=%d %s --gefans-parallel-helper internal_nec2_lapack=%d %s %s", nth,nth,nth,nth,qself,nth,qin,qout);
            } else if(!strcmp(solver, GEFANS_SNP_INTERNAL_NEC2_LAPACK_MARKER)) {
                int nth = internal_nec2_threads_from_env();
                snprintf(cmd,sizeof(cmd), "GEFANS_INTERNAL_NEC2_THREADS=%d OPENBLAS_NUM_THREADS=%d GOTO_NUM_THREADS=%d OMP_NUM_THREADS=%d %s --gefans-nec2c-helper-lapack %s %s", nth,nth,nth,nth,qself,qin,qout);
            } else {
                snprintf(cmd,sizeof(cmd), "%s --gefans-nec2c-helper %s %s", qself, qin, qout);
            }
        } else {
            snprintf(cmd,sizeof(cmd), "%s \"%s\" \"%s\"", solver, in_path, out_path);
        }
        fprintf(stderr,"Running: %s\n", cmd);
        int rc = system(cmd);
        if(rc!=0){ fprintf(stderr,"Warning: solver returned %d for run %d\n", rc, k); }
        if(nec5_mode){ nec5_shim_blank_no_field(out_path); }
#endif
    }

    // Parse outputs → Iij, Yij accumulator
    char icurr_path[1400]; join_path(icurr_path,sizeof(icurr_path), tempdir, "port_currents_Iij.csv");
    FILE* fcsv=fopen(icurr_path,"wb");
    if(!fcsv){ fprintf(stderr,"Cannot write %s\n", icurr_path); }
    else fprintf(fcsv,"Freq_MHz,i,j,V_real,V_imag,I_real,I_imag,Y_real,Y_imag\n");

    FreqAcc accum; freqacc_init(&accum, ex.n);
    for(int k=1; k<=ex.n; k++){
        char out_path[1400]; snprintf(out_path,sizeof(out_path), "%s%coutput.src%d", tempdir, PATHSEP, k);
        if(!file_exists_nonempty(out_path)){ fprintf(stderr,"Warning: missing output file %s (skipping)\n", out_path); continue; }
        parse_output_file_Iij(out_path, k, ex.n, ex.arr[k-1].Vre, ex.arr[k-1].Vim, fcsv, &accum);
    }
    if(fcsv) fclose(fcsv);
    freqacc_sort(&accum);

    // Dump raw Y for debug
    char ycsv[1400]; join_path(ycsv,sizeof(ycsv), tempdir, "y_parameters.csv");
    dump_Y_csv(ycsv, &accum);

    // Raw Y → S (Touchstone, auto-named)
    ensure_parent_dir(sNpPath);
    FILE* fs=fopen(sNpPath,"wb");
    if(!fs){ fprintf(stderr,"Cannot write %s\n", sNpPath); }
    else{
        fprintf(fs,"! Generated by NEC_SnP_extract (auto)\n");
        fprintf(fs,"# MHz S RI R %.12g\n", Z0);
        int N=accum.N; cplx* S=(cplx*)malloc(sizeof(cplx)*N*N);
        for(int b=0;b<accum.n;b++){
            double fMHz=accum.arr[b].fMHz; cplx* Y=accum.arr[b].Y; int bad=0;
            for(int q=0;q<N*N;q++){ if(isnan(Y[q].re)||isnan(Y[q].im)){ bad=1; break; } }
            if(bad) continue;
            if(Y_to_S(Y,N,Z0,S)){
                fprintf(fs,"%.6f ", fMHz);
                for(int j=0;j<N;j++) for(int i=0;i<N;i++){ cplx sij=S[i*N+j]; fprintf(fs,"%.12e %.12e ", sij.re, sij.im); }
                fprintf(fs,"\n");
            }
        }
        free(S); fclose(fs); fprintf(stderr,"Touchstone written: %s\n", sNpPath);
    }

    // Optional interpolation path
    if(want_inter){
        if(interspec.mode==INTER_CAUCHY && interspec.on_S){
            // Interpolate S directly
            FreqAcc Sacc = convert_Yacc_to_Sacc(&accum, Z0);
            FreqAcc Sint = interpolate_Y_cauchy(&Sacc, interspec.np, interspec.nf);

            // Debug dump for S
            char scsv_i[1400]; join_path(scsv_i,sizeof(scsv_i), tempdir, "s_parameters_inter.csv");
            dump_S_csv(scsv_i, &Sint);

            ensure_parent_dir(sNpPathInter);
            FILE* fs2=fopen(sNpPathInter,"wb");
            if(!fs2){ fprintf(stderr,"Cannot write %s\n", sNpPathInter); }
            else{
                fprintf(fs2,"! Interpolated (cauchy-local on S)\n");
                fprintf(fs2,"# MHz S RI R %.12g\n", Z0);
                int N=Sint.N;
                for(int b=0;b<Sint.n;b++){
                    double fMHz=Sint.arr[b].fMHz; cplx* Svals=Sint.arr[b].Y; int bad=0;
                    for(int q=0;q<N*N;q++){ if(isnan(Svals[q].re)||isnan(Svals[q].im)){ bad=1; break; } }
                    if(bad) continue;
                    fprintf(fs2,"%.6f ", fMHz);
                    for(int j=0;j<N;j++) for(int i=0;i<N;i++){ cplx sij=Svals[i*N+j]; fprintf(fs2,"%.12e %.12e ", sij.re, sij.im); }
                    fprintf(fs2,"\n");
                }
                fclose(fs2); fprintf(stderr,"Interpolated Touchstone written: %s\n", sNpPathInter);
            }
            freqacc_free(&Sint); freqacc_free(&Sacc);
        } else if(interspec.mode!=INTER_NONE) {
            // Original path: interpolate Y, then convert to S
            FreqAcc Yint = (interspec.mode==INTER_CAUCHY) ? interpolate_Y_cauchy(&accum, interspec.np, interspec.nf)
                                                          : interpolate_Y(&accum, interspec);
            char ycsv_i[1400]; join_path(ycsv_i,sizeof(ycsv_i), tempdir, "y_parameters_inter.csv");
            dump_Y_csv(ycsv_i, &Yint);

            ensure_parent_dir(sNpPathInter);
            FILE* fs2=fopen(sNpPathInter,"wb");
            if(!fs2){ fprintf(stderr,"Cannot write %s\n", sNpPathInter); }
            else{
                fprintf(fs2,"! Interpolated (%s)\n",
                    (interspec.mode==INTER_MID?"midpoints":
                     interspec.mode==INTER_LIN?"linear-uniform":
                     interspec.mode==INTER_SPLINE?"spline-uniform":"cauchy-local"));
                fprintf(fs2,"# MHz S RI R %.12g\n", Z0);
                int N=Yint.N; cplx* S=(cplx*)malloc(sizeof(cplx)*N*N);
                for(int b=0;b<Yint.n;b++){
                    double fMHz=Yint.arr[b].fMHz; cplx* Y=Yint.arr[b].Y; int bad=0;
                    for(int q=0;q<N*N;q++){ if(isnan(Y[q].re)||isnan(Y[q].im)){ bad=1; break; } }
                    if(bad) continue;
                    if(Y_to_S(Y,N,Z0,S)){
                        fprintf(fs2,"%.6f ", fMHz);
                        for(int j=0;j<N;j++) for(int i=0;i<N;i++){ cplx sij=S[i*N+j]; fprintf(fs2,"%.12e %.12e ", sij.re, sij.im); }
                        fprintf(fs2,"\n");
                    }
                }
                free(S); fclose(fs2); fprintf(stderr,"Interpolated Touchstone written: %s\n", sNpPathInter);
            }
            freqacc_free(&Yint);
        }
    }

    // cleanup
    for(int i=0;i<nlines;i++) free(lines[i]); free(lines); free(nec_txt); free(ex.arr);
    if(!keep_temp) remove_temp_files(tempdir, ex.n);
    freqacc_free(&accum);
    fprintf(stderr,"Done.\n");
    return 0;
}
