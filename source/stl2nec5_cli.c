/*
  stl2nec5.c - Binary STL to NEC5 NL (.nl) + wrapper (.nec) converter
  ---------------------------------------------------------------
  Features:
    - Reads binary STL (little-endian)
    - Scales coordinates (-s), default 1.0
    - Deduplicates vertices by quantizing onto a 3D grid of size eps_abs = rel_eps * bbox_diag
      (-eps), default rel_eps = 1e-9
    - Writes NEC5 NL node/element file (triangles) and a minimal .nec wrapper that includes NL.
    - Optional triangle orientation consistency pass (default ON). Disable with -no_orient.
    - Topology checks (default ON):
        * Edge manifold counts (how many triangles share each edge)
        * Degenerate triangle cull (repeated vertices or (near-)zero area)
      Disable checks with -no_checks.
    - Optional -stats summary report.

  Usage:
    stl2nec5.exe input.stl outbase [options]

  Options:
    -s <scale>        Scale factor (e.g. STL in mm -> meters: -s 0.001)
    -eps <rel_eps>    Relative eps for vertex merge: eps_abs = rel_eps * bbox_diag (default 1e-9)
    -no_orient        Disable orientation consistency pass
    -no_checks        Disable manifold/degenerate checks
    -stats            Print a compact summary at the end

  Notes:
    * NEC5 NL expects:
        N
        x y z   (N lines)
        M
        i j k   (M lines, 1-based node indices for triangles)
*/

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <errno.h>

#ifndef MAX
#define MAX(a,b) (( (a) > (b) ) ? (a) : (b))
#endif
#ifndef MIN
#define MIN(a,b) (( (a) < (b) ) ? (a) : (b))
#endif

typedef struct { double x,y,z; } Vec3;

typedef struct { uint32_t a,b,c; } Tri; /* 0-based node indices */

typedef struct {
    uint32_t stl_tris;
    uint32_t raw_vertices;        /* = stl_tris * 3 */
    uint32_t nodes;
    uint32_t tris_before_cull;
    uint32_t tris_after_cull;
    uint32_t degenerate_culled;

    uint32_t edges_boundary;      /* count=1 */
    uint32_t edges_manifold;      /* count=2 */
    uint32_t edges_nonmanifold;   /* count>2 */

    uint32_t orient_components;
    uint32_t orient_flipped;

    double bbox_diag;
    double rel_eps;
    double eps_abs;
    double scale;
} Stats;

/* ------------------------- Safe alloc ------------------------- */
static void* xmalloc(size_t n) {
    void* p = malloc(n);
    if (!p) { fprintf(stderr, "Out of memory (malloc %zu)\n", n); exit(1); }
    return p;
}
static void* xrealloc(void* p, size_t n) {
    void* q = realloc(p, n);
    if (!q) { fprintf(stderr, "Out of memory (realloc %zu)\n", n); exit(1); }
    return q;
}

/* ---------------------- Little-endian IO ---------------------- */
static int read_u32_le(FILE* f, uint32_t* out) {
    uint8_t b[4];
    if (fread(b,1,4,f)!=4) return 0;
    *out = (uint32_t)b[0] | ((uint32_t)b[1]<<8) | ((uint32_t)b[2]<<16) | ((uint32_t)b[3]<<24);
    return 1;
}
static int read_f32_le(FILE* f, float* out) {
    uint32_t u;
    if (!read_u32_le(f, &u)) return 0;
    union { uint32_t u; float f; } v;
    v.u = u;
    *out = v.f;
    return 1;
}
static int read_u16_le(FILE* f, uint16_t* out) {
    uint8_t b[2];
    if (fread(b,1,2,f)!=2) return 0;
    *out = (uint16_t)b[0] | ((uint16_t)b[1]<<8);
    return 1;
}

