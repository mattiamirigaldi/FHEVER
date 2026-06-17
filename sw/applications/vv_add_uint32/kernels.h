#include <stdint.h>

#ifndef KERNELS_H
#define KERNELS_H

# define VLMAX 128      // per VLEN = 2048 bit

//#define N 1       // FUNZIONA
//#define N 2         // FUNZIONA
//#define N 3       // FUNZIONA
//#define N 10          // CASO 1: FUNZIONA
//#define N 20      // FUNZIONA
//#define N 32      // FUNZIONA
//#define N 45      // FUNZIONA
//#define N 64      // FUNZIONA
//#define N 128     // FUNZIONA
//#define N 1024        // CASO 2: FUNZIONA
//#define N 2048          // CASO 3: NON    FUNZIONA
//#define N 4096        // CASO 4: NON    FUNZIONA

// SCALARE:
__attribute__((noinline))  void profile_SEAL_add_uint32(uint32_t *a, uint32_t *b, uint32_t *sum_seal, uint32_t *carry_seal, int n);

// Somma vettoriale 32bit con carry 32bit: sum[i] = a[i] + b[i]   
void cve2_add_uint32(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n);
void cve2_add_uint32_subvx_asm_vset(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n);
void cve2_add_uint32_subvx_4lmul(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n);
void vicuna_add_uint32(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n);
void vicuna_add_uint32_4mul(uint32_t *sum, uint32_t *carry, const uint32_t *a, const uint32_t *b, int n);
#endif // KERNELS_H