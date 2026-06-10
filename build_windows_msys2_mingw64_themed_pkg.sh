#!/usr/bin/env bash
# Build a portable themed MSYS2/MINGW64 shared package for GEFANS.
# Public GitHub script: self-contained, no separate shared-package support script required.
# All build work is staged under ./build/build_windows_msys2_mingw64_themed_pkg/.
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

# Run from the MSYS2 MINGW64 shell:
#   ./build_windows_msys2_mingw64_themed_pkg.sh
#
# Useful options:
#   JOBS=8 ./build_windows_msys2_mingw64_themed_pkg.sh
#   PKGDIR=GEFANS_v3.78_msys2_mingw64_themed_win64_pkg ./build_windows_msys2_mingw64_themed_pkg.sh
#   INTERNAL_NEC2_LAPACK=no ./build_windows_msys2_mingw64_themed_pkg.sh

set -euo pipefail

if [[ "${MSYSTEM:-}" != "MINGW64" ]]; then
  echo "ERROR: please run this from the MSYS2 MINGW64 shell." >&2
  echo "Current MSYSTEM=${MSYSTEM:-unset}" >&2
  exit 1
fi

MINGW_PREFIX="${MINGW_PREFIX:-/mingw64}"
if [[ "$MINGW_PREFIX" != "/mingw64" ]]; then
  echo "ERROR: expected MINGW_PREFIX=/mingw64, got '$MINGW_PREFIX'." >&2
  exit 1
fi

MAKEFILE="${MAKEFILE:-Makefile.msys2}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 4)}"
VERSION_TAG="v3.78"
PKGDIR="${PKGDIR:-GEFANS_${VERSION_TAG}_msys2_mingw64_themed_win64_pkg}"
EXE="gefans.exe"
REPORT="package_dll_report.txt"
THEME_REPORT="package_mingw64_themed_report.txt"

need_tool() {
  command -v "$1" >/dev/null 2>&1 || { echo "ERROR: missing tool '$1'" >&2; exit 1; }
}

need_tool gcc
need_tool make
need_tool pkg-config
need_tool ldd
need_tool cp
need_tool find
need_tool tar

pkg-config --exists gtk+-2.0 gmodule-2.0 || {
  echo "ERROR: pkg-config cannot find gtk+-2.0/gmodule-2.0." >&2
  echo "Install the MSYS2 MINGW64 GTK2 packages first." >&2
  exit 1
}

if [[ "${INTERNAL_NEC2_LAPACK:-yes}" != "no" ]]; then
  if ! pkg-config --exists openblas; then
    echo "ERROR: pkg-config cannot find openblas." >&2
    echo "Install it from the MSYS2 MINGW64 shell with:" >&2
    echo "  pacman -S mingw-w64-x86_64-openblas" >&2
    echo "or build without the LAPACK/OpenBLAS internal NEC2 path:" >&2
    echo "  INTERNAL_NEC2_LAPACK=no ./build_windows_msys2_mingw64_themed_pkg.sh" >&2
    exit 1
  fi
fi

echo "[build] make -f $MAKEFILE clean"
make -f "$MAKEFILE" clean

echo "[build] make -f $MAKEFILE -j$JOBS INTERNAL_NEC2_LAPACK=${INTERNAL_NEC2_LAPACK:-yes}"
make -f "$MAKEFILE" -j"$JOBS" INTERNAL_NEC2_LAPACK="${INTERNAL_NEC2_LAPACK:-yes}"

rm -rf "$PKGDIR"
mkdir -p "$PKGDIR"
cp -f "$EXE" "$PKGDIR/"

: > "$PKGDIR/$REPORT"
{
  echo "GEFANS MSYS2/MINGW64 package DLL report"
  echo "Date: $(date)"
  echo "Version: $VERSION_TAG"
  echo "MSYSTEM=${MSYSTEM:-}"
  echo "MINGW_PREFIX=$MINGW_PREFIX"
  echo "gcc: $(gcc --version | head -1)"
  echo "gtk: $(pkg-config --modversion gtk+-2.0)"
  if pkg-config --exists openblas; then
    echo "openblas: $(pkg-config --modversion openblas 2>/dev/null || echo present)"
  else
    echo "openblas: not found by pkg-config"
  fi
  echo
  echo "Policy: portable dynamic MSYS2/MINGW64 folder."
  echo "Copy gefans.exe plus runtime DLLs from $MINGW_PREFIX/bin into the package root."
  echo "The themed package also bundles GTK2 runtime/theme data under gtk-runtime/mingw64."
  echo
  echo "Initial ldd gefans.exe:"
  ldd "$EXE" || true
  echo
} >> "$PKGDIR/$REPORT"

