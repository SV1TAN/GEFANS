// gmsh2nec5.c - Convert Gmsh .msh (line + triangle/quad surface mesh) to NEC-5 GW + NL + .nec stub
// ---------------------------------------------------------------------------------
// Supports:
//   * Gmsh MSH v2.2 ASCII ($Nodes/$Elements)
//   * Gmsh MSH v4.1 ASCII ($Nodes/$Elements blocks)
// Focus:
//   * Straight line elements (Gmsh element type 1: 2-node line) converted to NEC GW wires
//   * Triangular surface elements (Gmsh element type 2: 3-node triangle)
//   * Quadrilateral surface elements (Gmsh element type 3: 4-node quad)
//   * Quads that touch imported Gmsh line/wire nodes are split into triangles,
//     because NEC5 wire-to-surface junctions require triangular patches at the junction.
//   * Optionally accepts higher-order quad (type 16: 8-node) by taking first 4 nodes (warning).
//
// Output:
//   <outbase>.nl :
//       line1: Nnodes
//       next Nnodes lines: "x y z"
//       next line: Nelems
//       next Nelems lines: "n1 n2 n3" or "n1 n2 n3 n4" (1-based indices into node list)
//   <outbase>.nec : simple stub that references the NL file.
//
// Usage:
//   gmsh2nec5 <in.msh> <outbase> [options]
//
// Options:
//   -s <scale>        Scale factor applied to coordinates (default 1)
//   -eps <rel_eps>    Relative epsilon for (optional) node merge: eps_abs = rel_eps*bbox_diag (default 1e-9)
//   -no_orient        Do not attempt to orient quads consistently (default: orient)
//   -no_checks        Skip manifold/degenerate checks (default: checks enabled)
//   -stats            Print stats to stdout
//
// NEC5 note:
//   Imported Gmsh type-1 line elements are written as NEC GW wires. If a quad surface
//   element touches any imported line-node, that quad is split into two triangles so the
//   wire endpoint is connected to triangular patches. Other quads are preserved.
//   The generated .nec writes the NL card before the GW cards; this ordering has proven
//   more robust with NEC5 for NL+wire junction models.
//
// Notes:
//   * Orientation: We try to orient elements consistently per connected component using edge adjacency.
//     This does NOT guarantee "outward" normals (needs a closed volume). It only makes neighbors consistent.
//   * For very large meshes, keep rel_eps very small (like 1e-9) so you don't accidentally merge distinct nodes.
//
// Build:
//   Windows (icx):
//     icx /O2 gmsh2nec5.c /Fe:gmsh2nec5.exe
//   Linux:
//     gcc -O2 -std=c11 gmsh2nec5.c -o gmsh2nec5 -lm
//
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <math.h>

#ifdef _WIN32
  #include <windows.h>
#endif

#ifndef _countof
#define _countof(a) (sizeof(a)/sizeof((a)[0]))
#endif

typedef struct { double x,y,z; } Vec3;
typedef struct { int a,b,c,d; } Quad; /* d==0 means triangle; d>0 means quad */

static int elem_nv(Quad q) { return (q.d > 0) ? 4 : 3; }
static int elem_v(Quad q, int i) { return (i==0)?q.a:(i==1)?q.b:(i==2)?q.c:q.d; }

typedef struct {
    int64_t tag;
    Vec3 p;
} TaggedNode;

typedef struct {
    TaggedNode* data;
    size_t n, cap;
} TaggedNodeVec;

typedef struct {
    Quad* data;
    size_t n, cap;
} QuadVec;

typedef struct { int a,b; int group; } LineElem;
typedef struct {
    LineElem* data;
    size_t n, cap;
} LineVec;

typedef struct {
    int tag;
    int group;
    int nseg;
    int start_node_tag, end_node_tag;
    Vec3 p1, p2;
} WireCard;
typedef struct {
    WireCard* data;
    size_t n, cap;
} WireVec;

static void die(const char* msg) {
    fprintf(stderr, "Error: %s\n", msg);
    exit(1);
}
static void* xmalloc(size_t n) {
    void* p = malloc(n);
    if (!p) die("out of memory");
    return p;
}
static void* xrealloc(void* p, size_t n) {
    void* q = realloc(p, n);
    if (!q) die("out of memory");
    return q;
}
static void tn_push(TaggedNodeVec* v, int64_t tag, Vec3 p) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap*2 : 4096;
        v->data = (TaggedNode*)xrealloc(v->data, v->cap*sizeof(TaggedNode));
    }
    v->data[v->n++] = (TaggedNode){ tag, p };
}
static void q_push(QuadVec* v, Quad q) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap*2 : 4096;
        v->data = (Quad*)xrealloc(v->data, v->cap*sizeof(Quad));
    }
    v->data[v->n++] = q;
}
static void line_push(LineVec* v, LineElem e) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap*2 : 256;
        v->data = (LineElem*)xrealloc(v->data, v->cap*sizeof(LineElem));
    }
    v->data[v->n++] = e;
}
static void wire_push(WireVec* v, WireCard w) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap*2 : 16;
        v->data = (WireCard*)xrealloc(v->data, v->cap*sizeof(WireCard));
    }
    v->data[v->n++] = w;
}

static int cmp_i64(const void* a, const void* b) {
    int64_t x = *(const int64_t*)a;
    int64_t y = *(const int64_t*)b;
    return (x<y)?-1:(x>y)?1:0;
}
static int cmp_taggednode_tag(const void* a, const void* b) {
    int64_t x = ((const TaggedNode*)a)->tag;
    int64_t y = ((const TaggedNode*)b)->tag;
    return (x<y)?-1:(x>y)?1:0;
}

static int64_t parse_i64(const char* s) {
    char* e = NULL;
    long long v = strtoll(s, &e, 10);
    if (!e || e==s) die("parse int failed");
    return (int64_t)v;
}
static double parse_f64(const char* s) {
    char* e = NULL;
    double v = strtod(s, &e);
    if (!e || e==s) die("parse double failed");
    return v;
}

// -------- Simple line tokenizer (reads one non-empty, non-comment line) --------
static int read_line(FILE* f, char* buf, size_t cap) {
    while (fgets(buf, (int)cap, f)) {
        size_t n = strlen(buf);
        while (n && (buf[n-1]=='\n' || buf[n-1]=='\r')) buf[--n] = 0;
        // trim leading spaces
        char* p = buf;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p==0) continue;
        if (*p=='#') continue;
        if (p!=buf) memmove(buf, p, strlen(p)+1);
        return 1;
    }
    return 0;
}

