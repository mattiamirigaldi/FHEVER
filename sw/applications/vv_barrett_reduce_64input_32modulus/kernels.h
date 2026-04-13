#include <stdint.h>
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

#ifndef KERNELS_H
#define KERNELS_H

//# define VLMAX 64     // per VLEN = 2048 bit  // NON SERVE PERCHE' VSETVLI PRENDE IL MIN TRA n_rimanenti e VLMAX
//# define VLMAX 128    // per VLEN = 4096 bit  //     quest'ultimo calcolato automaticamente da VLEN=4096 make mcu-gen


#define N 1           // FUNZIONA
//#define N 2           // FUNZIONA IN SIMULAZIONE
//#define N 3           // FUNZIONA IN SIMULAZIONE
//#define N 10          
//#define N 20
//#define N 32
//#define N 64
//#define N 128
//#define N 1024          // FUNZIONA IN SIMULAZIONE    
//#define N 2048        
//#define N 4096        


// SCALARE:
__attribute__((noinline)) void profile_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n);

// VETTORIALE:
// spiegazione...
void cve2_barrett_reduce_64input_32modulus(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);
void cve2_barrett_reduce_64input_32modulus_vmv(uint32_t *bar_res, const uint32_t *input_0, const uint32_t *input_1, const Modulus modulus, int n);

#endif // KERNELS_H