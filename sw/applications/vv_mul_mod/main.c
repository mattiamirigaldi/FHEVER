#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>
#include "csr.h"
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

#include "kernels.h"


// VALORI COPIATI DAL FILE: SEAL_EMEBEDDED >> lib >> modulus.c 
static const uint32_t MOD_Q = 134012929; // MOD_Q = 134.012.929 (modulo primo)
static const uint32_t CONST_RATIO_0 = 0x20;
static const uint32_t CONST_RATIO_1 = 0xc84dfe5;
static const uint32_t MAX_ZZ = 0xFFFFFFFF;


// TEST CASE 8 VALORI COPIATI DAL FILE:  APPLICATIONS >> SEAL_embedded >> modulo_test.c
void generate_vecs_barrett(uint32_t *input_0, uint32_t *input_1, int n, int testnum) {
    switch (testnum) {
        case 0: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = 0;
            }
            break;
        case 1: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = 1;
            }
            break;
        case 2: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = MOD_Q-1;
            }
            break;
        case 3: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = MOD_Q << 1;             
            }
            break;
        case 4: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = MOD_Q << 2;                
            }
            break;
        case 5: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0;
                input_0[i] = MAX_ZZ;                
            }
            break;
        case 6: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0x33345624;
                input_0[i] = 0x47193658;  
            }
            break;
        case 7: 
            for(int i = 0; i < n; i++) {
                input_1[i] = MAX_ZZ;
                input_0[i] = MAX_ZZ;  
            }
            break;
        case 8: 
            for(int i = 0; i < n; i++) {
                input_1[i] = 0x38573475;
                input_0[i] = 0x83748563;  
            }
            break;
        default: break;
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
    Modulus modulus;
    modulus.value = MOD_Q;
    modulus.const_ratio[0] = CONST_RATIO_0;
    modulus.const_ratio[1] = CONST_RATIO_1;

    /*
    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a              = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b              = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *prod_mod       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *prod_mod_seal  = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint8_t  *differences    = (uint8_t *)  malloc(N * sizeof(uint8_t)); 
    */

    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_vmv_before, cycles_cve2_vmv_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    uint32_t cycles_vicuna_before, cycles_vicuna_after;
    uint32_t cycles_vicuna_4mul_before, cycles_vicuna_4mul_after;

    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || prod_mod == NULL || prod_mod_seal == NULL || differences == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 9; testnum ++){ 
        //printf("---------- Test %d, N = %d----------\n", testnum, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs_barrett(a, b, n_runtime, testnum);


        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        profile_SEAL_mul_mod(a, b, prod_mod_seal, &modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_mod(prod_mod, a, b, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(prod_mod, prod_mod_seal, n_runtime);
        

        
        //CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_vmv_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        //cve2_mul_mod_vmv(prod_mod, a, b, modulus, n_runtime);
        //CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_vmv_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        //compare_vecs(prod_mod, prod_mod_seal, n_runtime);
        
        
        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_mul_mod_4mul(prod_mod, a, b, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(prod_mod, prod_mod_seal, n_runtime);
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_mul_mod(prod_mod, a, b, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(prod_mod, prod_mod_seal, n_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);          // LETTURA CSR
        vicuna_mul_mod_4mul(prod_mod, a, b, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);           // LETTURA CSR
        compare_vecs(prod_mod, prod_mod_seal, n_runtime);

        //printf("TEST:%d - SEAL            CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - CVE2 (1mul)     CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        //printf("TEST:%d - CVE2 (1mul vmv) CYCLES:%d\n", testnum, cycles_cve2_vmv_after - cycles_cve2_vmv_before);
        //printf("TEST:%d - CVE2 (4mul)     CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
    }
    */

    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *a              = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *b              = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *prod_mod       = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *prod_mod_seal  = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint8_t  *differences    = (uint8_t *)  malloc(n_sym_runtime * sizeof(uint8_t)); 
        generate_vecs_barrett(a, b, n_sym_runtime, 8);

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_mul_mod(a, b, prod_mod_seal, &modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_mul_mod(prod_mod, a, b, modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(prod_mod, prod_mod_seal, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);          // LETTURA CSR
        vicuna_mul_mod_4mul(prod_mod, a, b, modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);           // LETTURA CSR
        compare_vecs(prod_mod, prod_mod_seal, n_sym_runtime);

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_4mul_after - cycles_vicuna_4mul_before);
        free(a);
        free(b);
        free(prod_mod);
        free(prod_mod_seal);
        free(differences);
    }
    

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);
    free(prod_mod);
    free(prod_mod_seal);
    free(differences);
    */

    return EXIT_SUCCESS;
}