/* --------------------- Hash helpers (64b) ---------------------- */
static inline uint64_t rotl64(uint64_t x, int r) { return (x<<r) | (x>>(64-r)); }
static inline uint64_t mix64(uint64_t x) {
    /* splitmix64 */
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    x = x ^ (x >> 31);
    return x;
}
static inline uint64_t hash3_i64(int64_t a, int64_t b, int64_t c) {
    uint64_t ha = mix64((uint64_t)a);
    uint64_t hb = mix64((uint64_t)b);
    uint64_t hc = mix64((uint64_t)c);
    uint64_t h = ha;
    h ^= rotl64(hb, 21);
    h ^= rotl64(hc, 42);
    return mix64(h);
}
static inline uint64_t hash_u64(uint64_t x) { return mix64(x); }

/* ---------------- Vertex map: quantized coords -> node id ---------------- */
typedef struct {
    int used;
    int64_t qx, qy, qz;
    uint32_t id;
} VSlot;

typedef struct {
    VSlot* slots;
    size_t cap;
    size_t size;
} VMap;

static size_t next_pow2(size_t x) {
    size_t p = 1;
    while (p < x) p <<= 1;
    return p;
}

static void vmap_init(VMap* m, size_t initial_cap) {
    m->cap = next_pow2(MAX((size_t)16, initial_cap));
    m->size = 0;
    m->slots = (VSlot*)xmalloc(m->cap * sizeof(VSlot));
    memset(m->slots, 0, m->cap * sizeof(VSlot));
}

static void vmap_free(VMap* m) {
    free(m->slots);
    m->slots = NULL;
    m->cap = m->size = 0;
}

static void vmap_rehash(VMap* m, size_t newcap) {
    VSlot* old = m->slots;
    size_t oldcap = m->cap;

    m->cap = next_pow2(newcap);
    m->slots = (VSlot*)xmalloc(m->cap * sizeof(VSlot));
    memset(m->slots, 0, m->cap * sizeof(VSlot));
    m->size = 0;

    for (size_t i=0; i<oldcap; i++) {
        if (!old[i].used) continue;
        uint64_t h = hash3_i64(old[i].qx, old[i].qy, old[i].qz);
        size_t mask = m->cap - 1;
        size_t pos = (size_t)h & mask;
        for (;;) {
            if (!m->slots[pos].used) {
                m->slots[pos] = old[i];
                m->size++;
                break;
            }
            pos = (pos + 1) & mask;
        }
    }
    free(old);
}

static uint32_t vmap_get_or_add(VMap* m, int64_t qx, int64_t qy, int64_t qz, uint32_t new_id) {
    if ((m->size + 1) * 10 >= m->cap * 7) {
        vmap_rehash(m, m->cap * 2);
    }
    uint64_t h = hash3_i64(qx,qy,qz);
    size_t mask = m->cap - 1;
    size_t pos = (size_t)h & mask;
    for (;;) {
        if (!m->slots[pos].used) {
            m->slots[pos].used = 1;
            m->slots[pos].qx = qx;
            m->slots[pos].qy = qy;
            m->slots[pos].qz = qz;
            m->slots[pos].id = new_id;
            m->size++;
            return new_id;
        }
        if (m->slots[pos].qx==qx && m->slots[pos].qy==qy && m->slots[pos].qz==qz) {
            return m->slots[pos].id;
        }
        pos = (pos + 1) & mask;
    }
}

/* ------------------------- Edge count map ------------------------- */
typedef struct {
    int used;
    uint64_t key; /* (min<<32)|max */
    uint32_t count;
} ESlot;

typedef struct {
    ESlot* slots;
    size_t cap;
    size_t size;
} EMap;

