#include <stdint.h>
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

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

// scalare:
__attribute__((noinline)) void profile_SEAL_add_mod(uint32_t *a, uint32_t *b, uint32_t *add_mod_seal, Modulus *q, int n);

// Somma vettoriale nocarry 32bit + shift_result:  
// 1) sum[i]     = a[i] + b[i]   
// 2) add_mod[i] = shift_result( sum[i] )  
void cve2_add_mod(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n);
void cve2_add_mod_4mul(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n);
void vicuna_add_mod(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n);
void vicuna_add_mod_4mul(uint32_t *add_mod, const uint32_t *a, const uint32_t *b, const uint32_t q, int n);

#endif // KERNELS_H