// -------- MSH v2.2 ASCII --------
static void parse_msh_v2(FILE* f, double scale, TaggedNodeVec* nodes, QuadVec* quads, LineVec* lines, int* had_type16) {
    char line[4096];
    int in_nodes = 0, in_elems = 0;

    int expect_nodes_count = 0;
    int expect_elems_count = 0;

    while (read_line(f, line, sizeof(line))) {
        if (strcmp(line, "$Nodes")==0) {
            in_nodes = 1; in_elems = 0;
            expect_nodes_count = 1;
            continue;
        }
        if (strcmp(line, "$EndNodes")==0) { in_nodes=0; continue; }
        if (strcmp(line, "$Elements")==0) {
            in_elems = 1; in_nodes = 0;
            expect_elems_count = 1;
            continue;
        }
        if (strcmp(line, "$EndElements")==0) { in_elems=0; continue; }

        if (in_nodes) {
            if (expect_nodes_count) {
                // count line (we don't strictly need it)
                (void)parse_i64(line);
                expect_nodes_count = 0;
                continue;
            }
            // id x y z
            char* tok[8]; int nt=0;
            char* p=line;
            while (*p) {
                while (*p && isspace((unsigned char)*p)) p++;
                if (!*p) break;
                tok[nt++] = p;
                while (*p && !isspace((unsigned char)*p)) p++;
                if (*p) *p++=0;
                if (nt==8) break;
            }
            if (nt < 4) die("bad $Nodes line in v2");
            int64_t id = parse_i64(tok[0]);
            Vec3 v = { parse_f64(tok[1])*scale, parse_f64(tok[2])*scale, parse_f64(tok[3])*scale };
            tn_push(nodes, id, v);
            continue;
        }

        if (in_elems) {
            if (expect_elems_count) {
                // count line (we don't strictly need it)
                (void)parse_i64(line);
                expect_elems_count = 0;
                continue;
            }

            // elm-number elm-type num-tags <tags...> node-list...
            // We care about type 1 (line2), type 2 (tri3), type 3 (quad4) and type 16 (quad8)
            char* tok[128]; int nt=0;
            char* p=line;
            while (*p && nt<128) {
                while (*p && isspace((unsigned char)*p)) p++;
                if (!*p) break;
                tok[nt++] = p;
                while (*p && !isspace((unsigned char)*p)) p++;
                if (*p) *p++=0;
            }
            if (nt < 4) die("bad $Elements line in v2");
            int etype = (int)parse_i64(tok[1]);
            int num_tags = (int)parse_i64(tok[2]);
            int idx = 3 + num_tags;
            if (idx >= nt) continue;

            if (etype == 1) {
                if (idx + 2 > nt) die("line2 element missing nodes");
                int phys = (num_tags >= 1) ? (int)parse_i64(tok[3]) : 0;
                int geom = (num_tags >= 2) ? (int)parse_i64(tok[4]) : phys;
                LineElem e = { (int)parse_i64(tok[idx+0]), (int)parse_i64(tok[idx+1]), geom };
                line_push(lines, e);
            } else if (etype == 2) {
                if (idx + 3 > nt) die("tri3 element missing nodes");
                Quad q = { (int)parse_i64(tok[idx+0]), (int)parse_i64(tok[idx+1]), (int)parse_i64(tok[idx+2]), 0 };
                q_push(quads, q);
            } else if (etype == 3) {
                if (idx + 4 > nt) die("quad4 element missing nodes");
                Quad q = { (int)parse_i64(tok[idx+0]), (int)parse_i64(tok[idx+1]), (int)parse_i64(tok[idx+2]), (int)parse_i64(tok[idx+3]) };
                q_push(quads, q);
            } else if (etype == 16) {
                // quad8 (2nd order) - take first 4 corner nodes
                if (idx + 8 > nt) die("quad8 element missing nodes");
                Quad q = { (int)parse_i64(tok[idx+0]), (int)parse_i64(tok[idx+1]), (int)parse_i64(tok[idx+2]), (int)parse_i64(tok[idx+3]) };
                q_push(quads, q);
                *had_type16 = 1;
            }
            continue;
        }
    }
}

// -------- MSH v4.1 ASCII --------

