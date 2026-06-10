#!/usr/bin/env bash
# Stage all build work under ./build so the repository source tree stays clean.
set -e
if [[ -z "${GEFANS_BUILD_STAGED:-}" ]]; then
  ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
  SCRIPT_NAME="$(basename "${BASH_SOURCE[0]}")"
  WORK_DIR="$ROOT_DIR/build/${SCRIPT_NAME%.sh}"
  rm -rf "$WORK_DIR"
  mkdir -p "$WORK_DIR"
  cp -a "$ROOT_DIR/source/." "$WORK_DIR/"
  for f in COPYING README.md version_history.txt CHANGES_GEFANS.txt; do
    [[ -e "$ROOT_DIR/$f" ]] && cp -a "$ROOT_DIR/$f" "$WORK_DIR/"
  done
  cd "$WORK_DIR"
  export GEFANS_BUILD_STAGED=1
  export GEFANS_BUILD_ROOT="$ROOT_DIR"
  exec "$ROOT_DIR/$SCRIPT_NAME" "$@"
fi
set -euo pipefail

# Build GEFANS on Linux with the embedded NEC2 LAPACK path linked against the
# OpenMP OpenBLAS variant.  On Rocky/RHEL 8 this is normally provided by the
# openblas-openmp package, with headers/pkg-config from openblas-devel.
#
# Optional overrides:
#   MAKE_JOBS=16 ./${SCRIPT_NAME:-build_linux.sh}
#   OPENBLAS_LIBS="-L/usr/lib64/openblas-openmp -lopenblas -lgfortran -lm -lgomp -lpthread" ./${SCRIPT_NAME:-build_linux.sh}

MAKE_JOBS=${MAKE_JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}

if [[ -n "${OPENBLAS_LIBS:-}" ]]; then
  : # caller supplied an explicit link line
elif pkg-config --exists openblas-openmp 2>/dev/null; then
  OPENBLAS_LIBS="$(pkg-config --libs openblas-openmp) -fopenmp"
elif pkg-config --exists openblas_openmp 2>/dev/null; then
  OPENBLAS_LIBS="$(pkg-config --libs openblas_openmp) -fopenmp"
elif [[ -d /usr/lib64/openblas-openmp ]]; then
  OPENBLAS_LIBS="-L/usr/lib64/openblas-openmp -lopenblas -lgfortran -lm -lgomp -lpthread"
elif ldconfig -p 2>/dev/null | grep -qi 'libopenblaso'; then
  OPENBLAS_LIBS="-lopenblaso -lgfortran -lm -lgomp -lpthread"
elif ldconfig -p 2>/dev/null | grep -qi 'libopenblas_openmp'; then
  OPENBLAS_LIBS="-lopenblas_openmp -lgfortran -lm -lgomp -lpthread"
else
  echo "ERROR: Could not find OpenMP OpenBLAS." >&2
  echo "Rocky/RHEL 8 example:" >&2
  echo "  sudo dnf config-manager --set-enabled powertools   # or crb/devel on your repo setup" >&2
  echo "  sudo dnf install gtk2-devel libpng-devel gcc make pkgconf-pkg-config openblas-devel openblas-openmp gcc-gfortran libgomp" >&2
  echo "Or pass OPENBLAS_LIBS manually." >&2
  exit 1
fi

cat <<MSG
Building GEFANS with embedded NEC2 LAPACK/OpenBLAS support
OpenBLAS variant: OpenMP
OPENBLAS_LIBS=$OPENBLAS_LIBS
MSG

make clean
make -j"$MAKE_JOBS" INTERNAL_NEC2_LAPACK=yes OPENBLAS_LIBS="$OPENBLAS_LIBS"

cat <<MSG

Done.
To test the helper path:
  ./gefans --gefans-nec2c-helper input.nec output.out

Runtime thread control examples:
  export OMP_NUM_THREADS=4
  export OPENBLAS_NUM_THREADS=4
  export GOTO_NUM_THREADS=4
MSG
