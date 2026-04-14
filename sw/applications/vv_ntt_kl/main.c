#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#include "kernels.h"
#include "../../SEAL_embedded/lib/ntt.h"
#include "../../SEAL_embedded/lib/parameters.h"



static const uint32_t MOD_Q = 134012929; // MOD_Q = 134.012.929 (modulo primo)

 


void generate_vecs(uint32_t *a, uint32_t n, uint32_t modulus)
{
    for (uint32_t i = 0; i < n; i++)
    {
        a[i] = (uint32_t)((3 * i + 7) % modulus);   // random values
    }
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            printf("Errore alla posizione %d: \n got   =%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            return;
        }
    }
    printf("Test superato!\n");
}





int main(int argc, char *argv[])
{
    const uint32_t p = N;
    const uint32_t t = N;
    const uint32_t logt = 10;   // per N=1024

    Parms parms;
    uint32_t *ntt_roots       = (uint32_t *)malloc(sizeof(uint32_t) * p);


    uint32_t *input_original             = (uint32_t *)malloc(sizeof(uint32_t) * p);
    uint32_t *vec_korn                   = (uint32_t *)malloc(sizeof(uint32_t) * p);
    uint32_t *vec_seal                   = (uint32_t *)malloc(sizeof(uint32_t) * p);
    uint32_t *root_of_unity_table        = (uint32_t *)malloc(sizeof(uint32_t) * p);
    uint32_t *precon_root_of_unity_table = (uint32_t *)malloc(sizeof(uint32_t) * p);

    if (!input_original || !vec_korn || !vec_seal)
    {
        printf("Errore: malloc fallita.\n");
        free(input_original);
        free(vec_korn);
        free(vec_seal);
        return 1;
    }

    // GENERO INPUT:    
    // uso due vettori (uno per seal ed uno per korn perchè lavorano inplace)
    generate_vecs(input_original, p, MOD_Q);
    memcpy(vec_korn, input_original, sizeof(uint32_t) * p);     
    memcpy(vec_seal, input_original, sizeof(uint32_t) * p);

    // NTT KORN LAMBIOTE:
    // ntt_korn_lambiote_vector(p, t, logt, MOD_Q, vec_korn, root_of_unity_table, precon_root_of_unity_table);

    // NTT SEAL Embedded (Cooley Tukey):
    set_parms_ckks(N, 1, &parms);
    ntt_roots_initialize(&parms, ntt_roots);
    ntt_inpl(&parms, ntt_roots, vec_seal);
    // PRINT RISULTATO NTT:
    for (int i = 0; i < p; i++) {
        printf("i = %d: %"PRIu32" \n", i, vec_seal[i]);
    }
    

    // COMPARE:
    // compare_vecs(vec_korn, vec_seal, p);
    
    // free_ntts_mem();
    free(input_original);
    free(vec_korn);
    free(vec_seal);

    return 0;
}