static void parse_msh_v41(FILE* f, double scale, TaggedNodeVec* nodes, QuadVec* quads, LineVec* lines, int* had_type16) {
    char line[4096];
    while (read_line(f, line, sizeof(line))) {
        if (strcmp(line, "$Nodes")==0) {
            // header: numEntityBlocks numNodes minNodeTag maxNodeTag
            if (!read_line(f, line, sizeof(line))) die("unexpected EOF in $Nodes header");
            long long numBlocks = 0, numNodes = 0;
            {
                char* tok[8]; int nt=0;
                char* p=line;
                while (*p && nt<8) {
                    while (*p && isspace((unsigned char)*p)) p++;
                    if (!*p) break;
                    tok[nt++] = p;
                    while (*p && !isspace((unsigned char)*p)) p++;
                    if (*p) *p++=0;
                }
                if (nt < 2) die("bad $Nodes header v4.1");
                numBlocks = parse_i64(tok[0]);
                numNodes  = parse_i64(tok[1]);
            }
            (void)numNodes;
            // blocks
            for (long long b=0;b<numBlocks;b++) {
                if (!read_line(f, line, sizeof(line))) die("unexpected EOF in $Nodes block header");
                int entDim=0; long long entTag=0, param=0; long long nIn=0;
                {
                    char* tok[8]; int nt=0;
                    char* p=line;
                    while (*p && nt<8) {
                        while (*p && isspace((unsigned char)*p)) p++;
                        if (!*p) break;
                        tok[nt++] = p;
                        while (*p && !isspace((unsigned char)*p)) p++;
                        if (*p) *p++=0;
                    }
                    if (nt < 4) die("bad $Nodes block header v4.1");
                    entDim = (int)parse_i64(tok[0]);
                    entTag = parse_i64(tok[1]);
                    param  = parse_i64(tok[2]);
                    nIn    = parse_i64(tok[3]);
                }
                (void)entDim; (void)entTag; (void)param;

                // read node tags (may span multiple lines)
                int64_t* tags = (int64_t*)xmalloc((size_t)nIn*sizeof(int64_t));
                long long got=0;
                while (got < nIn) {
                    if (!read_line(f, line, sizeof(line))) die("EOF in nodeTags");
                    char* p=line;
                    while (*p) {
                        while (*p && isspace((unsigned char)*p)) p++;
                        if (!*p) break;
                        char* s=p;
                        while (*p && !isspace((unsigned char)*p)) p++;
                        if (*p) *p++=0;
                        tags[got++] = parse_i64(s);
                        if (got==nIn) break;
                    }
                }
                // read coordinates: nIn lines typically (x y z) or (x y z u v w...)
                for (long long i=0;i<nIn;i++) {
                    if (!read_line(f, line, sizeof(line))) die("EOF in node coords");
                    char* tok[16]; int nt=0;
                    char* p=line;
                    while (*p && nt<16) {
                        while (*p && isspace((unsigned char)*p)) p++;
                        if (!*p) break;
                        tok[nt++] = p;
                        while (*p && !isspace((unsigned char)*p)) p++;
                        if (*p) *p++=0;
                    }
                    if (nt < 3) die("bad node coord line v4.1");
                    Vec3 v = { parse_f64(tok[0])*scale, parse_f64(tok[1])*scale, parse_f64(tok[2])*scale };
                    tn_push(nodes, tags[i], v);
                }
                free(tags);
            }
            // consume $EndNodes
            while (read_line(f, line, sizeof(line))) {
                if (strcmp(line, "$EndNodes")==0) break;
            }
        }
        else if (strcmp(line, "$Elements")==0) {
            // header: numEntityBlocks numElements minElementTag maxElementTag
            if (!read_line(f, line, sizeof(line))) die("EOF in $Elements header");
            long long numBlocks=0;
            {
                char* tok[8]; int nt=0;
                char* p=line;
                while (*p && nt<8) {
                    while (*p && isspace((unsigned char)*p)) p++;
                    if (!*p) break;
                    tok[nt++] = p;
                    while (*p && !isspace((unsigned char)*p)) p++;
                    if (*p) *p++=0;
                }
                if (nt < 1) die("bad $Elements header v4.1");
                numBlocks = parse_i64(tok[0]);
            }

            for (long long b=0;b<numBlocks;b++) {
                if (!read_line(f, line, sizeof(line))) die("EOF in $Elements block header");
                int entDim=0; long long entTag=0; int elType=0; long long nIn=0;
                {
                    char* tok[8]; int nt=0;
                    char* p=line;
                    while (*p && nt<8) {
                        while (*p && isspace((unsigned char)*p)) p++;
                        if (!*p) break;
                        tok[nt++] = p;
                        while (*p && !isspace((unsigned char)*p)) p++;
                        if (*p) *p++=0;
                    }
                    if (nt < 4) die("bad $Elements block header v4.1");
                    entDim = (int)parse_i64(tok[0]);
                    entTag = parse_i64(tok[1]);
                    elType = (int)parse_i64(tok[2]);
                    nIn    = parse_i64(tok[3]);
                }
                (void)entTag;
                // We only take surface blocks entDim==2 (triangles/quads on surfaces).
                for (long long i=0;i<nIn;i++) {
                    if (!read_line(f, line, sizeof(line))) die("EOF in element list");
                    // elementTag followed by nodeTags...
                    char* tok[32]; int nt=0;
                    char* p=line;
                    while (*p && nt<32) {
                        while (*p && isspace((unsigned char)*p)) p++;
                        if (!*p) break;
                        tok[nt++] = p;
                        while (*p && !isspace((unsigned char)*p)) p++;
                        if (*p) *p++=0;
                    }
                    if (nt < 2) continue;
                    if (entDim == 1 && elType == 1) {
                        if (nt < 1+2) die("line2 element line too short (v4.1)");
                        LineElem e = { (int)parse_i64(tok[1]), (int)parse_i64(tok[2]), (int)entTag };
                        line_push(lines, e);
                        continue;
                    }
                    if (entDim != 2) continue;

                    if (elType == 2) {
                        if (nt < 1+3) die("tri3 element line too short (v4.1)");
                        Quad q = { (int)parse_i64(tok[1]), (int)parse_i64(tok[2]), (int)parse_i64(tok[3]), 0 };
                        q_push(quads, q);
                    } else if (elType == 3) {
                        if (nt < 1+4) { // elementTag + 4 nodes
                            // some lines may be wrapped in weird exports; we won't support that here
                            die("quad4 element line too short (v4.1)");
                        }
                        Quad q = { (int)parse_i64(tok[1]), (int)parse_i64(tok[2]), (int)parse_i64(tok[3]), (int)parse_i64(tok[4]) };
                        q_push(quads, q);
                    } else if (elType == 16) {
                        if (nt < 1+8) die("quad8 element line too short (v4.1)");
                        Quad q = { (int)parse_i64(tok[1]), (int)parse_i64(tok[2]), (int)parse_i64(tok[3]), (int)parse_i64(tok[4]) };
                        q_push(quads, q);
                        *had_type16 = 1;
                    }
                }
            }

            while (read_line(f, line, sizeof(line))) {
                if (strcmp(line, "$EndElements")==0) break;
            }
        }
    }
}

// ---------- Node tag -> coordinate lookup (binary search after sort) ----------
static Vec3 lookup_node(const TaggedNodeVec* nodes, int64_t tag, int* ok) {
    size_t lo=0, hi=nodes->n;
    while (lo<hi) {
        size_t mid = lo + (hi-lo)/2;
        int64_t t = nodes->data[mid].tag;
        if (t==tag) { *ok=1; return nodes->data[mid].p; }
        if (t<tag) lo=mid+1; else hi=mid;
    }
    *ok=0;
    return (Vec3){0,0,0};
}

// ---------- EPS merge via quantized grid key ----------
typedef struct { int64_t kx,ky,kz; int idx; } KeyMap;
static int cmp_keymap(const void* a, const void* b) {
    const KeyMap* A=(const KeyMap*)a; const KeyMap* B=(const KeyMap*)b;
    if (A->kx!=B->kx) return (A->kx<B->kx)?-1:1;
    if (A->ky!=B->ky) return (A->ky<B->ky)?-1:1;
    if (A->kz!=B->kz) return (A->kz<B->kz)?-1:1;
    return A->idx - B->idx;
}

