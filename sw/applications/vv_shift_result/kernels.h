#include <stdint.h>

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit
# define VLMAX 128    // per VLEN = 4096 bit 

//#define N 1
//#define N 2
//#define N 3
//#define N 10          // CASO 1: FUNZIONA
//#define N 20
//#define N 32
//#define N 64
//#define N 128
//#define N 1024        // CASO 2: FUNZIONA
//#define N 2048        // CASO 3: FUNZIONA
//#define N 4096        // CASO 4: FUNZIONA

// SCALARE:
__attribute__((noinline)) void profile_SEAL_shift_result(uint32_t *a, uint32_t *shift_seal, uint32_t q, int n);

// VETTORIALE:
void cve2_shift_result(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n);
void cve2_shift_result_subvx_asm_vset(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n);
void cve2_shift_result_subvx_4lmul(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n);

void vicuna_shift_result(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n);
void vicuna_shift_result_4lmul(const uint32_t *shift, const uint32_t *a, const uint32_t q, int n);
#endif // KERNELS_H