static void emap_init(EMap* m, size_t initial_cap) {
    m->cap = next_pow2(MAX((size_t)16, initial_cap));
    m->size = 0;
    m->slots = (ESlot*)xmalloc(m->cap * sizeof(ESlot));
    memset(m->slots, 0, m->cap * sizeof(ESlot));
}
static void emap_free(EMap* m) {
    free(m->slots);
    m->slots = NULL;
    m->cap = m->size = 0;
}
static void emap_rehash(EMap* m, size_t newcap) {
    ESlot* old = m->slots;
    size_t oldcap = m->cap;

    m->cap = next_pow2(newcap);
    m->slots = (ESlot*)xmalloc(m->cap * sizeof(ESlot));
    memset(m->slots, 0, m->cap * sizeof(ESlot));
    m->size = 0;

    for (size_t i=0;i<oldcap;i++) {
        if (!old[i].used) continue;
        uint64_t h = hash_u64(old[i].key);
        size_t mask = m->cap - 1;
        size_t pos = (size_t)h & mask;
        for (;;) {
            if (!m->slots[pos].used) {
                m->slots[pos] = old[i];
                m->size++;
                break;
            }
            pos = (pos + 1) & mask;
        }
    }
    free(old);
}
static void emap_inc(EMap* m, uint32_t u, uint32_t v) {
    if (u==v) return;
    uint32_t a = MIN(u,v), b = MAX(u,v);
    uint64_t key = ((uint64_t)a << 32) | (uint64_t)b;

    if ((m->size + 1) * 10 >= m->cap * 7) emap_rehash(m, m->cap * 2);

    uint64_t h = hash_u64(key);
    size_t mask = m->cap - 1;
    size_t pos = (size_t)h & mask;
    for (;;) {
        if (!m->slots[pos].used) {
            m->slots[pos].used = 1;
            m->slots[pos].key = key;
            m->slots[pos].count = 1;
            m->size++;
            return;
        }
        if (m->slots[pos].key == key) {
            m->slots[pos].count++;
            return;
        }
        pos = (pos + 1) & mask;
    }
}

/* --------------------- Orientation adjacency --------------------- */
typedef struct {
    uint64_t key;      /* undirected edge key */
    uint32_t tri;      /* triangle index */
    uint8_t dir;       /* 0 if stored as (min->max), 1 if (max->min) relative to triangle directed edge */
} EdgeOcc;

typedef struct {
    int used;
    uint64_t key;
    uint32_t idx;      /* start index in occ array */
    uint32_t len;      /* number of occurrences */
} EdgeSlot;

typedef struct {
    EdgeSlot* slots;
    size_t cap;
    size_t size;
} EdgeIndex;

static void edgeindex_init(EdgeIndex* m, size_t initial_cap) {
    m->cap = next_pow2(MAX((size_t)16, initial_cap));
    m->size = 0;
    m->slots = (EdgeSlot*)xmalloc(m->cap * sizeof(EdgeSlot));
    memset(m->slots, 0, m->cap * sizeof(EdgeSlot));
}
static void edgeindex_free(EdgeIndex* m) {
    free(m->slots);
    m->slots = NULL;
    m->cap = m->size = 0;
}
static void edgeindex_rehash(EdgeIndex* m, size_t newcap) {
    EdgeSlot* old = m->slots;
    size_t oldcap = m->cap;

    m->cap = next_pow2(newcap);
    m->slots = (EdgeSlot*)xmalloc(m->cap * sizeof(EdgeSlot));
    memset(m->slots, 0, m->cap * sizeof(EdgeSlot));
    m->size = 0;

    for (size_t i=0;i<oldcap;i++) {
        if (!old[i].used) continue;
        uint64_t h = hash_u64(old[i].key);
        size_t mask = m->cap - 1;
        size_t pos = (size_t)h & mask;
        for (;;) {
            if (!m->slots[pos].used) {
                m->slots[pos] = old[i];
                m->size++;
                break;
            }
            pos = (pos + 1) & mask;
        }
    }
    free(old);
}
static EdgeSlot* edgeindex_getslot(EdgeIndex* m, uint64_t key) {
    if ((m->size + 1) * 10 >= m->cap * 7) edgeindex_rehash(m, m->cap * 2);
    uint64_t h = hash_u64(key);
    size_t mask = m->cap - 1;
    size_t pos = (size_t)h & mask;
    for (;;) {
        if (!m->slots[pos].used) {
            m->slots[pos].used = 1;
            m->slots[pos].key = key;
            m->slots[pos].idx = 0;
            m->slots[pos].len = 0;
            m->size++;
            return &m->slots[pos];
        }
        if (m->slots[pos].key == key) return &m->slots[pos];
        pos = (pos + 1) & mask;
    }
}

