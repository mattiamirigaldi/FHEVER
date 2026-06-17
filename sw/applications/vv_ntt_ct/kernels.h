#include <stdint.h>
#include "../../SEAL_embedded/lib/parameters.h"        // per Parms
#include "../../SEAL_embedded/lib/defines.h"        // per Parms



#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit  // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit  //     quest'ultimo calcolato automaticamente da VLEN=4096 make mcu-gen

#define SOGLIA 7     // QUESTA SOGLIA VA BENE PER OGNI N PERCHE' QUANDO INDICE "i" FOR RAGGIUNGE LA SOGLIA DA LI' IN POI IN TUTTII I CASI I VETOTRI SONO PICCOLI 


// ATTENZIONE: N per NTT inizia da 1024 
//#define N 1024        // FUNZIONA  
//#define N 2048        // FUNZIONA cambiare le soglie degli if else
//#define N 4096        // FUNZIONA cambiare le soglie degli if else

#define VECTOR_LENGTH 128

// SCALARE:
__attribute__((noinline)) void profile_SEAL_ntt_inpl(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec);


// VETTORIALE:
// spiegazione
void cve2_ntt_ct(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec);
void cve2_ntt_ct_m4(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec);

void cve2_ntt_ct_bar_seal(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v);
void cve2_ntt_ct_bar_seal_m4(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v);


void cve2_ntt_ct_gather(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v, uint32_t *u_gathered, uint32_t *v_gathered, uint32_t *ntt_roots_gathered);
void cve2_ntt_full_vrf(const Parms *parms, const uint32_t *restrict ntt_roots, uint32_t *restrict vec);

void vicuna_ntt_ct(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec);
void vicuna_ntt_ct_gather(const Parms *parms, const uint32_t *ntt_roots, uint32_t *vec, uint32_t *v, size_t vector_length);
#endif // KERNELS_H