count=0
while IFS= read -r dll; do
  base="$(basename "$dll")"
  cp -f "$dll" "$PKGDIR/$base"
  echo "DLL_ALL $base <= $dll" >> "$PKGDIR/$REPORT"
  count=$((count+1))
done < <(find "$MINGW_PREFIX/bin" -maxdepth 1 -type f -iname '*.dll' | sort)

for helper in gspawn-win64-helper.exe gspawn-win64-helper-console.exe; do
  if [[ -f "$MINGW_PREFIX/bin/$helper" ]]; then
    cp -f "$MINGW_PREFIX/bin/$helper" "$PKGDIR/"
    echo "EXE_HELPER $helper <= $MINGW_PREFIX/bin/$helper" >> "$PKGDIR/$REPORT"
  fi
done

for doc in README.md version_history.txt CHANGES_GEFANS.txt COPYING; do
  [[ -f "$doc" ]] && cp -f "$doc" "$PKGDIR/"
done

cat > "$PKGDIR/run_gefans.bat" <<'BAT'
@echo off
set "ROOT=%~dp0"
set "PATH=%ROOT%;%PATH%"
start "" "%ROOT%gefans.exe" %*
BAT

cat > "$PKGDIR/run_gefans_console.bat" <<'BAT'
@echo off
set "ROOT=%~dp0"
set "PATH=%ROOT%;%PATH%"
"%ROOT%gefans.exe" %*
echo.
echo Exit code: %ERRORLEVEL%
pause
BAT

{
  echo
  echo "Packaged MINGW64 DLL count: $count"
  echo
  echo "Packaged DLL list:"
  find "$PKGDIR" -maxdepth 1 -iname '*.dll' -printf '%f\n' | sort
} >> "$PKGDIR/$REPORT"

RUNTIME="$PKGDIR/gtk-runtime/mingw64"
mkdir -p "$RUNTIME" "$PKGDIR/home"

copy_tree() {
  local src="$1"
  local dst="$2"
  if [[ -e "$src" ]]; then
    mkdir -p "$(dirname "$dst")"
    rm -rf "$dst"
    cp -a "$src" "$dst"
    echo "TREE $dst <= $src" >> "$PKGDIR/$THEME_REPORT"
  else
    echo "MISSING_TREE $src" >> "$PKGDIR/$THEME_REPORT"
  fi
}

: > "$PKGDIR/$THEME_REPORT"
{
  echo "GEFANS MSYS2/MINGW64 portable themed package report"
  echo "Date: $(date)"
  echo "Version: $VERSION_TAG"
  echo "MSYSTEM=${MSYSTEM:-}"
  echo "MINGW_PREFIX=$MINGW_PREFIX"
  echo
  echo "Policy: copy the normal MINGW64 shared package plus GTK2 runtime data under gtk-runtime/mingw64."
  echo "The launchers use only relative paths inside the package for GTK_DATA_PREFIX, GTK_EXE_PREFIX, GTK_PATH and HOME."
  echo "This allows the nicer GTK2 theme/decoration to work on another Windows PC without a C:\\msys64 installation."
  echo
} >> "$PKGDIR/$THEME_REPORT"

copy_tree "$MINGW_PREFIX/share/themes"          "$RUNTIME/share/themes"
copy_tree "$MINGW_PREFIX/share/gtk-2.0"        "$RUNTIME/share/gtk-2.0"
copy_tree "$MINGW_PREFIX/share/icons"          "$RUNTIME/share/icons"
copy_tree "$MINGW_PREFIX/etc/gtk-2.0"          "$RUNTIME/etc/gtk-2.0"
copy_tree "$MINGW_PREFIX/lib/gtk-2.0"          "$RUNTIME/lib/gtk-2.0"
copy_tree "$MINGW_PREFIX/lib/gdk-pixbuf-2.0"   "$RUNTIME/lib/gdk-pixbuf-2.0"
copy_tree "$MINGW_PREFIX/etc/fonts"            "$RUNTIME/etc/fonts"
copy_tree "$MINGW_PREFIX/share/fontconfig"     "$RUNTIME/share/fontconfig"
copy_tree "$MINGW_PREFIX/share/glib-2.0"       "$RUNTIME/share/glib-2.0"

if [[ -f "$HOME/.gtkrc-2.0" ]]; then
  cp -f "$HOME/.gtkrc-2.0" "$PKGDIR/home/.gtkrc-2.0"
  echo "GTKRC home/.gtkrc-2.0 <= $HOME/.gtkrc-2.0" >> "$PKGDIR/$THEME_REPORT"
else
  cat > "$PKGDIR/home/.gtkrc-2.0" <<'GTKRC'
# GEFANS portable GTK2 theme fallback.
gtk-theme-name = "MS-Windows"
gtk-font-name = "Segoe UI 9"
gtk-toolbar-style = GTK_TOOLBAR_ICONS
GTKRC
  echo "GTKRC home/.gtkrc-2.0 <= generated fallback" >> "$PKGDIR/$THEME_REPORT"
