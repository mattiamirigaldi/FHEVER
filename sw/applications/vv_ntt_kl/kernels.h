#include <stdint.h>
#include "../../SEAL_embedded/lib/parameters.h"        // per Parms
#include "../../SEAL_embedded/lib/defines.h"        // per Parms



#ifndef KERNELS_H
#define KERNELS_H



#define VECTOR_LENGTH 128


// ATTENZIONE: N per NTT inizia da 1024 
#define N 1024        // FUNZIONA  
//#define N 2048        // FUNZIONA cambiare le soglie degli if else
//#define N 4096        // FUNZIONA cambiare le soglie degli if else


// SCALARE:
__attribute__((noinline)) void profile_SEAL_ntt_inpl(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec);

void ntt_korn_lambiotte(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, uint32_t q);
void ntt_korn_lambiotte_seal(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q);
void generate_omegaTable_kl(uint32_t *omegaTable, size_t n, uint32_t q);



// VETTORIALE:
// spiegazione
void cve2_ntt_korn_lambiotte(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms);
void cve2_ntt_korn_lambiotte_mul_mod(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms);
void cve2_ntt_korn_lambiotte_store(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms);
#endif // KERNELS_H