// Build used node list from surface elements; remap node tags to 1..N; optionally merge close nodes.
static void build_used_nodes_and_remap(
    const TaggedNodeVec* allNodesSorted,
    QuadVec* quads_inout, // on entry: element node = gmsh tag (fits in int), d=0 for tri. on exit: node = 1..N
    double rel_eps,
    int do_checks,
    int do_stats,
    Vec3** out_nodes, size_t* out_nnodes,
    double* out_bbox_diag,
    size_t* out_raw_used_nodes
) {
    // Collect used tags
    size_t nq = quads_inout->n;
    int64_t* used = (int64_t*)xmalloc(nq*4*sizeof(int64_t));
    size_t nu=0;
    for (size_t i=0;i<nq;i++) {
        Quad q = quads_inout->data[i];
        int nv = elem_nv(q);
        for (int k=0;k<nv;k++) used[nu++] = (int64_t)elem_v(q,k);
    }
    qsort(used, nu, sizeof(int64_t), cmp_i64);
    // unique
    size_t nun=0;
    for (size_t i=0;i<nu;i++) {
        if (i==0 || used[i]!=used[i-1]) used[nun++] = used[i];
    }
    *out_raw_used_nodes = nun;

    // Lookup coords & bbox
    Vec3* pts = (Vec3*)xmalloc(nun*sizeof(Vec3));
    Vec3 bmin={1e300,1e300,1e300}, bmax={-1e300,-1e300,-1e300};
    for (size_t i=0;i<nun;i++) {
        int ok=0;
        Vec3 p = lookup_node(allNodesSorted, used[i], &ok);
        if (!ok) die("element references missing node tag (msh)");

        pts[i]=p;
        if (p.x<bmin.x) bmin.x=p.x;
        if (p.y<bmin.y) bmin.y=p.y;
        if (p.z<bmin.z) bmin.z=p.z;
        if (p.x>bmax.x) bmax.x=p.x;
        if (p.y>bmax.y) bmax.y=p.y;
        if (p.z>bmax.z) bmax.z=p.z;
    }
    double dx=bmax.x-bmin.x, dy=bmax.y-bmin.y, dz=bmax.z-bmin.z;
    double bbox_diag = sqrt(dx*dx+dy*dy+dz*dz);
    if (!(bbox_diag>0)) bbox_diag = 1.0;
    *out_bbox_diag = bbox_diag;

    double eps_abs = rel_eps * bbox_diag;
    if (!(eps_abs>0)) eps_abs = 0.0;

    // map used tag -> compact index (before merge)
    // We'll build arrays tag->idx via binary search in used[] (sorted unique).
    // Then remap quads by searching each tag.
    // If merge is enabled, we additionally create master indices (after merge).

    // Build merge mapping
    int* map_to_master = (int*)xmalloc(nun*sizeof(int));
    int nmasters = 0;
    Vec3* masters = NULL;
    if (eps_abs > 0.0) {
        KeyMap* km = (KeyMap*)xmalloc(nun*sizeof(KeyMap));
        for (size_t i=0;i<nun;i++) {
            double x=pts[i].x, y=pts[i].y, z=pts[i].z;
            int64_t kx = (int64_t)llround(x/eps_abs);
            int64_t ky = (int64_t)llround(y/eps_abs);
            int64_t kz = (int64_t)llround(z/eps_abs);
            km[i] = (KeyMap){kx,ky,kz,(int)i};
        }
        qsort(km, nun, sizeof(KeyMap), cmp_keymap);
        // Scan bins with same key, choose first as master, but also verify actual distance <= eps_abs
        masters = (Vec3*)xmalloc(nun*sizeof(Vec3));
        for (size_t i=0;i<nun;) {
            size_t j=i+1;
            while (j<nun && km[j].kx==km[i].kx && km[j].ky==km[i].ky && km[j].kz==km[i].kz) j++;
            // choose first as master
            int master_idx = km[i].idx;
            Vec3 mp = pts[master_idx];
            int master_id = nmasters++;
            masters[master_id] = mp;
            // assign all in bin (with distance check)
            for (size_t t=i;t<j;t++) {
                int idx = km[t].idx;
                Vec3 p = pts[idx];
                double ddx=p.x-mp.x, ddy=p.y-mp.y, ddz=p.z-mp.z;
                double d2 = ddx*ddx + ddy*ddy + ddz*ddz;
                if (d2 <= eps_abs*eps_abs) map_to_master[idx] = master_id;
                else {
                    // too far -> new master
                    int mid2 = nmasters++;
                    masters[mid2] = p;
                    map_to_master[idx] = mid2;
                }
            }
            i=j;
        }
        free(km);
    } else {
        masters = (Vec3*)xmalloc(nun*sizeof(Vec3));
        for (size_t i=0;i<nun;i++) { map_to_master[i]=(int)i; masters[i]=pts[i]; }
        nmasters = (int)nun;
    }

    // Now we need final node list = masters (0..nmasters-1) but it's not compact if we created extra masters.
    // Here it is compact already. Great.
    // Create mapping from original used tag -> final index (1..nmasters):
    // We'll build tag_final_index for each used[i] by using map_to_master[i] + 1.
    int* tag_final = (int*)xmalloc(nun*sizeof(int));
    for (size_t i=0;i<nun;i++) tag_final[i] = map_to_master[i] + 1;

    // Remap elements: for each node tag (int), binary search in used[] to get position, then tag_final[pos]
    for (size_t qi=0; qi<nq; qi++) {
        Quad q = quads_inout->data[qi];
        int nv = elem_nv(q);
        int64_t tags4[4] = { q.a, q.b, q.c, q.d };
        int out4[4] = {0,0,0,0};
        for (int k=0;k<nv;k++) {
            int64_t t = tags4[k];
            // bsearch in used[0..nun)
            size_t lo=0, hi=nun;
            while (lo<hi) {
                size_t mid = lo+(hi-lo)/2;
                if (used[mid]==t) { out4[k]=tag_final[mid]; break; }
                if (used[mid]<t) lo=mid+1; else hi=mid;
            }
            if (lo>=hi) die("internal remap error");
        }
        quads_inout->data[qi] = (Quad){out4[0],out4[1],out4[2], (nv==4)?out4[3]:0};
    }

    // Degenerate checks: remove elements with repeated vertices
    if (do_checks) {
        size_t w=0;
        for (size_t i=0;i<nq;i++) {
            Quad q = quads_inout->data[i];
            int a=q.a,b=q.b,c=q.c,d=q.d;
            int deg = (a==b)||(b==c)||(a==c);
            if (q.d>0) deg = deg || (c==d)||(d==a)||(a==d)||(b==d);
            if (!deg) quads_inout->data[w++] = q;
        }
        quads_inout->n = w;
    }

    // return nodes = masters
    Vec3* out = (Vec3*)xmalloc((size_t)nmasters*sizeof(Vec3));
    for (int i=0;i<nmasters;i++) out[i]=masters[i];

    free(used);
    free(pts);
    free(map_to_master);
    free(tag_final);
    free(masters);

    *out_nodes = out;
    *out_nnodes = (size_t)nmasters;

    (void)do_stats;
}

