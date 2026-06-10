#define _CRT_SECURE_NO_WARNINGS
#include "wiregrid_stl2nec_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <errno.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { Segment *data; size_t len, cap; } SegVec;

static void segvec_init(SegVec *v){ v->data=NULL; v->len=0; v->cap=0; }
static void segvec_free(SegVec *v){ free(v->data); v->data=NULL; v->len=v->cap=0; }
static int segvec_push(SegVec *v, Segment s){
    if(v->len==v->cap){
        size_t ncap = v->cap? v->cap*2 : 1024;
        Segment *nd = (Segment*)realloc(v->data, ncap*sizeof(Segment));
        if(!nd) return -1;
        v->data=nd; v->cap=ncap;
    }
    v->data[v->len++] = s;
    return 0;
}

static void sb_append(StringBuf *sb, const char *text){
    if(!text) return;
    size_t add = strlen(text);
    size_t newlen = sb->len + add;
    char *nd = (char*)realloc(sb->data, newlen + 1);
    if(!nd) return;
    memcpy(nd + sb->len, text, add);
    nd[newlen] = '\0';
    sb->data = nd;
    sb->len = newlen;
}

static void sb_appendf(StringBuf *sb, const char *fmt, ...){
    va_list ap; va_start(ap, fmt);
#if defined(_WIN32)
    int need = _vscprintf(fmt, ap);
    va_end(ap);
    if(need < 0) return;
    char *buf = (char*)malloc((size_t)need + 1);
    if(!buf) return;
    va_start(ap, fmt);
    vsnprintf(buf, (size_t)need + 1, fmt, ap);
    va_end(ap);
    sb_append(sb, buf);
    free(buf);
#else
    char tmp[2048];
    vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    sb_append(sb, tmp);
#endif
}

void stringbuf_free(StringBuf *sb){
    if(!sb) return;
    free(sb->data); sb->data=NULL; sb->len=0;
}

static double dist3(Vec3 p, Vec3 q){
    double dx=p.x-q.x, dy=p.y-q.y, dz=p.z-q.z;
    return sqrt(dx*dx+dy*dy+dz*dz);
}

static int points_close(Vec3 p, Vec3 q, double tol){
    return dist3(p,q) <= tol;
}

static double round_ndp(double x, int ndp){
    double s = 1.0;
    for(int i=0;i<ndp;i++) s*=10.0;
    return nearbyint(x*s)/s;
}
static Vec3 round_vec(Vec3 p, int ndp){
    Vec3 r = { round_ndp(p.x,ndp), round_ndp(p.y,ndp), round_ndp(p.z,ndp) };
    return r;
}
static void normalize_seg(Segment *s, int ndp){
    Vec3 a = round_vec(s->a, ndp);
    Vec3 b = round_vec(s->b, ndp);
    int swap = 0;
    if(a.x!=b.x) swap = (a.x>b.x);
    else if(a.y!=b.y) swap = (a.y>b.y);
    else if(a.z!=b.z) swap = (a.z>b.z);
    if(swap){ Vec3 t=a; a=b; b=t; }
    s->a=a; s->b=b;
}
static int segments_equal_or_close(const Segment *A, const Segment *B, double tol){
    if(points_close(A->a,B->a,tol) && points_close(A->b,B->b,tol)) return 1;
    if(points_close(A->a,B->b,tol) && points_close(A->b,B->a,tol)) return 1;
    return 0;
}

static int read_file(const char *path, unsigned char **out_data, size_t *out_len, StringBuf *log){
    FILE *f = fopen(path, "rb");
    if(!f){ sb_appendf(log, "ERROR: cannot open %s: %s\n", path, strerror(errno)); return -1; }
    if(fseek(f, 0, SEEK_END)!=0){ fclose(f); sb_append(log, "ERROR: fseek end failed\n"); return -1; }
    long sz = ftell(f);
    if(sz < 0){ fclose(f); sb_append(log, "ERROR: ftell failed\n"); return -1; }
    rewind(f);
    unsigned char *buf = (unsigned char*)malloc((size_t)sz);
    if(!buf){ fclose(f); sb_append(log, "ERROR: OOM reading file\n"); return -1; }
    size_t rd = fread(buf,1,(size_t)sz,f);
    fclose(f);
    if(rd != (size_t)sz){ free(buf); sb_append(log, "ERROR: fread incomplete\n"); return -1; }
    *out_data = buf; *out_len = (size_t)sz;
    return 0;
}

