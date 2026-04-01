#include <stdint.h>
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit  // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit  //     quest'ultimo calcolato automaticamente da VLEN=4096 make mcu-gen


#define N 1
//#define N 2
//#define N 3
//#define N 10          // CASO 1: 
//#define N 20
//#define N 32
//#define N 64
//#define N 128
//#define N 1024        // CASO 2: 
//#define N 2048        // CASO 3: 
//#define N 4096        // CASO 4: 


// SCALARE:
__attribute__((noinline)) void profile_SEAL_mul_mod(const uint32_t *a, const uint32_t *b, uint32_t *prod_mod_seal, const Modulus *modulus, int n);

// VETTORIALE:
// Prodotto vettoriale mod q:
void cve2_mul_mod(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
void cve2_mul_mod_vmv(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
//void cve2_mul_mod_4mul(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);


#endif // KERNELS_H