// ---------- Split only quads that touch imported wire/line nodes ----------
static int cmp_int_asc(const void* a, const void* b) {
    int x = *(const int*)a;
    int y = *(const int*)b;
    return (x > y) - (x < y);
}

static int int_in_sorted_unique(const int* arr, size_t n, int x) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo)/2;
        if (arr[mid] == x) return 1;
        if (arr[mid] < x) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}

static void split_quad_at_vertex(Quad q, int vpos, Quad* t1, Quad* t2) {
    int v[4] = { q.a, q.b, q.c, q.d };
    /* Split using the diagonal from the wire-connected vertex to the opposite vertex.
       This makes both triangles include the wire-connected vertex, which is what NEC5
       needs for a wire endpoint connected to triangular surface patches. */
    int a = v[vpos];
    int b = v[(vpos + 1) & 3];
    int c = v[(vpos + 2) & 3];
    int d = v[(vpos + 3) & 3];
    *t1 = (Quad){ a, b, c, 0 };
    *t2 = (Quad){ a, c, d, 0 };
}

static double nodes_bbox_diag(const TaggedNodeVec* nodes) {
    if (!nodes || nodes->n == 0) return 1.0;
    Vec3 bmin={1e300,1e300,1e300}, bmax={-1e300,-1e300,-1e300};
    for (size_t i=0; i<nodes->n; i++) {
        Vec3 p = nodes->data[i].p;
        if (p.x<bmin.x) bmin.x=p.x;
        if (p.y<bmin.y) bmin.y=p.y;
        if (p.z<bmin.z) bmin.z=p.z;
        if (p.x>bmax.x) bmax.x=p.x;
        if (p.y>bmax.y) bmax.y=p.y;
        if (p.z>bmax.z) bmax.z=p.z;
    }
    double dx=bmax.x-bmin.x, dy=bmax.y-bmin.y, dz=bmax.z-bmin.z;
    double d = sqrt(dx*dx + dy*dy + dz*dz);
    return (d > 0.0) ? d : 1.0;
}

static int vec3_close(Vec3 a, Vec3 b, double eps) {
    double dx=a.x-b.x, dy=a.y-b.y, dz=a.z-b.z;
    return (dx*dx + dy*dy + dz*dz) <= eps*eps;
}

static size_t split_quads_touching_line_nodes(QuadVec* quads, const LineVec* lines, const TaggedNodeVec* nodes_sorted, double rel_eps, int do_stats) {
    if (!quads || quads->n == 0 || !lines || lines->n == 0) return 0;

    size_t raw_n = 2 * lines->n;
    int* wire_nodes = (int*)xmalloc((raw_n + quads->n*4) * sizeof(int));
    Vec3* wire_pts = (Vec3*)xmalloc(raw_n * sizeof(Vec3));
    size_t wn = 0, wp = 0;
    for (size_t i=0; i<lines->n; i++) {
        int tags[2] = { lines->data[i].a, lines->data[i].b };
        for (int k=0; k<2; k++) {
            int ok = 0;
            Vec3 p = lookup_node(nodes_sorted, tags[k], &ok);
            if (!ok) die("line element references missing node tag while splitting wire junction quads");
            wire_nodes[wn++] = tags[k];
            wire_pts[wp++] = p;
        }
    }

    /* Gmsh can duplicate a geometrically identical point when a vertical wire endpoint is
       embedded in a transfinite/recombined surface.  In that case the line endpoint tag
       and the surface quad vertex tag differ, even though their coordinates coincide.
       Add any surface vertex whose coordinates coincide with an imported line node so
       the junction quads are still split into triangles for NEC5 wire-surface contact. */
    double eps_abs = rel_eps * nodes_bbox_diag(nodes_sorted);
    if (!(eps_abs > 0.0)) eps_abs = 1e-12;
    size_t coincident_added = 0;
    for (size_t i=0; i<quads->n; i++) {
        Quad q = quads->data[i];
        if (q.d <= 0) continue;
        int v[4] = { q.a, q.b, q.c, q.d };
        for (int k=0; k<4; k++) {
            int ok = 0;
            Vec3 pv = lookup_node(nodes_sorted, v[k], &ok);
            if (!ok) continue;
            for (size_t j=0; j<wp; j++) {
                if (vec3_close(pv, wire_pts[j], eps_abs)) {
                    wire_nodes[wn++] = v[k];
                    coincident_added++;
                    break;
                }
            }
        }
    }

    qsort(wire_nodes, wn, sizeof(int), cmp_int_asc);
    size_t uniq = 0;
    for (size_t i=0; i<wn; i++) {
        if (i == 0 || wire_nodes[i] != wire_nodes[i-1]) wire_nodes[uniq++] = wire_nodes[i];
    }
    wn = uniq;

    QuadVec out = {0};
    size_t split_count = 0;
    for (size_t i=0; i<quads->n; i++) {
        Quad q = quads->data[i];
        if (q.d <= 0) {
            q_push(&out, q);
            continue;
        }

        int v[4] = { q.a, q.b, q.c, q.d };
        int hit = -1;
        for (int k=0; k<4; k++) {
            if (int_in_sorted_unique(wire_nodes, wn, v[k])) { hit = k; break; }
        }

        if (hit >= 0) {
            Quad t1, t2;
            split_quad_at_vertex(q, hit, &t1, &t2);
            q_push(&out, t1);
            q_push(&out, t2);
            split_count++;
        } else {
            q_push(&out, q);
        }
    }

    free(wire_pts);
    free(wire_nodes);
    free(quads->data);
    quads->data = out.data;
    quads->n = out.n;
    quads->cap = out.cap;

    if (do_stats && (split_count || coincident_added)) {
        printf("Quads split at imported wire junction nodes: %zu (including coincident surface vertices; added matches before unique: %zu)\n", split_count, coincident_added);
    }
    return split_count;
}

