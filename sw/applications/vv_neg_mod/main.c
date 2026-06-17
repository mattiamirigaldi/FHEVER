#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "../../SEAL_embedded/lib/uintmodarith.h"   // per funzione neg_mod() 
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus
#include "csr.h"

#include "kernels.h"


static const uint32_t MOD_Q = 1053818881U; // MOD_Q = 1.053.818.881 (modulo primo)


void generate_vec(uint32_t *a, uint32_t *neg_ref, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                a[i] = 0;
                neg_ref[i] = 0;                     
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                a[i] = 1;
                neg_ref[i] = MOD_Q - 1;
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                a[i] = 10;
                neg_ref[i] = MOD_Q - 10;
            }
            break;  
        case 3: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q;
                neg_ref[i] = 0;        
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q - 1;
                neg_ref[i] = 1;        
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                a[i] = MOD_Q - 10;
                neg_ref[i] = 10;        
            }
            break;
        
        default: break;
        
    }    
}


void compare_vecs(uint32_t *a, uint32_t *a_ref, int n) {
    for(int i = 0; i < n; i++) {
        if (a[i] != a_ref[i]) {
            //printf("Errore alla posizione %d: \n got=%"PRIu32" \n atteso=%" PRIu32 "\n", i, a[i], a_ref[i]);
            printf("%d: %"PRIu32" %"PRIu32"\n", i, a[i], a_ref[i]);
            return;
        }
    }
    //printf("Test superato!\n");
    printf("Y\n");
}





int main(int argc, char *argv[])
{
    Modulus q;
    q.value = MOD_Q;

    /*
    cve2_utilvecs_t utilvecs;
    utilvecs.q_vec    = (uint32_t *) malloc(N * sizeof(uint32_t));        // q[i]        = q (per ogni i)
    utilvecs.zero_vec = (uint32_t *) malloc(N * sizeof(uint32_t));        // zero_vec[i] = 0 (per ogni i)
    
    
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a         = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *neg       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *neg_ref   = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *neg_seal  = (uint32_t *) malloc(N * sizeof(uint32_t));
    */
    
    uint32_t cycles_before_cve2,                cycles_cve2;
    uint32_t cycles_before_cve2_subvx,          cycles_cve2_subvx;
    uint32_t cycles_before_cve2_subvx_asm,      cycles_cve2_subvx_asm;
    uint32_t cycles_before_cve2_subvx_asm_vset, cycles_cve2_subvx_asm_vset;
    uint32_t cycles_cve2_subvx_4lmul,           cycles_before_cve2_subvx_4lmul;
    uint32_t cycles_before_cve2_struct,         cycles_cve2_struct;
    uint32_t cycles_before_seal,                cycles_seal;
    uint32_t cycles_vicuna_before,              cycles_vicuna_after;
    uint32_t cycles_vicuna_m4_before,           cycles_vicuna_m4_after;
    
    
    

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || neg == NULL || neg_ref == NULL || neg_seal == NULL || utilvecs.q_vec == NULL || utilvecs.zero_vec == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    
 
    // Inizializzo i vettori utilvecs:
    for(int i = 0; i < N; i++) {
        utilvecs.q_vec[i]    = MOD_Q;
        utilvecs.zero_vec[i] = 0;
    }
    */
    

    

    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 6; testnum++){ 
        //printf("---------- Test %d - VLMAX=%d , N = %d - Q = %d----------\n", testnum, VLMAX, N, MOD_Q);

        // Genero i vettori di input ed il risultato atteso:
        generate_vec(a, neg_ref, n_runtime, testnum);
    
        
        // Chiamo la funzione da testare:
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_before_cve2);              // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        cve2_neg_mod(neg, a, MOD_Q, n_runtime);
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2);                     // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);
        

        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_before_cve2_subvx);        // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        cve2_neg_mod_subvx(neg, a, MOD_Q, n_runtime);
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx);               // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);


        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_before_cve2_subvx_asm_vset);        // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        cve2_neg_mod_subvx_asm_vset(neg, a, MOD_Q, n_runtime);
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_asm_vset);               // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);


        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_before_cve2_subvx_4lmul);      // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        cve2_neg_mod_subvx_4lmul(neg, a, MOD_Q, n_runtime);
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_subvx_4lmul);              // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);      // LETTURA CSR
        vicuna_neg_mod(neg, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);              // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);


        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_m4_before);      // LETTURA CSR
        vicuna_neg_mod_4mul(neg, a, MOD_Q, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_m4_after);              // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(neg, neg_ref, n_runtime);

        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        // SERVE SOLO PER MCYCLE:
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_before_seal);      // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA
        profile_SEAL_neg_mod(a, neg_seal, &q, n_runtime);
        //asm volatile("" ::: "memory"); // BARRIERA
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal);             // LETTURA CSR
        //asm volatile("" ::: "memory"); // BARRIERA        
        // Verifico che neg e neg_seal siano uguali (per sicurezza)
        //compare_vecs(neg, neg_seal, n_runtime);



        
        //printf("TEST:%d - SEAL            CYCLES:%d\n", testnum, cycles_seal - cycles_before_seal);
        //printf("TEST:%d - CVE2            CYCLES:%d\n", testnum, cycles_cve2 - cycles_before_cve2);
        //printf("TEST:%d - CVE2 (vsubvx)   CYCLES:%d\n", testnum, cycles_cve2_subvx - cycles_before_cve2_subvx);
        //printf("TEST:%d - CVE2 (asm-vset) CYCLES:%d\n", testnum, cycles_cve2_subvx_asm_vset - cycles_before_cve2_subvx_asm_vset);
        //printf("TEST:%d - CVE2 (asm-4lmul)CYCLES:%d\n", testnum, cycles_cve2_subvx_4lmul - cycles_before_cve2_subvx_4lmul);  
    }
    */
    
    

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a         = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *neg       = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *neg_ref   = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *neg_seal  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        generate_vec(a, neg_ref, n_sym_runtime, 5);
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);            // LETTURA CSR
        vicuna_neg_mod(neg, a, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);             // LETTURA CSR
        compare_vecs(neg, neg_ref, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_m4_before);         // LETTURA CSR
        vicuna_neg_mod_4mul(neg, a, MOD_Q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_m4_after);          // LETTURA CSR
        compare_vecs(neg, neg_ref, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_before_seal);              // LETTURA CSR
        profile_SEAL_neg_mod(a, neg_seal, &q, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal);                     // LETTURA CSR
        
        printf("%d %d %d\n", cycles_seal - cycles_before_seal, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_m4_after - cycles_vicuna_m4_before);
        free(a);
        free(neg);
        free(neg_ref);
        free(neg_seal);
    }   
    

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(neg);
    free(neg_ref);
    free(neg_seal);
    */

    return EXIT_SUCCESS;
}
