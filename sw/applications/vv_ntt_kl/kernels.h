#include <stdint.h>
#include "../../SEAL_embedded/lib/parameters.h"        // per Parms
#include "../../SEAL_embedded/lib/defines.h"        // per Parms



#ifndef KERNELS_H
#define KERNELS_H



#define VECTOR_LENGTH 128


// ATTENZIONE: N per NTT inizia da 1024 
//#define N 1024        // FUNZIONA  
//#define N 2048        // FUNZIONA cambiare le soglie degli if else
//#define N 4096          // FUNZIONA cambiare le soglie degli if else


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

void generate_omegaTable_shoup_u32(const uint32_t *omegaTable, uint32_t *omegaTableShoup, size_t n, const Parms *parms);
void cve2_ntt_korn_lambiotte_shoup(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms);


// VETTORIALE - VICUNA:
void vicuna_ntt_korn_lambiotte_shoup(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms);
void vicuna_ntt_korn_lambiotte_shoup_4mul(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms);


//uint32_t mul_mod_shoup_scalare(uint32_t a, uint32_t w, uint32_t w_shoup, uint32_t q);



// VETTORIALE - 3 ROUND:
void ntt_korn_lambiotte_seal_3round(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q, uint32_t *vec_cycles);
void cve2_ntt_korn_lambiotte_mul_mod_3round(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Parms *parms, uint32_t *vec_cycles);

// 3 OUTPUT PER VEDERE ERRORE SHOUP:
void ntt_korn_lambiotte_seal_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const Modulus *q, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC);
void ntt_korn_lambiotte_shoup_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Modulus *mod, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC, uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2);
void cve2_ntt_korn_lambiotte_shoup_3output(const uint32_t *input, uint32_t *output, uint32_t *tmp, size_t n, size_t vector_length, const uint32_t *omegaTable, const uint32_t *omegaTableShoup, const Parms *parms, uint32_t *outStageA, uint32_t *outStageB, uint32_t *outStageC, uint32_t *out_v, uint32_t *out_wshoup, uint32_t *out_qhat, uint32_t *out_y1, uint32_t *out_y2);

#endif // KERNELS_H