// ---------- Orientation via edge adjacency BFS (flip triangles/quads) ----------
typedef struct { int u,v; int q; int e; } EdgeRec; // undirected key (min,max) stored separately
static int cmp_edgerec(const void* a, const void* b) {
    const EdgeRec* A=(const EdgeRec*)a; const EdgeRec* B=(const EdgeRec*)b;
    int au = (A->u < A->v) ? A->u : A->v;
    int av = (A->u < A->v) ? A->v : A->u;
    int bu = (B->u < B->v) ? B->u : B->v;
    int bv = (B->u < B->v) ? B->v : B->u;
    if (au!=bu) return (au<bu)?-1:1;
    if (av!=bv) return (av<bv)?-1:1;
    return 0;
}
static void quad_flip(Quad* q) {
    int a=q->a, b=q->b, c=q->c, d=q->d;
    if (d > 0) {
        // reverse quad orientation: (a b c d) -> (a d c b) keeps vertex a fixed
        q->a = a; q->b = d; q->c = c; q->d = b;
    } else {
        // reverse tri orientation: (a b c) -> (a c b) keeps vertex a fixed
        q->a = a; q->b = c; q->c = b; q->d = 0;
    }
}
static void orient_quads_consistently(QuadVec* quads) {
    size_t nq = quads->n;
    if (nq==0) return;

    // Build edge list
    EdgeRec* edges = (EdgeRec*)xmalloc(nq*4*sizeof(EdgeRec));
    size_t ne=0;
    for (size_t i=0;i<nq;i++) {
        Quad q = quads->data[i];
        int nv = elem_nv(q);
        int v[4]={q.a,q.b,q.c,q.d};
        for (int e=0;e<nv;e++) {
            int u=v[e], w=v[(e+1)%nv];
            edges[ne++] = (EdgeRec){u,w,(int)i,e};
        }
    }
    qsort(edges, ne, sizeof(EdgeRec), cmp_edgerec);

    // adjacency: for each quad, we will test neighbors via shared edge groups
    // We'll BFS per component using a simple queue.
    int* visited = (int*)xmalloc(nq*sizeof(int));
    for (size_t i=0;i<nq;i++) visited[i]=0;

    int* queue = (int*)xmalloc(nq*sizeof(int));

    for (size_t seed=0; seed<nq; seed++) {
        if (visited[seed]) continue;
        // start component
        size_t qh=0, qt=0;
        queue[qt++] = (int)seed;
        visited[seed]=1;

        while (qh<qt) {
            int qi = queue[qh++];
            // for each of its edges, find all other quads that share this undirected edge
            Quad q = quads->data[qi];
            int nv = elem_nv(q);
            int v[4]={q.a,q.b,q.c,q.d};
            for (int e=0;e<nv;e++) {
                int a=v[e], b=v[(e+1)%nv];
                int ku = (a<b)?a:b;
                int kv = (a<b)?b:a;

                // binary search in edges to find range with key (ku,kv)
                size_t lo=0, hi=ne;
                while (lo<hi) {
                    size_t mid = lo+(hi-lo)/2;
                    int mu = (edges[mid].u<edges[mid].v)?edges[mid].u:edges[mid].v;
                    int mv = (edges[mid].u<edges[mid].v)?edges[mid].v:edges[mid].u;
                    if (mu<ku || (mu==ku && mv<kv)) lo=mid+1; else hi=mid;
                }
                size_t start=lo;
                while (start<ne) {
                    int mu = (edges[start].u<edges[start].v)?edges[start].u:edges[start].v;
                    int mv = (edges[start].u<edges[start].v)?edges[start].v:edges[start].u;
                    if (mu!=ku || mv!=kv) break;
                    start++;
                }
                size_t end=start;
                // Actually we advanced start; need range [lo,end). We'll reconstruct correctly:
                start=lo;
                for (size_t idx=start; idx<end; idx++) {
                    int qj = edges[idx].q;
                    if (qj==qi) continue;
                    if (visited[qj]) continue;

                    // Determine if qj has this edge in same direction as qi; if so, flip qj.
                    Quad q2 = quads->data[qj];
                    int nv2 = elem_nv(q2);
                    int w[4]={q2.a,q2.b,q2.c,q2.d};
                    int same_dir=0, found=0;
                    for (int ee=0; ee<nv2; ee++) {
                        int x=w[ee], y=w[(ee+1)%nv2];
                        if ((x==a && y==b) || (x==b && y==a)) {
                            found=1;
                            if (x==a && y==b) same_dir=1;
                            break;
                        }
                    }
                    if (found && same_dir) {
                        quad_flip(&quads->data[qj]);
                    }
                    visited[qj]=1;
                    queue[qt++] = qj;
                }
            }
        }
    }

    free(edges);
    free(visited);
    free(queue);
}

// ---------- Manifold-ish edge statistics ----------
static void edge_stats(const QuadVec* quads, size_t* out_boundary, size_t* out_manifold2, size_t* out_nonmanifold) {
    size_t nq = quads->n;
    EdgeRec* edges = (EdgeRec*)xmalloc(nq*4*sizeof(EdgeRec));
    size_t ne=0;
    for (size_t i=0;i<nq;i++) {
        Quad q=quads->data[i];
        int nv = elem_nv(q);
        int v[4]={q.a,q.b,q.c,q.d};
        for (int e=0;e<nv;e++) edges[ne++] = (EdgeRec){v[e], v[(e+1)%nv], (int)i, e};
    }
    qsort(edges, ne, sizeof(EdgeRec), cmp_edgerec);

    size_t boundary=0, manifold2=0, nonman=0;
    for (size_t i=0;i<ne;) {
        int ku=(edges[i].u<edges[i].v)?edges[i].u:edges[i].v;
        int kv=(edges[i].u<edges[i].v)?edges[i].v:edges[i].u;
        size_t j=i+1;
        while (j<ne) {
            int mu=(edges[j].u<edges[j].v)?edges[j].u:edges[j].v;
            int mv=(edges[j].u<edges[j].v)?edges[j].v:edges[j].u;
            if (mu!=ku || mv!=kv) break;
            j++;
        }
        size_t count = j-i;
        if (count==1) boundary++;
        else if (count==2) manifold2++;
        else nonman++;
        i=j;
    }
    free(edges);
    *out_boundary=boundary;
    *out_manifold2=manifold2;
    *out_nonmanifold=nonman;
}


