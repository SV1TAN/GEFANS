#ifndef STL2NEC_CORE_H
#define STL2NEC_CORE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { double x,y,z; } Vec3;
typedef struct { Vec3 a,b; } Segment;
typedef struct { char *data; size_t len; } StringBuf;
int stl_to_nec2(const char *input_stl, const char *output_nec,
                double minfreq, double maxfreq, int nsteps,
                const char *units, double dist_tol, double msr,
                StringBuf *log_out);
void stringbuf_free(StringBuf *sb);
#ifdef __cplusplus
}
#endif
#endif
