#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <errno.h>

#include "wiregrid_stl2nec_core.h"
#include "wiregrid_msh2nec.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ======================= StringBuf helpers (ίδια λογική με stl2nec_core.c) =======================

static void sb_append(StringBuf *sb, const char *text)
{
    if(!sb || !text) return;
    size_t add = strlen(text);
    if(add == 0) return;
    size_t newlen = sb->len + add;
    char *nd = (char*)realloc(sb->data, newlen + 1);
    if(!nd) return;
    memcpy(nd + sb->len, text, add);
    nd[newlen] = '\0';
    sb->data = nd;
    sb->len = newlen;
}

static void sb_appendf(StringBuf *sb, const char *fmt, ...)
{
    if(!sb || !fmt) return;
    va_list ap;
    va_start(ap, fmt);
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

// ======================= Δομές για MSH =======================

typedef struct {
    int id;
    double x, y, z;
} MshNode;

typedef struct {
    int id;
    int type;      // 2=triangle, 3=quad
    int n[4];      // node IDs
    int nn;        // number of nodes used (3 or 4)
} MshElem;

typedef struct {
    int n1, n2;    // node IDs (sorted so that n1 < n2)
} Edge;

// ======================= Βοηθητικά =======================

static double dist3(const MshNode *a, const MshNode *b)
{
    double dx = a->x - b->x;
    double dy = a->y - b->y;
    double dz = a->z - b->z;
    return sqrt(dx*dx + dy*dy + dz*dz);
}

static const MshNode* find_node(MshNode *nodes, int nn, int id)
{
    int idx = id - 1;
    if(idx < 0 || idx >= nn) return NULL;
    return &nodes[idx];
}

// ======================= Parse ASCII Gmsh v2.2 =======================

static int parse_msh(
    const char *fname,
    MshNode **nodes_out, int *num_nodes,
    MshElem **elems_out, int *num_elems,
    StringBuf *log)
{
    FILE *f = fopen(fname, "r");
    if(!f){
        sb_appendf(log, "ERROR: Cannot open .msh file '%s': %s\n", fname, strerror(errno));
        return -1;
    }

    sb_append(log, "Reading MSH v2 ASCII...\n");

    MshNode *nodes = NULL;
    MshElem *elems = NULL;
    int nn = 0, ne = 0;

    char line[4096];
    while(fgets(line,sizeof(line),f)){
        // $Nodes block
        if(strncmp(line,"$Nodes",6)==0){
            if(!fgets(line,sizeof(line),f)){ sb_append(log,"ERROR: Unexpected EOF after $Nodes\n"); fclose(f); return -1; }
            nn = atoi(line);
            if(nn <= 0){
                sb_append(log,"ERROR: Number of nodes <= 0\n");
                fclose(f);
                return -1;
            }
            nodes = (MshNode*)calloc((size_t)nn, sizeof(MshNode));
            if(!nodes){
                sb_append(log,"ERROR: Memory allocation for nodes failed\n");
                fclose(f);
                return -1;
            }

            // Gmsh v2: συνήθως IDs 1..nn, αλλά μπορεί να μη είναι με τη σειρά
            for(int i=0;i<nn;i++){
                int id;
                double x,y,z;
                if(!fgets(line,sizeof(line),f)){
                    sb_append(log,"ERROR: Unexpected EOF while reading nodes\n");
                    free(nodes); fclose(f);
                    return -1;
                }
                if(sscanf(line,"%d %lf %lf %lf", &id,&x,&y,&z) != 4){
                    sb_append(log,"ERROR: Bad node line\n");
                    free(nodes); fclose(f);
                    return -1;
                }
                int idx = id - 1;
                if(idx<0 || idx>=nn){
                    sb_appendf(log,"WARNING: Node ID %d out of range [1,%d], skipping.\n", id, nn);
                    continue;
                }
                nodes[idx].id = id;
                nodes[idx].x  = x;
                nodes[idx].y  = y;
                nodes[idx].z  = z;
            }
            sb_appendf(log, "Loaded nodes: %d\n", nn);
        }

        // $Elements block
        if(strncmp(line,"$Elements",9)==0){
            if(!fgets(line,sizeof(line),f)){ sb_append(log,"ERROR: Unexpected EOF after $Elements\n"); free(nodes); fclose(f); return -1; }
            ne = atoi(line);
            if(ne <= 0){
                sb_append(log,"ERROR: Number of elements <= 0\n");
                free(nodes); fclose(f);
                return -1;
            }
            elems = (MshElem*)calloc((size_t)ne, sizeof(MshElem));
            if(!elems){
                sb_append(log,"ERROR: Memory allocation for elements failed\n");
                free(nodes); fclose(f);
                return -1;
            }

            for(int i=0;i<ne;i++){
                if(!fgets(line,sizeof(line),f)){
                    sb_append(log,"ERROR: Unexpected EOF while reading elements\n");
                    free(nodes); free(elems); fclose(f);
                    return -1;
                }

                int id, type, ntags;
                char *p = line;
                if(sscanf(p,"%d %d %d", &id,&type,&ntags) != 3){
                    sb_append(log,"ERROR: Bad element line\n");
                    free(nodes); free(elems); fclose(f);
                    return -1;
                }

                // προχώρα μετά τα 3 πρώτα ints
                for(int k=0;k<3;k++){
                    while(*p==' '||*p=='\t') p++;
                    while(*p!=' '&&*p!='\t'&&*p!='\0') p++;
                }
                // skip tags
                for(int t=0;t<ntags;t++){
                    while(*p==' '||*p=='\t') p++;
                    while(*p!=' '&&*p!='\t'&&*p!='\0') p++;
                }

                // διάβασε node IDs
                int n1=0,n2=0,n3=0,n4=0;
                while(*p==' '||*p=='\t') p++;
                n1 = atoi(p);
                while(*p>' ') p++;
                while(*p==' '||*p=='\t') p++;
                n2 = atoi(p);
                while(*p>' ') p++;
                while(*p==' '||*p=='\t') p++;
                n3 = atoi(p);
                if(type == 3){
                    while(*p>' ') p++;
                    while(*p==' '||*p=='\t') p++;
                    n4 = atoi(p);
                }

                elems[i].id   = id;
                elems[i].type = type;
                elems[i].nn   = 0;

                if(type == 2){ // triangle
                    elems[i].nn    = 3;
                    elems[i].n[0]  = n1;
                    elems[i].n[1]  = n2;
                    elems[i].n[2]  = n3;
                } else if(type == 3){ // quad
                    elems[i].nn    = 4;
                    elems[i].n[0]  = n1;
                    elems[i].n[1]  = n2;
                    elems[i].n[2]  = n3;
                    elems[i].n[3]  = n4;
                } else {
                    // unsupported element type → αγνοούμε (nn=0)
                }
            }
            sb_appendf(log, "Loaded elements: %d\n", ne);
        }
    }

    fclose(f);

    if(!nodes || !elems){
        sb_append(log,"ERROR: Missing $Nodes or $Elements in .msh\n");
        free(nodes);
        free(elems);
        return -1;
    }

    *nodes_out = nodes;
    *num_nodes = nn;
    *elems_out = elems;
    *num_elems = ne;
    return 0;
}

// ======================= Κύρια συνάρτηση: msh_to_nec2 =======================

int msh_to_nec2(
    const char *msh_file,
    const char *output_nec,
    double minfreq,
    double maxfreq,
    int nsteps,
    const char *units,      // "m" or "mm"
    double dist_tol,
    double msr,
    StringBuf *log_out)
{
    StringBuf log = {0};

    // Units handling (ίδια φιλοσοφία με STL)
    double dim = 1.0;
    if(units && strcmp(units,"mm")==0){
        sb_append(&log, "MSH file units are in millimeters:\n");
        dim = 1000.0;
    } else if(units && strcmp(units,"m")==0){
        sb_append(&log, "MSH file units are in meters:\n");
        dim = 1.0;
    } else {
        sb_append(&log, "You didn't enter a valid units value; assuming meters.\n");
        dim = 1.0;
    }

    sb_append(&log, "Mode: Gmsh .msh -> NEC2\n");

    // Parse .msh
    MshNode *nodes = NULL;
    MshElem *elems = NULL;
    int nn = 0, ne = 0;
    if(parse_msh(msh_file, &nodes, &nn, &elems, &ne, &log) != 0){
        *log_out = log;
        return 1;
    }

    // Frequency-related info (όπως STL)
    double wl = (300.0 * dim) / maxfreq; // wavelength in file units (m ή mm)
    double stepfreq = (nsteps>1) ? ((maxfreq - minfreq)/(nsteps-1)) : 0.0;
    double r = (msr == 0.0) ? ((wl * 0.025)/M_PI) : msr; // radius in file units

    sb_appendf(&log, "Min frequency: %.6f MHz\n", minfreq);
    sb_appendf(&log, "Max frequency: %.6f MHz\n", maxfreq);
    sb_appendf(&log, "Steps: %d (Δf = %.6f MHz)\n", nsteps, stepfreq);

    // Συλλογή edges
    sb_append(&log, "Collecting edges...\n");

    int maxEdges = ne * 4;
    Edge *edges = (Edge*)malloc((size_t)maxEdges * sizeof(Edge));
    if(!edges){
        sb_append(&log, "ERROR: Out of memory for edges.\n");
        free(nodes); free(elems);
        *log_out = log;
        return 2;
    }
    int ed = 0;

    for(int i=0;i<ne;i++){
        if(elems[i].nn == 0) continue; // unsupported element
        int nnodes = elems[i].nn;
        int *n = elems[i].n;
        for(int j=0;j<nnodes;j++){
            int a = n[j];
            int b = n[(j+1)%nnodes];
            if(a == b) continue;
            Edge e;
            e.n1 = (a<b ? a : b);
            e.n2 = (a<b ? b : a);
            edges[ed++] = e;
        }
    }

    sb_appendf(&log, "Raw edges: %d\n", ed);

    // Unique edges με optional tolerance
    Edge *uniq = (Edge*)malloc((size_t)ed * sizeof(Edge));
    if(!uniq){
        sb_append(&log, "ERROR: Out of memory for unique edges.\n");
        free(nodes); free(elems); free(edges);
        *log_out = log;
        return 3;
    }
    int u = 0;

    if(dist_tol <= 0.0){
        // απλό integer-based dedup
        for(int i=0;i<ed;i++){
            int dup = 0;
            for(int j=0;j<u;j++){
                if(uniq[j].n1 == edges[i].n1 &&
                   uniq[j].n2 == edges[i].n2){
                    dup = 1; break;
                }
            }
            if(!dup){
                uniq[u++] = edges[i];
            }
        }
    } else {
        // distance-based dedup (στο χώρο των nodes)
        for(int i=0;i<ed;i++){
            const MshNode *A = find_node(nodes, nn, edges[i].n1);
            const MshNode *B = find_node(nodes, nn, edges[i].n2);
            if(!A || !B) continue;

            int dup = 0;
            for(int j=0;j<u;j++){
                const MshNode *C = find_node(nodes, nn, uniq[j].n1);
                const MshNode *D = find_node(nodes, nn, uniq[j].n2);
                if(!C || !D) continue;
                if(dist3(A,C) <= dist_tol && dist3(B,D) <= dist_tol){
                    dup = 1; break;
                }
            }
            if(!dup){
                uniq[u++] = edges[i];
            }
        }
    }

    sb_appendf(&log, "Unique edges: %d\n", u);

    // Υπολογισμός mean segment length για diagnostics
    double raw_len_sum = 0.0;
    int cnt_len = 0;
    for(int i=0;i<u;i++){
        const MshNode *A = find_node(nodes, nn, uniq[i].n1);
        const MshNode *B = find_node(nodes, nn, uniq[i].n2);
        if(!A || !B) continue;
        double d = dist3(A,B);
        if(d > 0.0){
            raw_len_sum += d;
            cnt_len++;
        }
    }

    // Radius  (αν msr==0 το έχουμε ήδη από Equal Area / wl)
    if(r <= 0.0){
        if(cnt_len > 0){
            double mean = raw_len_sum / cnt_len;
            r = mean / 100.0;
        } else {
            r = 0.001;
        }
    }
    sb_appendf(&log, "Wire_Radius (file units): %.6f\n", r);

    // Άνοιγμα .nec
    FILE *out = fopen(output_nec, "w");
    if(!out){
        sb_appendf(&log, "ERROR: Cannot open output NEC file '%s': %s\n",
                   output_nec, strerror(errno));
        free(nodes); free(elems); free(edges); free(uniq);
        *log_out = log;
        return 4;
    }

    // Header (παρόμοιο με STL)
    fprintf(out, "CM MSH mesh file to NEC2 Converter\nCM\nCE\n");
    fprintf(out, "CM MinFreq: %.6f MHz\n", minfreq);
    fprintf(out, "CM MaxFreq: %.6f MHz\n", maxfreq);
    fprintf(out, "CM Steps: %d   dF: %.6f MHz\n", nsteps, stepfreq);

    int tag = 1;
    for(int i=0;i<u;i++){
        const MshNode *A = find_node(nodes, nn, uniq[i].n1);
        const MshNode *B = find_node(nodes, nn, uniq[i].n2);
        if(!A || !B) continue;
        if(A->x==B->x && A->y==B->y && A->z==B->z) continue;

        // GW με συντεταγμένες σε "file units" (m ή mm)
        fprintf(out, "GW %d 1 %.5f %.5f %.5f %.5f %.5f %.5f %.5f\n",
                tag++,
                A->x, A->y, A->z,
                B->x, B->y, B->z,
                r);
    }
    int num_segments = tag-1;

    // MM -> GS card όπως στο STL
    if(dim == 1000.0){
        fprintf(out, "GS 0 0 1.00000E-03 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n");
        sb_append(&log, "Because the units are in mm, a GS card with a mult factor 0.001 was added.\n");
    }

    // GE / FR / EX / EN όπως στο STL core (απλουστευμένα)
    fprintf(out, "GE 0\n");
    fprintf(out,
            "FR 0 %d 0 0 %.6f %.6f 0.00000E+00 0.00000E+00 0.00000E+00 0.00000E+00\n",
            nsteps, minfreq, stepfreq);
    fprintf(out, "EX 0 1 1 0 1 0\n");
    fprintf(out, "EN\n");

    fclose(out);

    sb_append(&log, "NEC file written OK.\n");

    // Diagnostics παρόμοια με STL
    sb_append(&log, "An excitation source (EX card) should also be added to a specific segment.\n");
    sb_appendf(&log, "Number of segments: %d\n", num_segments);

    double MeanSegLength = (cnt_len>0) ? (raw_len_sum / cnt_len) : 0.0;
    double MSL = (dim != 0.0) ? (MeanSegLength / dim) : 0.0;
    double WR  = (dim != 0.0) ? (r / dim) : 0.0;
    double MSLtoWR = (WR != 0.0) ? (MSL / WR) : INFINITY;
    double WLtoMSL = (MSL != 0.0) ? ((wl/dim) / MSL) : INFINITY;

    sb_appendf(&log, "Wavelength at maximum simulation frequency (m): %.6f\n", (wl / dim));
    sb_appendf(&log, "Mean segments length (m): %.6f\n", MSL);
    sb_appendf(&log, "Wire_Radius (m): %.6f\n", WR);
    sb_appendf(&log, "Simulation frequency cannot be less than (MHz): %.6f\n", (3 / MSL));
    sb_appendf(&log, "According to Equal Area Rule theory for rectangle grid the radius should be (m): %.6f\n",
               MSL * 0.16);
    sb_appendf(&log, "According to Equal Area Rule theory for arbitary shape grid the radius should be (m): %.6f\n",
               MSL * 0.0689);

    if(WR != 0.0 && MSLtoWR < 2.0){
        sb_appendf(&log, "ERROR: The ratio \"Mean_Segments_Length/Wire_Radius\" is: %.5f\n", MSLtoWR);
        sb_append(&log, "For accurate results this Ratio must be >= 2.\n");
    } else if(WR != 0.0 && MSLtoWR <= 8.0){
        sb_appendf(&log, "Ratio \"Mean_Segments_Length/Wire_Radius\": %.5f\n", MSLtoWR);
        sb_append(&log, "Because the Mean_Segments_Length/Wire_Radius Ratio is smaller than 8 an Extended Kernel card should be considered.\n");
    } else {
        sb_appendf(&log, "Ratio \"Mean_Segments_Length/Wire_Radius\": %.5f\n", MSLtoWR);
    }

    if(WLtoMSL < 5.0){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "ERROR!!! Because the ratio \"Wavelength/MeanSegmentsLength\" is < 5,\n");
        sb_append(&log, "the simulation results will be unreliable.\n");
    } else if(WLtoMSL < 10.0){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "WARNING!!! Because Ratio \"Wavelength/MeanSegmentsLength\" is >= 5 and <10,\n");
        sb_append(&log, "the simulation will be faster but the results may be less accurate.\n");
    } else if(WLtoMSL > 10.0 && MSLtoWR >= 2.0){
        sb_appendf(&log, "Ratio \"Wavelength/MeanSegmentsLength\": %.5f\n", WLtoMSL);
        sb_append(&log, "No Errors, No Warnings\n");
    }

    sb_append(&log, "End of the Translation\n");

    // καθάρισμα μνήμης
    free(nodes);
    free(elems);
    free(edges);
    free(uniq);

    *log_out = log;
    return 0;
}