// ---------- Build NEC GW wires from Gmsh embedded line elements ----------
static int find_unused_incident_line(const LineVec* lines, const int* used, int group, int node_tag) {
    for (size_t i=0;i<lines->n;i++) {
        if (used[i]) continue;
        LineElem e = lines->data[i];
        if (e.group != group) continue;
        if (e.a == node_tag || e.b == node_tag) return (int)i;
    }
    return -1;
}

static WireVec build_wires_from_lines(const LineVec* lines, const TaggedNodeVec* nodes_sorted, double wire_radius, int do_stats) {
    WireVec wires = {0};
    if (!lines || lines->n == 0) return wires;

    int* used = (int*)xmalloc(lines->n * sizeof(int));
    for (size_t i=0;i<lines->n;i++) used[i]=0;

    int next_tag = 1;
    for (size_t i=0;i<lines->n;i++) {
        if (used[i]) continue;
        LineElem seed = lines->data[i];
        int group = seed.group;
        used[i] = 1;

        int left = seed.a;
        int right = seed.b;
        int nseg = 1;

        // Extend left side.
        int current = left;
        for (;;) {
            int j = find_unused_incident_line(lines, used, group, current);
            if (j < 0) break;
            used[j] = 1;
            LineElem e = lines->data[j];
            current = (e.a == current) ? e.b : e.a;
            left = current;
            nseg++;
        }

        // Extend right side.
        current = right;
        for (;;) {
            int j = find_unused_incident_line(lines, used, group, current);
            if (j < 0) break;
            used[j] = 1;
            LineElem e = lines->data[j];
            current = (e.a == current) ? e.b : e.a;
            right = current;
            nseg++;
        }

        int ok1=0, ok2=0;
        Vec3 p1 = lookup_node(nodes_sorted, left, &ok1);
        Vec3 p2 = lookup_node(nodes_sorted, right, &ok2);
        if (!ok1 || !ok2) die("line element references missing node tag (msh)");

        WireCard w;
        w.tag = next_tag++;
        w.group = group;
        w.nseg = nseg;
        w.start_node_tag = left;
        w.end_node_tag = right;
        w.p1 = p1;
        w.p2 = p2;
        (void)wire_radius; // radius is written as a common option in write_nec_stub
        wire_push(&wires, w);
    }

    if (do_stats) {
        printf("Line elements: %zu  NEC GW wires: %zu\n", lines->n, wires.n);
    }

    free(used);
    return wires;
}

// ---------- Write outputs ----------
static void write_nl(const char* outbase, const Vec3* nodes, size_t nn, const QuadVec* quads) {
    char path[4096];
    snprintf(path, sizeof(path), "%s.nl", outbase);
    FILE* f = fopen(path, "wb");
    if (!f) die("cannot write .nl");
    fprintf(f, "%zu\n", nn);
    for (size_t i=0;i<nn;i++) {
        fprintf(f, "%.12g %.12g %.12g\n", nodes[i].x, nodes[i].y, nodes[i].z);
    }
    fprintf(f, "%zu\n", quads->n);
    for (size_t i=0;i<quads->n;i++) {
        Quad q=quads->data[i];
        if (q.d > 0) fprintf(f, "%d %d %d %d\n", q.a, q.b, q.c, q.d);
        else fprintf(f, "%d %d %d\n", q.a, q.b, q.c);
    }
    fclose(f);
}

static void write_nec_stub(const char* inpath, const char* outbase, double scale, double rel_eps, double bbox_diag, size_t nn, size_t ne, size_t ntri, size_t nquad, int had_type16, const WireVec* wires, double wire_radius) {
    char path[4096];
    snprintf(path, sizeof(path), "%s.nec", outbase);
    FILE* f = fopen(path, "w");
    if (!f) die("cannot write .nec");
    const char* base = strrchr(outbase, '/');
    #ifdef _WIN32
      const char* base2 = strrchr(outbase, '\\');
      if (!base || (base2 && base2>base)) base = base2;
    #endif
    if (!base) base = outbase; else base++;
    fprintf(f, "CM Gmsh->NEC5 (triangle/quad mesh) converter output\n");
    fprintf(f, "CM Source MSH: %s\n", inpath ? inpath : "(unknown)");
    fprintf(f, "CM Scale factor applied: %.15g\n", scale);
    fprintf(f, "CM Vertex dedup rel_eps: %.3g (abs = rel_eps*bbox_diag = %.15g)\n", rel_eps, rel_eps*bbox_diag);
    fprintf(f, "CM Nodes: %zu   Elements: %zu   Triangles: %zu   Quads: %zu\n", nn, ne, ntri, nquad);
    fprintf(f, "CM Embedded Gmsh line wires converted to NEC GW cards: %zu\n", wires ? wires->n : 0);
    if (had_type16) fprintf(f, "CM NOTE: Input had quad8 (type 16). Corner nodes were used.\n");
    fprintf(f, "CE\n");
    fprintf(f, "CM ---- NEC5 NL surface is intentionally listed before imported GW wires. ----\n");
    fprintf(f, "NL %s.nl\n", base);
    if (wires && wires->n) {
        fprintf(f, "CM ---- Embedded Gmsh lines -> NEC wires. Edit radius/source as needed. ----\n");
        for (size_t wi=0; wi<wires->n; wi++) {
            const WireCard* w = &wires->data[wi];
            fprintf(f, "GW %d %d %.12g %.12g %.12g %.12g %.12g %.12g %.12g\n",
                    w->tag, w->nseg,
                    w->p1.x, w->p1.y, w->p1.z,
                    w->p2.x, w->p2.y, w->p2.z,
                    wire_radius);
            fprintf(f, "CM Wire %d: Gmsh line group/entity %d, node tags %d -> %d, suggested center source segment %d\n",
                    w->tag, w->group, w->start_node_tag, w->end_node_tag, (w->nseg+1)/2);
        }
    }
    fprintf(f, "GE 0\n");
    fprintf(f, "CM ---- Add your electrical commands below (examples) ----\n");
    fprintf(f, "CM FR 0 1 0 0 150 0\n");
    fprintf(f, "CM EX 0 <wire_tag> <segment> 0 1 0  (example voltage source on imported GW wire)\n");
    fprintf(f, "CM RP 0 37 73 1000 0 0 5 5\n");
    fprintf(f, "EN\n");
    fclose(f);
}

