#include <stdint.h>
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit  // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit  //     quest'ultimo calcolato automaticamente da VLEN=4096 make mcu-gen



//#define N 1           // FUNZIONA
//#define N 2           // FUNZIONA
//#define N 3           // FUNZIONA
//#define N 10          // FUNZIONA
//#define N 20          // FUNZIONA
//#define N 32          // FUNZIONA
//#define N 64          // FUNZIONA
//#define N 128         // FUNZIONA
//#define N 1024        // FUNZIONA
//#define N 2048        // FUNZIONA
//#define N 4096        // FUNZIONA


// SCALARE SEAL:
__attribute__((noinline)) void profile_SEAL_mul_mod(const uint32_t *a, const uint32_t *b, uint32_t *prod_mod_seal, const Modulus *modulus, int n);

// VETTORIALE CVE2-SEAL
// Prodotto vettoriale mod q:
void cve2_mul_mod(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
void cve2_mul_mod_vmv(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
void cve2_mul_mod_4mul(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
void vicuna_mul_mod(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
void vicuna_mul_mod_4mul(uint32_t *prod_mod, const uint32_t *a, const uint32_t *b, const Modulus modulus, int n);
#endif // KERNELS_H