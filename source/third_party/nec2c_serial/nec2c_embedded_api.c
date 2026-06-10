#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include "shared.h"
#include "nec2c_embedded_api.h"

int nec2c_embedded_main_raw(int argc, char **argv);

static jmp_buf nec2c_embedded_jmp;
static int nec2c_embedded_active = 0;
static int nec2c_embedded_code = 0;

void nec2c_embedded_exit(int code)
{
    /* Do not fclose here.  nec2c stop() already closes its FILE* values before
       calling exit(), and the pointers are not nulled in the legacy code.
       Closing them again here can double-free the C library FILE object. */
    if (nec2c_embedded_active) {
        nec2c_embedded_code = code;
        longjmp(nec2c_embedded_jmp, 1);
    }
    exit(code);
}

static int gefans_nec2c_run_with_mode(const char *input_file, const char *output_file, int use_lapack)
{
    char *argvv[4];
    int rc;
    if (!input_file || !output_file) return 2;
    argvv[0] = (char *)"nec2c_internal";
    argvv[1] = (char *)input_file;
    argvv[2] = (char *)output_file;
    argvv[3] = NULL;
#ifdef HAVE_LAPACK
    nec2c_embedded_use_lapack = use_lapack ? 1 : 0;
#else
    (void)use_lapack;
#endif
    nec2c_embedded_active = 1;
    nec2c_embedded_code = 0;
    if (setjmp(nec2c_embedded_jmp) == 0) {
        rc = nec2c_embedded_main_raw(3, argvv);
    } else {
        rc = nec2c_embedded_code;
    }
    nec2c_embedded_active = 0;
    input_fp = NULL;
    output_fp = NULL;
    plot_fp = NULL;
#ifdef HAVE_LAPACK
    nec2c_embedded_use_lapack = 0;
#endif
    return rc;
}

int gefans_nec2c_run_serial(const char *input_file, const char *output_file)
{
    return gefans_nec2c_run_with_mode(input_file, output_file, 0);
}

int gefans_nec2c_run_lapack(const char *input_file, const char *output_file)
{
    return gefans_nec2c_run_with_mode(input_file, output_file, 1);
}

int gefans_nec2c_lapack_enabled(void)
{
#ifdef HAVE_LAPACK
    return 1;
#else
    return 0;
#endif
}
