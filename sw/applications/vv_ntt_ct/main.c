#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "csr.h"
#include "../../SEAL_embedded/lib/parameters.h"     // per Parms
#include "../../SEAL_embedded/lib/ckks_common.h"    // per ckks_setup() 
#include "../../SEAL_embedded/lib/ntt.h"            // per ntt_roots_initialize()

#include "kernels.h"


// VALORI COPIATI DAL FILE: SEAL_EMEBEDDED >> lib >> modulus.c 
static const uint32_t MOD_Q = 134012929; // MOD_Q = 134.012.929 (modulo primo)
static const uint32_t CONST_RATIO_0 = 0x20;
static const uint32_t CONST_RATIO_1 = 0xc84dfe5;
static const uint32_t MAX_ZZ = 0xFFFFFFFF;



// ATTENZIONE: la ntt_inpl di seal vuole che i dati in ingresso siano ridotti mod Q 
// quindi i valori di input devono essere strettamente minori di Q, altrimenti i risultati non saranno corretti
void generate_vecs(uint32_t *input, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                input[i] = 0;
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                input[i] = 1;
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                input[i] = MOD_Q-1;
            }
            break;
        case 3: 
            for(int i = 0; i < n; i++) {
                input[i] = MOD_Q >> 1;
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                input[i] = MOD_Q >> 2;
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                input[i] = MOD_Q >> 3;
            }
            break;
        case 6: 
            for(int i = 0; i < n; i++) {
                input[i] = MOD_Q >> 4;
            }
            break;
        case 7: 
            for(int i = 0; i < n; i++) {
                //input[i] = MOD_Q - 100; // random
                input[i] = MOD_Q - i; // random
            }
            break;
        default: break;
    }    
}

void copy_vec(uint32_t *source, uint32_t *dest, int n_runtime) {
    for(int i = 0; i < n_runtime; i++) {
        dest[i] = source[i];
    }
}




void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore alla posizione %d: \n got   =%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("%d: %"PRIu32" %"PRIu32"\n", i, a[i], a_ref[i]);
            return;
        }
    }
    //printf("Test superato!\n");
    printf("Y\n");
}



void compare_vecs_bool(uint32_t *a, uint32_t *a_ref, uint8_t *differences, int n) {
    for(int i = 0; i < n; i++) {
        differences[i]=0;           // nel mentre lo inizializzo a 0
        if (a[i] != a_ref[i]) {
            differences[i]=1;       // se diversi forzo a 1
        }
    }
}