// ---------- Main ----------
static void usage(void) {
    printf("gmsh2nec5 - Gmsh (.msh) triangle/quad surface mesh -> NEC-5 NL + .nec stub\n");
    printf("Usage:\n");
    printf("  gmsh2nec5 <in.msh> <outbase> [options]\n\n");
    printf("Options:\n");
    printf("  -s <scale>        Scale factor applied to coordinates (default 1)\n");
    printf("  -eps <rel_eps>    Relative epsilon for node merge: eps_abs = rel_eps*bbox_diag (default 1e-9)\n");
    printf("  -no_orient        Skip consistent orientation pass\n");
    printf("  -no_checks        Skip degenerate removal + edge stats\n");
    printf("  -wire_radius <r>  Radius for imported Gmsh line elements -> GW wires (default 1e-4)\n");
    printf("  Junction rule: quads touching imported line/wire nodes, or coincident surface vertices, are split into triangles; other quads are preserved.\n");
    printf("  NEC stub rule: NL card is written before imported GW wires.\n");
    printf("  -stats            Print stats\n");
}

int gmsh2nec5_cli_main(int argc, char** argv) {
    if (argc < 3) { usage(); return 1; }
    const char* inpath = argv[1];
    const char* outbase = argv[2];

    double scale = 1.0;
    double rel_eps = 1e-9;
    int do_orient = 1;
    int do_checks = 1;
    int do_stats = 0;
    double wire_radius = 1e-4;

    for (int i=3;i<argc;i++) {
        if (strcmp(argv[i], "-s")==0 && i+1<argc) { scale = atof(argv[++i]); }
        else if (strcmp(argv[i], "-eps")==0 && i+1<argc) { rel_eps = atof(argv[++i]); }
        else if (strcmp(argv[i], "-no_orient")==0) { do_orient = 0; }
        else if (strcmp(argv[i], "-no_checks")==0) { do_checks = 0; }
        else if (strcmp(argv[i], "-wire_radius")==0 && i+1<argc) { wire_radius = atof(argv[++i]); }
        else if (strcmp(argv[i], "-stats")==0) { do_stats = 1; }
        else { fprintf(stderr, "Unknown option: %s\n", argv[i]); usage(); return 2; }
    }

    FILE* f = fopen(inpath, "rb");
    if (!f) die("cannot open input .msh");

    // sniff version
    char line[4096];
    int is_v2=0, is_v41=0;
    while (read_line(f, line, sizeof(line))) {
        if (strcmp(line, "$MeshFormat")==0) {
            if (!read_line(f, line, sizeof(line))) die("EOF in $MeshFormat");
            // "4.1 0 8" or "2.2 0 8"
            double ver = atof(line);
            if (ver >= 4.0) is_v41=1;
            else is_v2=1;
            break;
        }
    }
    if (!is_v2 && !is_v41) die("Could not detect MSH version (missing $MeshFormat?)");
    // rewind to parse whole file
    fseek(f, 0, SEEK_SET);

    TaggedNodeVec nodes = {0};
    QuadVec quads = {0};
    LineVec lines = {0};
    int had_type16 = 0;

    if (is_v41) parse_msh_v41(f, scale, &nodes, &quads, &lines, &had_type16);
    else parse_msh_v2(f, scale, &nodes, &quads, &lines, &had_type16);

    fclose(f);

    if (nodes.n == 0) die("no nodes parsed");
    if (quads.n == 0) die("no surface elements (tri type 2, quad type 3/16) found in Gmsh mesh.");

    // sort nodes by tag for lookup
    qsort(nodes.data, nodes.n, sizeof(TaggedNode), cmp_taggednode_tag);

    // Build imported GW wires from embedded line elements before surface remap.
    // The wire endpoints are written as coordinates, not as NL node references.
    WireVec wires = build_wires_from_lines(&lines, &nodes, wire_radius, do_stats);

    // NEC5 wire-to-surface junction rule: a wire must terminate at a vertex joining
    // triangular patches. Preserve ordinary quads, but split any quad that touches an
    // imported Gmsh line/wire node. Do this before node remapping, while element nodes
    // are still original Gmsh node tags.
    size_t junction_quads_split = split_quads_touching_line_nodes(&quads, &lines, &nodes, rel_eps, do_stats);
    (void)junction_quads_split;

    // Build used node list and remap
    Vec3* out_nodes = NULL;
    size_t out_nnodes = 0;
    double bbox_diag = 1.0;
    size_t raw_used_nodes = 0;

    build_used_nodes_and_remap(&nodes, &quads, rel_eps, do_checks, do_stats, &out_nodes, &out_nnodes, &bbox_diag, &raw_used_nodes);

    // Orientation + checks/stats
    size_t boundary=0, manifold2=0, nonman=0;
    if (do_orient) orient_quads_consistently(&quads);
    if (do_checks) edge_stats(&quads, &boundary, &manifold2, &nonman);

    // Write files
    write_nl(outbase, out_nodes, out_nnodes, &quads);
    size_t ntri=0, nquad=0;
    for (size_t i=0;i<quads.n;i++) { if (quads.data[i].d>0) nquad++; else ntri++; }
    write_nec_stub(inpath, outbase, scale, rel_eps, bbox_diag, out_nnodes, quads.n, ntri, nquad, had_type16, &wires, wire_radius);

    if (do_stats) {
        printf("==== gmsh2nec5 stats ====\n");
        printf("Parsed nodes (all): %zu\n", nodes.n);
        printf("Used nodes (pre-merge unique tags): %zu\n", raw_used_nodes);
        printf("Output nodes (post-merge): %zu\n", out_nnodes);
        printf("Surface elements: %zu  Triangles: %zu  Quads: %zu\n", quads.n, ntri, nquad);
        printf("Line elements: %zu  NEC GW wires: %zu  Wire radius: %.12g\n", lines.n, wires.n, wire_radius);
        printf("bbox_diag: %.15g\n", bbox_diag);
        printf("rel_eps: %.3g\n", rel_eps);
        printf("eps_abs: %.15g\n", rel_eps*bbox_diag);
        if (do_checks) {
            printf("Edges: boundary=%zu manifold(2)=%zu nonmanifold(>2)=%zu\n", boundary, manifold2, nonman);
        }
        if (had_type16) printf("NOTE: quad8 present; corner nodes used.\n");
        printf("=========================\n");
    }

    free(nodes.data);
    free(quads.data);
    free(lines.data);
    free(wires.data);
    free(out_nodes);
    return 0;
}
