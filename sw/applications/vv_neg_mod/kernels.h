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
//#define N 45          
//#define N 47          
//#define N 48
//#define N 50
//#define N 52
//#define N 56
//#define N 64
//#define N 128
//#define N 1024        // CASO 2: FUNZIONA
//#define N 2048        // CASO 3: FUNZIONA
//#define N 4096        // CASO 4: FUNZIONA

typedef struct {
    uint32_t *q_vec;        // q_vec[i]   = q (per ogni i)
    uint32_t *zero_vec;    // zero_vec[i] = 0 (per ogni i)
} cve2_utilvecs_t;


__attribute__((noinline)) void profile_SEAL_neg_mod(uint32_t *a, uint32_t *neg_seal, Modulus *q, int n);
void cve2_neg_mod(const uint32_t *neg_mod, const uint32_t *a, const uint32_t q, int n);
void cve2_neg_mod_subvx(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n);
void cve2_neg_mod_struct(const uint32_t *neg_mod, const uint32_t *a, const uint32_t q, int n, cve2_utilvecs_t *utilvecs);
void cve2_neg_mod_subvx_asm(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n); 
void cve2_neg_mod_subvx_asm_vset(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n);
void cve2_neg_mod_subvx_4lmul(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n);

void vicuna_neg_mod(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n);
void vicuna_neg_mod_4mul(const uint32_t *neg, const uint32_t *a, const uint32_t q, int n);
#endif // KERNELS_H