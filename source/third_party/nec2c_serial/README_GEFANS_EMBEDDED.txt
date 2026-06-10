GEFANS embedded NEC2 source
===========================

This folder contains the patched nec2c source used by GEFANS for the internal
NEC2 solver path.

Runtime helper:

  gefans --gefans-nec2c-helper <input.nec> <output.out>

The GUI uses the helper automatically when NEC2 is selected and "Use internal
NEC2 solver" is enabled.

Build modes
-----------

Default build:
  - uses the original built-in NEC2C matrix factor/solve routines
  - does not require LAPACK/OpenBLAS

Optional LAPACK/OpenBLAS build:
  - compile with HAVE_LAPACK by building GEFANS with INTERNAL_NEC2_LAPACK=yes
  - nec2c matrix.c then calls ZGETRF/ZGETRS from LAPACK/OpenBLAS
  - Sequential in the GUI forces OpenBLAS/OMP/GOTO thread variables to 1
  - Multithread in the GUI leaves OpenBLAS threading enabled/default

Linux example:

  make INTERNAL_NEC2_LAPACK=yes OPENBLAS_LIBS="-lopenblasp -lgfortran -lm -lpthread"

Windows/MXE static example:

  ./build_windows_mxe_static.sh

The static Windows script enables INTERNAL_NEC2_LAPACK=yes by default. Set
INTERNAL_NEC2_LAPACK=no if you need a no-OpenBLAS build.

Linux OpenBLAS helper
---------------------
For a Linux build where the internal NEC2 Multithread radio should be enabled,
use the top-level helper:

  ./build_linux_openblas.sh

The plain top-level `make` intentionally remains serial-only by default so that
GEFANS can still build on systems without OpenBLAS/LAPACK development packages.

GEFANS v2.42/v2.43 policy
--------------------
When compiled with HAVE_LAPACK/OpenBLAS, the default --gefans-nec2c-helper still
uses the original NEC2C built-in factr/factrs code path.  The LAPACK/OpenBLAS
ZGETRF/ZGETRS path is enabled only by --gefans-nec2c-helper-lapack, which GEFANS
uses for Internal NEC2 Multithread non-parallel runs.  Frequency-parallel runs
use --gefans-nec2c-helper so that each split-frequency process stays on the
robust built-in NEC2C matrix solver.
