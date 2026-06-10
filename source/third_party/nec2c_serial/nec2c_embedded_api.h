#ifndef NEC2C_EMBEDDED_API_H
#define NEC2C_EMBEDDED_API_H
int gefans_nec2c_run_serial(const char *input_file, const char *output_file);
int gefans_nec2c_run_lapack(const char *input_file, const char *output_file);
int gefans_nec2c_lapack_enabled(void);
void nec2c_embedded_exit(int code);
#endif
