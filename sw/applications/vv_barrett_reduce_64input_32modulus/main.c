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


// VALORI COPIATI DAL FILE:  APPLICATIONS >> SEAL_embedded >> modulo_test.c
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
    uint32_t *input_0      = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *input_1      = (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *bar_res      = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *bar_res_seal = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint8_t  *differences  = (uint8_t *)  malloc(N * sizeof(uint8_t)); 
    */

    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_vmv_before, cycles_cve2_vmv_after;
    uint32_t cycles_cve2_4mul_before, cycles_cve2_4mul_after;
    uint32_t cycles_cve2_shift_before, cycles_cve2_shift_after;
    uint32_t cycles_seal_wrap_before, cycles_seal_wrap_after;
    uint32_t cycles_vicuna_before, cycles_vicuna_after;
    uint32_t cycles_vicuna_4mul_before, cycles_vicuna_4mul_after;


    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (input_0 == NULL || input_1 == NULL || bar_res == NULL || bar_res_seal == NULL || differences == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */


    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    /*
    // TEST
    volatile int n_runtime = N;
    for (int testnum = 0; testnum < 8; testnum ++){ 
        //printf("---------- Test %d, N = %d----------\n", testnum, N);

        // Genero i vettori di input ed il risultato atteso:
        generate_vecs_barrett(input_0, input_1, n_runtime, testnum);


        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        profile_SEAL_barrett_reduce_64input(input_0, input_1, bar_res_seal, &modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_wrap_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        wrap_SEAL_barrett_reduce_64input(input_0, input_1, bar_res_seal, &modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_wrap_after);          // LETTURA CSR
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_barrett_reduce_64input_32modulus(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        //compare_vecs(bar_res, bar_res_seal, n_runtime);
        //compare_vecs_bool(bar_res, bar_res_seal, differences, n_runtime);
        

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_vmv_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_barrett_reduce_64input_32modulus_vmv(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_vmv_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(bar_res, bar_res_seal, n_runtime);
        compare_vecs_bool(bar_res, bar_res_seal, differences, n_runtime);
        

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_shift_before);          // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_barrett_reduce_64input_32modulus_shift(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_shift_after);           // LETTURA CSR
        // Verifico che il risultato sia corretto:
        compare_vecs(bar_res, bar_res_seal, n_runtime);
        compare_vecs_bool(bar_res, bar_res_seal, differences, n_runtime);
        

        
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_before);     // LETTURA CSR
        // Chiamo la funzione da testare:
        cve2_barrett_reduce_64input_32modulus_4mul(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_4mul_after);      // LETTURA CSR
        // Verifico che il risultato sia corretto:
        //compare_vecs(bar_res, bar_res_seal, n_runtime);
        

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_barrett_reduce_64input_32modulus(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(bar_res, bar_res_seal, n_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_barrett_reduce_64input_32modulus_4mul(bar_res, input_0, input_1, modulus, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(bar_res, bar_res_seal, n_runtime);


        //printf("TEST:%d - SEAL         CYCLES:%d\n", testnum, cycles_seal_after - cycles_seal_before);
        //printf("TEST:%d - SEAL (wrap)  CYCLES:%d\n", testnum, cycles_seal_wrap_after - cycles_seal_wrap_before);
        //printf("TEST:%d - CVE2 (1mul)  CYCLES:%d\n", testnum, cycles_cve2_after - cycles_cve2_before);
        // printf("TEST:%d - CVE2 (shift) CYCLES:%d\n", testnum, cycles_cve2_shift_after - cycles_cve2_shift_before);
        // printf("TEST:%d - CVE2 (vmv)  CYCLES:%d\n", testnum, cycles_cve2_vmv_after - cycles_cve2_vmv_before);
        //printf("TEST:%d - CVE2 (4mul)  CYCLES:%d\n", testnum, cycles_cve2_4mul_after - cycles_cve2_4mul_before);
        
        // Profilo singolarmente ogni round: (CR READ SONO NELLA FUNZIONE CON RELATIVE PRINT)
        //profile_SEAL_barrett_reduce_64input_3round(input_0, input_1, bar_res_seal, &modulus, n_runtime);
        //cve2_barrett_reduce_64input_32modulus_3round(bar_res, input_0, input_1, modulus, n_runtime);
    }
    */  


    
    // SYM VICUNA: cve32e40x
    volatile int n_sym[4] = {128, 1024, 2048, 4096};
    for(int i=0; i<4; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint32_t *input_0      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *input_1      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *bar_res      = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *bar_res_seal = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint8_t  *differences  = (uint8_t *)  malloc(n_sym_runtime * sizeof(uint8_t)); 
        generate_vecs_barrett(input_0, input_1, n_sym_runtime, 7);

        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        profile_SEAL_barrett_reduce_64input(input_0, input_1, bar_res_seal, &modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_before);          // LETTURA CSR
        vicuna_barrett_reduce_64input_32modulus(bar_res, input_0, input_1, modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_after);           // LETTURA CSR
        compare_vecs(bar_res, bar_res_seal, n_sym_runtime);

        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_before);          // LETTURA CSR
        vicuna_barrett_reduce_64input_32modulus_4mul(bar_res, input_0, input_1, modulus, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_4mul_after);           // LETTURA CSR
        compare_vecs(bar_res, bar_res_seal, n_sym_runtime);

        printf("%d %d %d\n", cycles_seal_after - cycles_seal_before, cycles_vicuna_after - cycles_vicuna_before, cycles_vicuna_4mul_after - cycles_vicuna_4mul_before);
        free(input_0);
        free(input_1);
        free(bar_res);
        free(bar_res_seal);
        free(differences);
    }
         
     
    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(input_0);
    free(input_1);
    free(bar_res);
    free(bar_res_seal);
    free(differences);
    */

    return EXIT_SUCCESS;
}