int main(int argc, char *argv[])
{
    
    Parms parms;
    


    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    // dato che le ntt sono in-place si ha che non posso passargli direttamente "input" 
    // ma devo prima copiare "input" in "vec_seal" e in "vec_cve2"
    uint16_t *index_map   = (uint16_t *) malloc(N * sizeof(uint16_t));   
    uint32_t *ntt_roots   = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *input       = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *vec_seal    = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *vec_cve2_m1 = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_m4 = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_m1_bar_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_m1_v        = (uint32_t *) malloc(N * sizeof(uint32_t));

    

    
    uint32_t *vec_cve2_m4_bar_res  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_m4_v        = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint8_t  *differences = (uint8_t *)  malloc(N * sizeof(uint8_t)); 
    
    uint32_t *vec_cve2_gather        = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_gather_v      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_u             = (uint32_t *) malloc(N/2 * sizeof(uint32_t));
    uint32_t *vec_cve2_v             = (uint32_t *) malloc(N/2 * sizeof(uint32_t));
    uint32_t *vec_cve2_root_gathered = (uint32_t *) malloc(N * sizeof(uint32_t));
    */
    /* TOLTI PERCHE' "cve2_ntt_full_vrf()" E' TROPPO LENTA:
    uint32_t *vec_cve2_full        = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_full_v      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *vec_cve2_u_full             = (uint32_t *) malloc(N/2 * sizeof(uint32_t));
    uint32_t *vec_cve2_v_full             = (uint32_t *) malloc(N/2 * sizeof(uint32_t));
    uint32_t *vec_cve2_root_full = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_bar_seal_before, cycles_cve2_bar_seal_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    uint32_t cycles_cve2_bar_seal_4mul_before, cycles_cve2_bar_seal_4mul_after;

    
    uint32_t cycles_cve2_gather_before, cycles_cve2_gather_after;
    uint32_t cycles_cve2_full_before, cycles_cve2_full_after;

    uint32_t cycles_vicuna_before, cycles_vicuna_after;
    uint32_t cycles_vicuna_gather_before, cycles_vicuna_gather_after;
    
    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (index_map == NULL || ntt_roots == NULL || input == NULL || vec_seal == NULL || vec_cve2_m1 == NULL || vec_cve2_m4 == NULL || vec_cve2_m1_bar_seal == NULL || differences == NULL || vec_cve2_m1_v == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (vec_cve2_m4_bar_res == NULL || vec_cve2_m4_v == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    
   
   if (vec_cve2_gather == NULL || vec_cve2_gather_v == NULL || vec_cve2_u == NULL || vec_cve2_v == NULL || vec_cve2_root_gathered == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    /*
    if (vec_cve2_full == NULL || vec_cve2_full_v == NULL || vec_cve2_u_full == NULL || vec_cve2_v_full == NULL || vec_cve2_root_full == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */      
    
    


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    volatile int nprimes;
    switch (n_runtime) {
        case 1024: 
            nprimes = 1;
            break;
        case 2048: 
            nprimes = 1;
            break;
        case 4096: 
            nprimes = 3;
            break;
        default:
            printf("N non supportato. Scegliere tra 1024, 2048 o 4096.\n");
            return EXIT_FAILURE;
    }

    
    // ROOTS INITIALIZATION:
    ckks_setup(n_runtime, nprimes, index_map, &parms);
    ntt_roots_initialize(&parms, ntt_roots);

    
    for (int testnum = 0; testnum < 8; testnum ++){ 
        //printf("---------- Test %d, N = %d----------\n", testnum, N);

        // Genero i vettori di input:
        generate_vecs(input, n_runtime, testnum);
        

        // Copio "input" in "vec_seal":
        copy_vec(input, vec_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        profile_SEAL_ntt_inpl(&parms, ntt_roots, vec_seal);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR
        
        
        //////////////////////
        ////      M1      ////
        //////////////////////
        // Copio "input" in "vec_cve2_m1":
        copy_vec(input, vec_cve2_m1, n_runtime);        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_ct(&parms, ntt_roots, vec_cve2_m1);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_m1, vec_seal, n_runtime);
        
        
        
        copy_vec(input, vec_cve2_m1_bar_seal, n_runtime);   
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_bar_seal_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_ct_bar_seal(&parms, ntt_roots, vec_cve2_m1_bar_seal, vec_cve2_m1_v);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_bar_seal_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_m1_bar_seal, vec_seal, n_runtime);

        



        //////////////////////
        ////      M4      ////
        //////////////////////
        // Copio "input" in "vec_cve2_m4":
        copy_vec(input, vec_cve2_m4, n_runtime);    
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_ct_m4(&parms, ntt_roots, vec_cve2_m4);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_m4, vec_seal, n_runtime);
        

        // Copio "input" in "vec_cve2_m4":
        copy_vec(input, vec_cve2_m4_bar_res, n_runtime);    
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_bar_seal_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_ct_bar_seal_m4(&parms, ntt_roots, vec_cve2_m4_bar_res, vec_cve2_m4_v);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_bar_seal_4mul_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_m4_bar_res, vec_seal, n_runtime);
        

        
        //////////////////////
        ////    GATHER    ////
        //////////////////////
        copy_vec(input, vec_cve2_gather, n_runtime);   
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_ct_gather(&parms, ntt_roots, vec_cve2_gather, vec_cve2_gather_v, vec_cve2_u, vec_cve2_v, vec_cve2_root_gathered);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_gather, vec_seal, n_runtime);
        

        // TOLTA PERCHE' TROPPO LENTA
        copy_vec(input, vec_cve2_full, n_runtime);   
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_full_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_ntt_full_vrf(&parms, ntt_roots, vec_cve2_full);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_full_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(vec_cve2_full, vec_seal, n_runtime);
             


        //////////////////////
        ////    VICUNA    ////
        //////////////////////
        // FUNZIONA
        // Copio "input" in "vec_cve2_m1":
        copy_vec(input, vec_cve2_m1, n_runtime);        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_ntt_ct(&parms, ntt_roots, vec_cve2_m1);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(vec_cve2_m1, vec_seal, n_runtime);
        
        copy_vec(input, vec_cve2_gather, n_runtime);   
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_before);     // LETTURA CSR
        vicuna_ntt_ct_gather(&parms, ntt_roots, vec_cve2_gather, vec_cve2_gather_v, VECTOR_LENGTH);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_after);      // LETTURA CSR
        compare_vecs(vec_cve2_gather, vec_seal, n_runtime);
        

        //printf("TEST:%d - SEAL           CYCLES:%d\n", testnum, cycles_seal_after               - cycles_seal_before);
        //printf("TEST:%d - CVE2 (m1)      CYCLES:%d\n", testnum, cycles_cve2_after               - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (m1-bar ) CYCLES:%d\n", testnum, cycles_cve2_bar_seal_after      - cycles_cve2_bar_seal_before);
        //printf("TEST:%d - CVE2 (m1-gath) CYCLES:%d\n", testnum, cycles_cve2_gather_after - cycles_cve2_gather_before);    
        //printf("TEST:%d - CVE2 (m1-full) CYCLES:%d\n", testnum, cycles_cve2_full_after - cycles_cve2_full_before);    
        //printf("TEST:%d - CVE2 (m4)      CYCLES:%d\n", testnum, cycles_cve2_4mul_after          - cycles_cve2_4mul_before);
        //printf("TEST:%d - CVE2 (m4-bar)  CYCLES:%d\n", testnum, cycles_cve2_bar_seal_4mul_after - cycles_cve2_bar_seal_4mul_before);    
    }
    */
    
    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[3] = {1024, 2048, 4096};
    for(int i=0; i<3; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint16_t *index_map   = (uint16_t *) malloc(n_sym_runtime * sizeof(uint16_t));   
        uint32_t *ntt_roots   = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *input       = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *vec_seal    = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *vec_cve2_m1 = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));

        volatile int nprimes;
        switch (n_sym_runtime) {
            case 1024: 
                nprimes = 1;
                break;
            case 2048: 
                nprimes = 1;
                break;
            case 4096: 
                nprimes = 3;
                break;
            default:
                printf("N non supportato. Scegliere tra 1024, 2048 o 4096.\n");
                return EXIT_FAILURE;
        }
        // ROOTS INITIALIZATION:
        ckks_setup(n_sym_runtime, nprimes, index_map, &parms);
        ntt_roots_initialize(&parms, ntt_roots);
        generate_vecs(input, n_sym_runtime, 7);
        

        copy_vec(input, vec_seal, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_ntt_inpl(&parms, ntt_roots, vec_seal);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR
        

        copy_vec(input, vec_cve2_m1, n_sym_runtime);        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_ntt_ct(&parms, ntt_roots, vec_cve2_m1);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(vec_cve2_m1, vec_seal, n_sym_runtime);

        /* TO TEST:
        copy_vec(input, vec_cve2_gather, n_sym_runtime);   
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_before);     // LETTURA CSR
        vicuna_ntt_ct_gather(&parms, ntt_roots, vec_cve2_gather, vec_cve2_gather_v, VECTOR_LENGTH);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_gather_after);      // LETTURA CSR
        compare_vecs(vec_cve2_gather, vec_seal, n_runtime);
        */

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_gather_after - cycles_vicuna_gather_before);
        free(index_map);
        free(ntt_roots);
        free(input);
        free(vec_seal);
        free(vec_cve2_m1);
    }
    
    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(index_map);
    free(ntt_roots);
    free(input);
    free(vec_seal);
    free(vec_cve2_m1);
    free(vec_cve2_m4);
    free(vec_cve2_m1_bar_seal);
    free(vec_cve2_m1_v);
    free(vec_cve2_m4_bar_res);
    free(vec_cve2_m4_v);
    free(differences);

    
    free(vec_cve2_gather);
    free(vec_cve2_gather_v);
    free(vec_cve2_u);
    free(vec_cve2_v);
    free(vec_cve2_root_gathered);
    */
    /*
    free(vec_cve2_full);
    free(vec_cve2_full_v);
    free(vec_cve2_u_full);
    free(vec_cve2_v_full);
    free(vec_cve2_root_full);
    */
    return EXIT_SUCCESS;
}