static float rd_f32_le(const unsigned char *d){
    float v;
    memcpy(&v, d, 4);
    return v;
}

typedef struct {
    SegVec *kept;
    double *raw_len_sum;
    double dist_tol;
    int ndp;
} AddSegCtx;

static int try_add_segment(AddSegCtx *ctx, Vec3 p1, Vec3 p2){
    if (dist3(p1,p2) == 0.0) return 0;
    Segment cand; cand.a = round_vec(p1, ctx->ndp); cand.b = round_vec(p2, ctx->ndp);
    if (ctx->dist_tol == 0.0){
        Segment tmp = cand; normalize_seg(&tmp, ctx->ndp);
        for(size_t i=0;i<ctx->kept->len;i++){
            Segment s = ctx->kept->data[i]; normalize_seg(&s, ctx->ndp);
            if (s.a.x==tmp.a.x && s.a.y==tmp.a.y && s.a.z==tmp.a.z &&
                s.b.x==tmp.b.x && s.b.y==tmp.b.y && s.b.z==tmp.b.z) return 0;
        }
    } else {
        for(size_t i=0;i<ctx->kept->len;i++){
            if (segments_equal_or_close(&cand, &ctx->kept->data[i], ctx->dist_tol)) return 0;
        }
    }
    if(segvec_push(ctx->kept, cand)!=0) return -1;
    *(ctx->raw_len_sum) += dist3(p1,p2);
    return 0;
}

