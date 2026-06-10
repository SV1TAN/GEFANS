# comment this out if you don't have libpng installed
PNG	= yes



CC	= gcc
CFLAGS	= -O2 -g -Wall `pkg-config gtk+-2.0 --cflags`

LD	= $(CC)
LDFLAGS	= `pkg-config gtk+-2.0 --libs` -lm

# Optional embedded NEC2 LAPACK/OpenBLAS path.
#   make INTERNAL_NEC2_LAPACK=yes OPENBLAS_LIBS="-lopenblasp -lgfortran -lm -lpthread"
# Default remains the built-in NEC2C matrix solver so a plain Linux build does
# not require OpenBLAS/LAPACK development packages.
INTERNAL_NEC2_LAPACK ?= yes
OPENBLAS_LIBS ?= -lopenblasp -lgfortran -lm -lpthread
ifeq ($(INTERNAL_NEC2_LAPACK),yes)
NEC2C_LAPACK_CFLAGS = -DHAVE_LAPACK -DGEFANS_INTERNAL_NEC2_LAPACK=1
LDFLAGS += $(OPENBLAS_LIBS)
else
NEC2C_LAPACK_CFLAGS =
endif


ifeq ($(PNG),yes)
CFLAGS	+= -DHAVE_LIBPNG
LDFLAGS	+= -lpng
endif

SRCS	= gefans.c xwin.c nec_card_help.c parse_input.c parse_output.c draw.c draw_opaque.c freqplot.c postscript.c icon.xbm stl2nec5_cli.c gmsh2nec5_cli.c wiregrid_stl2nec_core.c wiregrid_msh2nec.c parallel.c NEC_SnP_extract.c
OBJS	= gefans.o xwin.o nec_card_help.o parse_input.o parse_output.o draw.o draw_opaque.o freqplot.o postscript.o stl2nec5_cli.o gmsh2nec5_cli.o wiregrid_stl2nec_core.o wiregrid_msh2nec.o parallel_embedded.o NEC_SnP_extract_embedded.o  third_party/nec2c_serial/nec2c_embedded_api.o  third_party/nec2c_serial/nec2c_calculations.o  third_party/nec2c_serial/nec2c_geometry.o  third_party/nec2c_serial/nec2c_input.o  third_party/nec2c_serial/nec2c_matrix.o  third_party/nec2c_serial/nec2c_network.o  third_party/nec2c_serial/nec2c_shared.o  third_party/nec2c_serial/nec2c_fields.o  third_party/nec2c_serial/nec2c_ground.o  third_party/nec2c_serial/nec2c_main.o  third_party/nec2c_serial/nec2c_misc.o  third_party/nec2c_serial/nec2c_radiation.o  third_party/nec2c_serial/nec2c_somnec.o

all:	gefans

gefans:	$(OBJS)
	$(CC) $(CFLAGS) $(OBJS) $(LDFLAGS) -o gefans

parallel_embedded.o: parallel.c
	$(CC) $(CFLAGS) -Dmain=gefans_parallel_main -std=c11 -c parallel.c -o parallel_embedded.o

NEC_SnP_extract_embedded.o: NEC_SnP_extract.c
	$(CC) $(CFLAGS) -Dmain=gefans_snp_main -Wno-misleading-indentation -Wno-unused-function -c NEC_SnP_extract.c -o NEC_SnP_extract_embedded.o


NEC2C_EMB_CFLAGS = -Ithird_party/nec2c_serial -Dmain=nec2c_embedded_main_raw -Dexit=nec2c_embedded_exit -Dusage=nec2c_usage $(NEC2C_LAPACK_CFLAGS)

third_party/nec2c_serial/nec2c_embedded_api.o: third_party/nec2c_serial/nec2c_embedded_api.c
	$(CC) $(CFLAGS) -Ithird_party/nec2c_serial $(NEC2C_LAPACK_CFLAGS) -c $< -o $@

third_party/nec2c_serial/nec2c_%.o: third_party/nec2c_serial/%.c
	$(CC) $(CFLAGS) $(NEC2C_EMB_CFLAGS) -c $< -o $@


dist:
	mkdir -p ../build
	cd .. && tar czvf build/GEFANS_v3.78.tgz COPYING README.md CHANGES_GEFANS.txt .gitignore build_linux_openblas_openmp.sh build_windows_msys2_mingw64_themed_pkg.sh create_git_folder.sh create_git_folder.bat source


clean:
	rm -f $(OBJS) gefans parallel_embedded.o NEC_SnP_extract_embedded.o  third_party/nec2c_serial/nec2c_embedded_api.o  third_party/nec2c_serial/nec2c_calculations.o  third_party/nec2c_serial/nec2c_geometry.o  third_party/nec2c_serial/nec2c_input.o  third_party/nec2c_serial/nec2c_matrix.o  third_party/nec2c_serial/nec2c_network.o  third_party/nec2c_serial/nec2c_shared.o  third_party/nec2c_serial/nec2c_fields.o  third_party/nec2c_serial/nec2c_ground.o  third_party/nec2c_serial/nec2c_main.o  third_party/nec2c_serial/nec2c_misc.o  third_party/nec2c_serial/nec2c_radiation.o  third_party/nec2c_serial/nec2c_somnec.o GEFANS_v3.78.tgz

