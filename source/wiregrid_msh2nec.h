#ifndef MSH2NEC_H
#define MSH2NEC_H

#include "wiregrid_stl2nec_core.h"

#ifdef __cplusplus
extern "C" {
#endif

int msh_to_nec2(
    const char *msh_file,
    const char *output_nec,
    double minfreq,
    double maxfreq,
    int nsteps,
    const char *units,
    double dist_tol,
    double msr,
    StringBuf *log_out);

#ifdef __cplusplus
}
#endif

#endif