int stl_to_nec2(const char *input_stl,
                const char *output_nec,
                double minfreq, double maxfreq, int nsteps,
                const char *units,
                double dist_tol, double msr,
                StringBuf *log_out)
{
    StringBuf log = {0};
    const int ndp = 5;
    double dim = 1.0;
    if(units && strcmp(units,"mm")==0){ sb_append(&log,"STL file units are in millimeters:\n"); dim=1000.0; }
    else if(units && strcmp(units,"m")==0){ sb_append(&log,"STL file units are in meters:\n"); dim=1.0; }
    else { sb_append(&log,"You didn't enter a valid units value; assuming meters.\n"); dim=1.0; }

    unsigned char *data=NULL; size_t len=0;
    if(read_file(input_stl, &data, &len, &log)!=0){ *log_out = log; return 1; }
    if(len < 84){ sb_append(&log,"ERROR: file too small to be a binary STL\n"); free(data); *log_out=log; return 2; }

    uint32_t faces=0; memcpy(&faces, data+80, 4);
    size_t expected = 84ull + 50ull * faces;
    if(len < expected){
        sb_appendf(&log, "WARNING: file shorter than expected for %u faces (have %zu, expect %zu). Proceeding.\n",
                   faces, len, expected);
        faces = (uint32_t)((len - 84)/50);
    }

    double wl = (300.0 * dim) / maxfreq;
    double stepfreq = (nsteps>1)? ((maxfreq - minfreq) / (nsteps - 1)) : 0.0;
    double r = (msr == 0.0) ? ((wl * 0.025) / M_PI) : msr;

    // Echo freq settings into log
    sb_appendf(&log, "Min frequency: %.6f MHz\n", minfreq);
    sb_appendf(&log, "Max frequency: %.6f MHz\n", maxfreq);
    sb_appendf(&log, "Steps: %d (Δf = %.6f MHz)\n", nsteps, round_ndp(stepfreq, ndp));

    FILE *out = fopen(output_nec, "w");
    if(!out){ sb_appendf(&log,"ERROR: cannot open output %s: %s\n", output_nec, strerror(errno)); free(data); *log_out=log; return 3; }

    fprintf(out, "CM STL mesh file to NEC2 Converter\nCM\nCE\n");
    // Also put freq settings in the NEC comments (handy when file is shared)
    fprintf(out, "CM MinFreq: %.6f MHz\n", minfreq);
    fprintf(out, "CM MaxFreq: %.6f MHz\n", maxfreq);
    fprintf(out, "CM Steps: %d   dF: %.6f MHz\n", nsteps, round_ndp(stepfreq, ndp));

    SegVec kept; segvec_init(&kept);
    double raw_len_sum = 0.0;
    AddSegCtx ctx = { &kept, &raw_len_sum, dist_tol, ndp };

    for(uint32_t fi=0; fi<faces; ++fi){
        size_t base = 84u + (size_t)fi * 50u;
        if(base + 50 > len) break;
        Vec3 v1 = { rd_f32_le(data+base+12), rd_f32_le(data+base+16), rd_f32_le(data+base+20) };
        Vec3 v2 = { rd_f32_le(data+base+24), rd_f32_le(data+base+28), rd_f32_le(data+base+32) };
        Vec3 v3 = { rd_f32_le(data+base+36), rd_f32_le(data+base+40), rd_f32_le(data+base+44) };
        if( try_add_segment(&ctx, v1,v2)!=0 || try_add_segment(&ctx, v2,v3)!=0 || try_add_segment(&ctx, v3,v1)!=0 ){
            sb_append(&log, "ERROR: memory while collecting segments\n");
            fclose(out); remove(output_nec); segvec_free(&kept); free(data); *log_out=log; return 4;
        }
    }

    int tag=1;
    for(size_t i=0;i<kept.len;i++){
        Segment s = kept.data[i];
        fprintf(out, "GW %d 1 %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n",
                tag++, s.a.x, s.a.y, s.a.z, s.b.x, s.b.y, s.b.z, r);
    }
    int num_segments = (int)kept.len;

    if(dim == 1000.0){
        fprintf(out, "GS 0 0 1.00000E-03 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n");
        sb_append(&log, "Because the units are in mm, a GS card with a mult factor 0.001 was added.\n");
    }
    fprintf(out, "GE 0\n");
    fprintf(out, "FR 0 %d 0 0 %.6f %.6f 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n",
            nsteps, minfreq, round_ndp(stepfreq, ndp));

    double MeanSegLength = (num_segments>0)? (raw_len_sum/num_segments):0.0;
    double MSL = (dim!=0.0)? (MeanSegLength/dim):0.0;
    double WR  = (dim!=0.0)? (r/dim):0.0;
    double MSLtoWR = (WR!=0.0)? (MSL/WR):INFINITY;
    double WLtoMSL = (MSL!=0.0)? ((wl/dim)/MSL):INFINITY;

    if (MSLtoWR <= 8){
        fprintf(out, "EK 0 0 0 0 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n");
    }
    fprintf(out, "RP 0 37 73 1000 0.00000E+00 0.00000E+00 5.00000E+00 5.00000E+00 1.00000E+00 0.00000E+00\n");
    fprintf(out, "EN 0 0 0 0 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n");
    fclose(out);
    segvec_free(&kept);
    free(data);

    // Console-like log (mirroring Python prints)
    sb_append(&log, "An excitation source (EX card) should also be added to a specific segment.\n");
    sb_appendf(&log, "Number of segments: %d\n", num_segments);
    sb_appendf(&log, "Wavelength (m): %.6f\n", (wl / dim));
    sb_appendf(&log, "Mean segments length (m): %.6f\n", MSL);
    sb_appendf(&log, "Wire_Radius (m): %.6f\n", WR);

    if (WR != 0.0 && MSLtoWR < 2){
        sb_appendf(&log, "ERROR: The ratio \"Mean_Segments_Length/Wire_Radius\" is: %.5f\n", MSLtoWR);
        sb_append(&log, "For accurate results this Ratio must be >= 2.\n");
    } else if (WR != 0.0 && MSLtoWR <= 8){
        sb_appendf(&log, "Ratio \"Mean_Segments_Length/Wire_Radius\": %.5f\n", MSLtoWR);
        sb_append(&log, "Because the Mean_Segments_Length/Wire_Radius Ratio is smaller than 8 an Extended Kernel card has been added.\n");
    } else {
        sb_appendf(&log, "Ratio \"Mean_Segments_Length/Wire_Radius\": %.5f\n", MSLtoWR);
    }

    if (WLtoMSL < 5){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "ERROR!!! Because the ratio \"Wavelength/MeanSegmentsLength\" is < 5,\n");
        sb_append(&log, "the simulation results will be unreliable.\n");
    } else if (WLtoMSL < 10){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "WARNING!!! Because Ratio \"Wavelength/MeanSegmentsLength\" is >= 5 and <10,\n");
        sb_append(&log, "the simulation will be faster but the results may be less accurate.\n");
    } else if (WLtoMSL > 10 && MSLtoWR >= 2){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "No Errors, No Warnings\n");
    }

    sb_append(&log, "End of the Translation\n");

    *log_out = log;
    return 0;
}
