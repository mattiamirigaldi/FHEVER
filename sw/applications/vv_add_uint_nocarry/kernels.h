#include <stdint.h>

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit      // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit      // VLAMX viene calcolato automaticamente da VLEN=4096 make mcu-gen

//#define N 1           // FUNZIONA
//#define N 2           // FUNZIONA
//#define N 3            // FUNZIONA
//#define N 10          // FUNZIONA
//#define N 20          // FUNZIONA
//#define N 32          // FUNZIONA
//#define N 64          // FUNZIONA
//#define N 128         // FUNZIONA
//#define N 256
//#define N 512
//#define N 1024        // FUNZIONA
//#define N 2048        // FUNZIONA
//#define N 4096        // FUNZIONA


// SCALARE:
__attribute__((noinline)) void profile_SEAL_add_uint_nocarry(uint32_t *a, uint32_t *b, uint32_t *sum_seal, int n);

// VETTORIALE:
// Somma vettoriale nocarry 32bit: sum[i] = a[i] + b[i]   (mod 2^32)
void cve2_add_nocarry_uint32(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n);
void cve2_add_nocarry_uint32_4mul(uint32_t *sum, const uint32_t *a, const uint32_t *b, int n);


#endif // KERNELS_H