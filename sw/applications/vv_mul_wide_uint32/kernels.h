#include <stdint.h>

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit  // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit  //     quest'ultimo calcolato automaticamente da VLEN=4096 make mcu-gen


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
__attribute__((noinline)) void profile_SEAL_mul_uint32_wide(const uint32_t *a, const uint32_t *b, uint32_t *prod_seal, int n);

// VETTORIALE:
// Prodotto vettoriale restituisce 32 MSB: prod_high[i] = 32-MSB( a[i] * b[i] )
void cve2_mul_wide_uint32(uint32_t *prod_high, uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n);
void cve2_mul_wide_uint32_4mul(uint32_t *prod_high, uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n);
void cve2_mul_wide_uint32_4mul(uint32_t *prod_high, uint32_t *prod_low, const uint32_t *a, const uint32_t *b, int n);

#endif // KERNELS_H