/* ------------------------- Geometry helpers ------------------------- */
static inline Vec3 vsub(Vec3 a, Vec3 b) { Vec3 r={a.x-b.x,a.y-b.y,a.z-b.z}; return r; }
static inline Vec3 vcross(Vec3 a, Vec3 b) {
    Vec3 r = {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
    return r;
}
static inline double vdot(Vec3 a, Vec3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }

/* ------------------------ Write outputs ------------------------ */
static int write_nl(const char* nl_path, const Vec3* nodes, uint32_t n_nodes, const Tri* tris, uint32_t n_tris) {
    FILE* f = fopen(nl_path, "wb");
    if (!f) { fprintf(stderr, "Failed to open %s for write: %s\n", nl_path, strerror(errno)); return 0; }

    fprintf(f, "%u\n", n_nodes);
    for (uint32_t i=0;i<n_nodes;i++) {
        fprintf(f, "%.15g %.15g %.15g\n", nodes[i].x, nodes[i].y, nodes[i].z);
    }
    fprintf(f, "%u\n", n_tris);
    for (uint32_t t=0;t<n_tris;t++) {
        fprintf(f, "%u %u %u\n", tris[t].a + 1, tris[t].b + 1, tris[t].c + 1);
    }
    fclose(f);
    return 1;
}

static int write_nec_wrapper(const char* nec_path, const char* nl_filename_only) {
    FILE* f = fopen(nec_path, "w");
    if (!f) { fprintf(stderr, "Failed to open %s for write: %s\n", nec_path, strerror(errno)); return 0; }

    fprintf(f, "CE\n");
    fprintf(f, "CM Generated by stl2nec5 (NL triangle mesh)\n");
    fprintf(f, "NL %s\n", nl_filename_only);
    fprintf(f, "GE 0\n");
    fprintf(f, "EN\n");

    fclose(f);
    return 1;
}

/* ------------------- Degenerate + manifold checks ------------------- */
static uint32_t cull_degenerate(const Vec3* nodes, Tri* tris, uint32_t n_tris, double diag, uint32_t* culled_out) {
    double diag2 = diag*diag;
    double cross2_thr = (diag2*1e-12);
    cross2_thr = cross2_thr * cross2_thr;

    uint32_t out = 0;
    uint32_t culled = 0;

    for (uint32_t t=0;t<n_tris;t++) {
        uint32_t a = tris[t].a, b = tris[t].b, c = tris[t].c;
        if (a==b || b==c || a==c) { culled++; continue; }

        Vec3 A = nodes[a], B = nodes[b], C = nodes[c];
        Vec3 ab = vsub(B,A);
        Vec3 ac = vsub(C,A);
        Vec3 cr = vcross(ab,ac);
        double cr2 = vdot(cr,cr);

        if (!(cr2 > 0.0) || cr2 < cross2_thr) { culled++; continue; }

        tris[out++] = tris[t];
    }

    if (culled) fprintf(stderr, "[check] Culled %u degenerate/near-zero-area triangles.\n", culled);
    if (culled_out) *culled_out = culled;
    return out;
}

static void manifold_check(const Tri* tris, uint32_t n_tris, Stats* st) {
    EMap em; emap_init(&em, (size_t)n_tris * 3);

    for (uint32_t t=0;t<n_tris;t++) {
        uint32_t a=tris[t].a, b=tris[t].b, c=tris[t].c;
        emap_inc(&em,a,b);
        emap_inc(&em,b,c);
        emap_inc(&em,c,a);
    }

    uint32_t cnt1=0, cnt2=0, cntgt2=0;
    for (size_t i=0;i<em.cap;i++) {
        if (!em.slots[i].used) continue;
        uint32_t c = em.slots[i].count;
        if (c==1) cnt1++;
        else if (c==2) cnt2++;
        else cntgt2++;
    }

    if (st) {
        st->edges_boundary = cnt1;
        st->edges_manifold = cnt2;
        st->edges_nonmanifold = cntgt2;
    }

    if (cnt1==0 && cntgt2==0) {
        fprintf(stderr, "[check] Edge manifold: OK (all edges shared by exactly 2 triangles) [closed surface]\n");
    } else {
        fprintf(stderr, "[check] Edge manifold: edges count=1 (boundary) = %u, count=2 = %u, count>2 (non-manifold) = %u\n",
                cnt1, cnt2, cntgt2);
        if (cntgt2) fprintf(stderr, "        WARNING: non-manifold edges may cause unstable MoM solutions.\n");
        if (cnt1)   fprintf(stderr, "        NOTE: boundary edges mean open surface; that's fine for sheets, but be sure it's intended.\n");
    }

    emap_free(&em);
}

/* ---------------- Orientation consistency pass ----------------
   Goal: for each shared edge, adjacent triangles should traverse it in opposite directions.
*/
static void orient_triangles_consistently(Tri* tris, uint32_t n_tris, Stats* st) {
    if (n_tris == 0) { if (st) { st->orient_components=0; st->orient_flipped=0; } return; }

    EdgeOcc* occ = (EdgeOcc*)xmalloc((size_t)n_tris * 3 * sizeof(EdgeOcc));
    uint32_t occ_n = 0;

    for (uint32_t t=0;t<n_tris;t++) {
        uint32_t v[3] = { tris[t].a, tris[t].b, tris[t].c };
        for (uint8_t e=0;e<3;e++) {
            uint32_t u = v[e];
            uint32_t w = v[(uint8_t)((e+1)%3)];
            uint32_t a = MIN(u,w), b = MAX(u,w);
            uint64_t key = ((uint64_t)a<<32) | (uint64_t)b;
            uint8_t dir = (u==a && w==b) ? 0 : 1;
            occ[occ_n].key = key;
            occ[occ_n].tri = t;
            occ[occ_n].dir = dir;
            occ_n++;
        }
    }

    EdgeIndex idx; edgeindex_init(&idx, (size_t)n_tris * 3);

    for (uint32_t i=0;i<occ_n;i++) {
        EdgeSlot* s = edgeindex_getslot(&idx, occ[i].key);
        s->len++;
    }

    uint32_t total = 0;
    for (size_t i=0;i<idx.cap;i++) {
        if (!idx.slots[i].used) continue;
        idx.slots[i].idx = total;
        total += idx.slots[i].len;
        idx.slots[i].len = 0;
    }

    EdgeOcc* occ2 = (EdgeOcc*)xmalloc((size_t)total * sizeof(EdgeOcc));
    for (uint32_t i=0;i<occ_n;i++) {
        EdgeSlot* s = edgeindex_getslot(&idx, occ[i].key);
        uint32_t pos = s->idx + s->len;
        occ2[pos] = occ[i];
        s->len++;
    }
    free(occ);
    occ = occ2;
    occ_n = total;

    uint8_t* visited = (uint8_t*)xmalloc((size_t)n_tris);
    memset(visited, 0, (size_t)n_tris);

    uint32_t* queue = (uint32_t*)xmalloc((size_t)n_tris * sizeof(uint32_t));
    uint32_t flipped_cnt = 0;
    uint32_t components = 0;

    for (uint32_t start=0; start<n_tris; start++) {
        if (visited[start]) continue;
        components++;

        uint32_t qh=0, qt=0;
        queue[qt++] = start;
        visited[start] = 1;

        while (qh < qt) {
            uint32_t t = queue[qh++];

            uint32_t v[3] = { tris[t].a, tris[t].b, tris[t].c };
            for (uint8_t e=0;e<3;e++) {
                uint32_t u = v[e];
                uint32_t w = v[(uint8_t)((e+1)%3)];
                uint32_t a = MIN(u,w), b = MAX(u,w);
                uint64_t key = ((uint64_t)a<<32) | (uint64_t)b;

                EdgeSlot* s = edgeindex_getslot(&idx, key);
                uint32_t base = s->idx;
                uint32_t len  = s->len;

                if (len != 2) continue; /* boundary or non-manifold: skip */

                EdgeOcc o0 = occ[base];
                EdgeOcc o1 = occ[base+1];

                EdgeOcc self = (o0.tri == t) ? o0 : o1;
                EdgeOcc oth  = (o0.tri == t) ? o1 : o0;
                uint32_t nb = oth.tri;
                if (nb == t) continue;

                int need_flip = (self.dir == oth.dir);

                if (!visited[nb]) {
                    if (need_flip) {
                        uint32_t tmp = tris[nb].b;
                        tris[nb].b = tris[nb].c;
                        tris[nb].c = tmp;
                        flipped_cnt++;
                    }
                    visited[nb] = 1;
                    queue[qt++] = nb;
                }
            }
        }
    }

    if (st) { st->orient_components = components; st->orient_flipped = flipped_cnt; }
    fprintf(stderr, "[orient] Components=%u, flipped triangles=%u (constraints only on edges shared by exactly 2 triangles)\n",
            components, flipped_cnt);

    free(queue);
    free(visited);
    free(occ);
    edgeindex_free(&idx);
}

/* ------------------------------ Main ------------------------------ */
static void print_usage(const char* exe) {
    fprintf(stderr,
        "Usage:\n"
        "  %s input.stl outbase [options]\n"
        "\n"
        "Options:\n"
        "  -s <scale>        Scale factor (default 1.0)\n"
        "  -eps <rel_eps>    Relative merge eps: eps_abs = rel_eps * bbox_diag (default 1e-9)\n"
        "  -no_orient        Disable triangle orientation pass (default ON)\n"
        "  -no_checks        Disable topology/degenerate checks (default ON)\n"
        "  -stats            Print summary stats at end\n",
        exe
    );
}

static void print_stats(const Stats* st) {
    if (!st) return;
    fprintf(stderr, "\n===== stl2nec5 stats =====\n");
    fprintf(stderr, "STL triangles           : %u\n", st->stl_tris);
    fprintf(stderr, "Raw vertices            : %u\n", st->raw_vertices);
    fprintf(stderr, "Unique nodes            : %u\n", st->nodes);
    fprintf(stderr, "Merged vertices         : %u\n", (st->raw_vertices > st->nodes) ? (st->raw_vertices - st->nodes) : 0);
    fprintf(stderr, "Triangles (pre-cull)    : %u\n", st->tris_before_cull);
    fprintf(stderr, "Triangles (post-cull)   : %u\n", st->tris_after_cull);
    fprintf(stderr, "Degenerate culled       : %u\n", st->degenerate_culled);
    fprintf(stderr, "Edge counts (undirected): boundary=%u  manifold(2)=%u  non-manifold(>2)=%u\n",
            st->edges_boundary, st->edges_manifold, st->edges_nonmanifold);
    fprintf(stderr, "Orientation             : components=%u  flipped=%u  (disabled if you used -no_orient)\n",
            st->orient_components, st->orient_flipped);
    fprintf(stderr, "Scale                   : %.15g\n", st->scale);
    fprintf(stderr, "BBox diag               : %.15g\n", st->bbox_diag);
    fprintf(stderr, "rel_eps                 : %.15g\n", st->rel_eps);
    fprintf(stderr, "eps_abs                 : %.15g\n", st->eps_abs);
    fprintf(stderr, "=========================\n\n");
}

int stl2nec5_cli_main(int argc, char** argv) {
    if (argc < 3) {
        print_usage(argv[0]);
        return 2;
    }

    const char* in_stl = argv[1];
    const char* outbase = argv[2];

    double scale = 1.0;
    double rel_eps = 1e-9;
    int do_orient = 1;
    int do_checks = 1;
    int do_stats = 0;

    for (int i=3;i<argc;i++) {
        if (!strcmp(argv[i], "-s") && i+1<argc) {
            scale = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-eps") && i+1<argc) {
            rel_eps = atof(argv[++i]);
        } else if (!strcmp(argv[i], "-no_orient")) {
            do_orient = 0;
        } else if (!strcmp(argv[i], "-no_checks")) {
            do_checks = 0;
        } else if (!strcmp(argv[i], "-stats")) {
            do_stats = 1;
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            print_usage(argv[0]);
            return 0;
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 2;
        }
    }

    if (!(scale > 0.0)) { fprintf(stderr, "Error: scale must be > 0\n"); return 2; }
    if (!(rel_eps > 0.0)) { fprintf(stderr, "Error: rel_eps must be > 0\n"); return 2; }

    Stats st;
    memset(&st, 0, sizeof(st));
    st.scale = scale;
    st.rel_eps = rel_eps;

    FILE* f = fopen(in_stl, "rb");
    if (!f) {
        fprintf(stderr, "Failed to open %s: %s\n", in_stl, strerror(errno));
        return 1;
    }

    uint8_t header[80];
    if (fread(header,1,80,f) != 80) {
        fprintf(stderr, "Failed reading STL header\n");
        fclose(f);
        return 1;
    }

    uint32_t n_faces = 0;
    if (!read_u32_le(f, &n_faces)) {
        fprintf(stderr, "Failed reading STL triangle count\n");
        fclose(f);
        return 1;
    }

    st.stl_tris = n_faces;
    st.raw_vertices = n_faces * 3;

    fprintf(stderr, "[info] STL triangles: %u\n", n_faces);

    Vec3* raw_v = (Vec3*)xmalloc((size_t)n_faces * 3 * sizeof(Vec3));
    uint32_t raw_n = 0;

    Vec3 bbmin = {+INFINITY,+INFINITY,+INFINITY};
    Vec3 bbmax = {-INFINITY,-INFINITY,-INFINITY};

    for (uint32_t t=0;t<n_faces;t++) {
        float nx,ny,nz;
        float x1,y1,z1, x2,y2,z2, x3,y3,z3;
        uint16_t attr;

        if (!read_f32_le(f,&nx) || !read_f32_le(f,&ny) || !read_f32_le(f,&nz)) { fprintf(stderr, "EOF reading normal\n"); break; }
        if (!read_f32_le(f,&x1) || !read_f32_le(f,&y1) || !read_f32_le(f,&z1)) { fprintf(stderr, "EOF reading v1\n"); break; }
        if (!read_f32_le(f,&x2) || !read_f32_le(f,&y2) || !read_f32_le(f,&z2)) { fprintf(stderr, "EOF reading v2\n"); break; }
        if (!read_f32_le(f,&x3) || !read_f32_le(f,&y3) || !read_f32_le(f,&z3)) { fprintf(stderr, "EOF reading v3\n"); break; }
        if (!read_u16_le(f,&attr)) { fprintf(stderr, "EOF reading attr\n"); break; }

        Vec3 v1 = { (double)x1 * scale, (double)y1 * scale, (double)z1 * scale };
        Vec3 v2 = { (double)x2 * scale, (double)y2 * scale, (double)z2 * scale };
        Vec3 v3 = { (double)x3 * scale, (double)y3 * scale, (double)z3 * scale };

        raw_v[raw_n++] = v1;
        raw_v[raw_n++] = v2;
        raw_v[raw_n++] = v3;

        bbmin.x = MIN(bbmin.x, MIN(v1.x, MIN(v2.x, v3.x)));
        bbmin.y = MIN(bbmin.y, MIN(v1.y, MIN(v2.y, v3.y)));
        bbmin.z = MIN(bbmin.z, MIN(v1.z, MIN(v2.z, v3.z)));

        bbmax.x = MAX(bbmax.x, MAX(v1.x, MAX(v2.x, v3.x)));
        bbmax.y = MAX(bbmax.y, MAX(v1.y, MAX(v2.y, v3.y)));
        bbmax.z = MAX(bbmax.z, MAX(v1.z, MAX(v2.z, v3.z)));
    }

    fclose(f);

    if (raw_n != (uint32_t)n_faces * 3) {
        fprintf(stderr, "Warning: Read %u vertices (%u triangles) from STL (expected %u triangles)\n",
                raw_n, raw_n/3, n_faces);
        n_faces = raw_n/3;
        st.stl_tris = n_faces;
        st.raw_vertices = n_faces * 3;
    }

    double dx = bbmax.x - bbmin.x;
    double dy = bbmax.y - bbmin.y;
    double dz = bbmax.z - bbmin.z;
    double diag = sqrt(dx*dx + dy*dy + dz*dz);
    if (!(diag > 0.0)) diag = 1.0;

    double eps_abs = rel_eps * diag;
    if (!(eps_abs > 0.0)) eps_abs = 1e-12;

    st.bbox_diag = diag;
    st.eps_abs = eps_abs;

    fprintf(stderr, "[info] bbox diag=%.15g, rel_eps=%.3g => eps_abs=%.15g\n", diag, rel_eps, eps_abs);

    /* Dedup vertices */
    VMap vm; vmap_init(&vm, (size_t)n_faces * 2);
    Vec3* nodes = NULL;
    uint32_t n_nodes = 0;
    uint32_t nodes_cap = 0;

    Tri* tris = (Tri*)xmalloc((size_t)n_faces * sizeof(Tri));
    uint32_t n_tris = 0;

    for (uint32_t t=0; t<n_faces; t++) {
        uint32_t ids[3];
        for (int k=0;k<3;k++) {
            Vec3 v = raw_v[t*3 + (uint32_t)k];

            int64_t qx = (int64_t)llround(v.x / eps_abs);
            int64_t qy = (int64_t)llround(v.y / eps_abs);
            int64_t qz = (int64_t)llround(v.z / eps_abs);

            uint32_t id = vmap_get_or_add(&vm, qx,qy,qz, n_nodes);
            if (id == n_nodes) {
                if (n_nodes == nodes_cap) {
                    nodes_cap = (nodes_cap==0) ? 1024u : nodes_cap*2u;
                    nodes = (Vec3*)xrealloc(nodes, (size_t)nodes_cap * sizeof(Vec3));
                }
                nodes[n_nodes++] = v;
            }
            ids[k] = id;
        }

        tris[n_tris].a = ids[0];
        tris[n_tris].b = ids[1];
        tris[n_tris].c = ids[2];
        n_tris++;
    }

    free(raw_v);
    vmap_free(&vm);

    st.nodes = n_nodes;
    st.tris_before_cull = n_tris;

    fprintf(stderr, "[info] Nodes after merge: %u\n", n_nodes);

    if (do_checks) {
        uint32_t culled = 0;
        n_tris = cull_degenerate(nodes, tris, n_tris, diag, &culled);
        st.degenerate_culled = culled;
        st.tris_after_cull = n_tris;
        manifold_check(tris, n_tris, &st);
    } else {
        st.tris_after_cull = n_tris;
        fprintf(stderr, "[check] Disabled\n");
    }

    if (do_orient) {
        orient_triangles_consistently(tris, n_tris, &st);
    } else {
        fprintf(stderr, "[orient] Disabled\n");
        st.orient_components = 0;
        st.orient_flipped = 0;
    }

    char nl_path[1024];
    char nec_path[1024];
    snprintf(nl_path, sizeof(nl_path), "%s.nl", outbase);
    snprintf(nec_path, sizeof(nec_path), "%s.nec", outbase);

    const char* nl_name = nl_path;
    const char* p = strrchr(nl_path, '\\');
    if (!p) p = strrchr(nl_path, '/');
    if (p) nl_name = p+1;

    if (!write_nl(nl_path, nodes, n_nodes, tris, n_tris)) {
        free(nodes); free(tris);
        return 1;
    }
    if (!write_nec_wrapper(nec_path, nl_name)) {
        free(nodes); free(tris);
        return 1;
    }

    fprintf(stderr, "[ok] Wrote: %s (%u nodes, %u triangles)\n", nl_path, n_nodes, n_tris);
    fprintf(stderr, "[ok] Wrote: %s\n", nec_path);

    if (do_stats) print_stats(&st);

    free(nodes);
    free(tris);
    return 0;
}