fi

cat > "$PKGDIR/run_gefans_mingw64_portable_theme.bat" <<'BAT'
@echo off
setlocal
set "HERE=%~dp0"
set "RUNTIME=%HERE%gtk-runtime\mingw64"
cd /d "%HERE%"
set "PATH=%HERE%;%RUNTIME%\bin;C:\Windows\System32;C:\Windows"
set "HOME=%HERE%home"
set "GTK_DATA_PREFIX=%RUNTIME%"
set "GTK_EXE_PREFIX=%RUNTIME%"
set "GTK_PATH=%RUNTIME%\lib\gtk-2.0"
set "XDG_DATA_DIRS=%RUNTIME%\share"
set "FONTCONFIG_PATH=%RUNTIME%\etc\fonts"
set "FONTCONFIG_FILE=%RUNTIME%\etc\fonts\fonts.conf"
set "GDK_PIXBUF_MODULEDIR=%RUNTIME%\lib\gdk-pixbuf-2.0\2.10.0\loaders"
set "GTK_IM_MODULE_PATH=%RUNTIME%\lib\gtk-2.0\2.10.0\immodules"
"%HERE%gefans.exe" %*
endlocal
BAT

cat > "$PKGDIR/run_gefans_mingw64_portable_theme_hidden.vbs" <<'VBS'
Set WshShell = CreateObject("WScript.Shell")
Set FSO = CreateObject("Scripting.FileSystemObject")
ScriptDir = FSO.GetParentFolderName(WScript.ScriptFullName)
WshShell.CurrentDirectory = ScriptDir
WshShell.Run Chr(34) & ScriptDir & "\run_gefans_mingw64_portable_theme.bat" & Chr(34), 0, False
Set FSO = Nothing
Set WshShell = Nothing
VBS

cat > "$PKGDIR/run_gefans_mingw64_portable_theme_console.bat" <<'BAT'
@echo off
setlocal
set "HERE=%~dp0"
set "RUNTIME=%HERE%gtk-runtime\mingw64"
cd /d "%HERE%"
set "PATH=%HERE%;%RUNTIME%\bin;C:\Windows\System32;C:\Windows"
set "HOME=%HERE%home"
set "GTK_DATA_PREFIX=%RUNTIME%"
set "GTK_EXE_PREFIX=%RUNTIME%"
set "GTK_PATH=%RUNTIME%\lib\gtk-2.0"
set "XDG_DATA_DIRS=%RUNTIME%\share"
set "FONTCONFIG_PATH=%RUNTIME%\etc\fonts"
set "FONTCONFIG_FILE=%RUNTIME%\etc\fonts\fonts.conf"
set "GDK_PIXBUF_MODULEDIR=%RUNTIME%\lib\gdk-pixbuf-2.0\2.10.0\loaders"
set "GTK_IM_MODULE_PATH=%RUNTIME%\lib\gtk-2.0\2.10.0\immodules"
"%HERE%gefans.exe" %*
echo.
echo Exit code: %ERRORLEVEL%
pause
endlocal
BAT

cat > "$PKGDIR/README_PORTABLE_THEMED_MINGW64.txt" <<EOF2
GEFANS $VERSION_TAG MSYS2/MINGW64 portable themed shared package

This package is intended to run on another Windows system without MSYS2
installed while preserving the nicer GTK2 decoration/theme seen from the MSYS2
MINGW64 shell.

Use:
  run_gefans_mingw64_portable_theme_hidden.vbs   recommended double-click launcher
  run_gefans_mingw64_portable_theme.bat          visible console launcher
  run_gefans_mingw64_portable_theme_console.bat  diagnostics launcher

The launchers use relative paths inside this folder, not C:\\msys64. Copy the
whole folder to the other Windows system.
EOF2

{
  echo
  echo "Themed package size summary:"
  du -sh "$PKGDIR" 2>/dev/null || true
  echo
  echo "Top-level package entries:"
  find "$PKGDIR" -maxdepth 2 -mindepth 1 -printf '%P\n' | sort | head -200
} >> "$PKGDIR/$THEME_REPORT"

rm -f "${PKGDIR}.tgz" "${PKGDIR}.zip"
tar -czf "${PKGDIR}.tgz" "$PKGDIR"
if command -v zip >/dev/null 2>&1; then
  (cd "$PKGDIR" && zip -qr "../${PKGDIR}.zip" .)
  echo "[done] ${PKGDIR}.zip"
fi

echo "[done] $PKGDIR"
echo "[done] ${PKGDIR}.tgz"
echo "[report] $PKGDIR/$THEME_REPORT"

