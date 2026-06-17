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


// SCALARE:
__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n);
__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input_3round(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n);
// SCALARE: noinline versions
__attribute__((noinline)) void wrap_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n);
__attribute__((noinline)) uint32_t wrap_barrett_reduce_64input_32modulus(const uint32_t *input, const Modulus *modulus);
__attribute__((noinline)) uint32_t wrap_mul_uint32_high(uint32_t op1, uint32_t op2);
__attribute__((noinline)) void wrap_mul_uint32_wide(uint32_t op1, uint32_t op2, uint32_t *res);
__attribute__((noinline)) uint8_t wrap_add_uint32(uint32_t op1, uint32_t op2, uint32_t *res);
__attribute__((noinline)) ZZ wrap_shift_result(ZZ input, ZZ q);


// VETTORIALE:
// Barrett reduction of 64bit input modulo 32bit
void cve2_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void cve2_barrett_reduce_64input_32modulus_vmv(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void cve2_barrett_reduce_64input_32modulus_4mul(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void cve2_barrett_reduce_64input_32modulus_3round(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void vicuna_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void vicuna_barrett_reduce_64input_32modulus_4mul(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);

//void cve2_barrett_reduce_64input_32modulus_shift(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
#endif // KERNELS_H