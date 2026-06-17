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
                input[i] = ( MOD_Q-1 ) - i; // random   // devo usare MOD_Q -1 perchè shoup vuole input < MOD_Q
                //input[i] = i;             // random   // funziona anche questo test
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
            printf("%d: %"PRIu32" %" PRIu32 "\n", i, a[i], a_ref[i]);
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
    
    


    uint32_t *x             = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *y             = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *tmp           = (uint32_t *) malloc(N * sizeof(uint32_t));
    
    uint32_t *y_seal          = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *y_cve2_m1       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *y_cve2_store_m1 = (uint32_t *) malloc(N * sizeof(uint32_t));
    */
    /*
    uint32_t *y_seal_3round = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *y_cve2_mul_m1_3round = (uint32_t *) malloc(N * sizeof(uint32_t));
    */   

    /*
    uint32_t *ntt_roots_shoup       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *tmp2           = (uint32_t *) malloc(N * sizeof(uint32_t));
    */

    /* USATI PER DEBUG MULSHOUP (per capire in quale stage sbagliasse):
    uint32_t *y_cve2_shoup          = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageA       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageB       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageC       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageA_shoup = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageB_shoup = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageC_shoup = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *out_v           = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_wshoup      = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_qhat        = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_y1          = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_y2          = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    */
    
    //uint32_t *y_cve2_shoup_cve2    = (uint32_t *) malloc(N * sizeof(uint32_t));
    
    /* USATI PER DEBUG MULSHOUP (per capire in quale stage sbagliasse):
    uint32_t *outStageA_cve2       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageB_cve2       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageC_cve2       = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageA_shoup_cve2 = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageB_shoup_cve2 = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *outStageC_shoup_cve2 = (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *out_v_cve2           = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_wshoup_cve2      = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_qhat_cve2        = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_y1_cve2          = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    uint32_t *out_y2_cve2          = (uint32_t *) malloc(3*N * sizeof(uint32_t));
    */
    

    // ALLOCAZIONE VARIABILI PER CYCLES:
    uint32_t cycles_seal_before, cycles_seal_after;
    uint32_t cycles_kl_before, cycles_kl_after;
    uint32_t cycles_kl_seal_before, cycles_kl_seal_after;
    uint32_t cycles_cve2_before, cycles_cve2_after;
    uint32_t cycles_cve2_store_before, cycles_cve2_store_after;
    uint32_t cycles_cve2_shoup_before, cycles_cve2_shoup_after;
    uint32_t cycles_vicuna_before, cycles_vicuna_after;

    uint32_t vec_cycles_mul[23+1];
    uint32_t vec_cycles_scalare[23+1];

    uint32_t cycles_vicuna_shoup_before, cycles_vicuna_shoup_after;
    uint32_t cycles_vicuna_shoup_4mul_before, cycles_vicuna_shoup_4mul_after;

    /*
    // PER TEST VMULHU.VV:
    uint32_t *fatt1    = (uint32_t *) malloc(4 * sizeof(uint32_t));
    uint32_t *fatt2    = (uint32_t *) malloc(4 * sizeof(uint32_t));
    uint32_t *prod_ref = (uint32_t *) malloc(4 * sizeof(uint32_t));
    uint32_t *prod_obt = (uint32_t *) malloc(4 * sizeof(uint32_t));
    */


    /*
    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (index_map == NULL || ntt_roots == NULL || input == NULL || vec_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (x == NULL || y == NULL || tmp == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (y_seal == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (y_cve2_m1 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (y_cve2_store_m1 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    /*if (y_seal_3round == NULL || vec_cycles_scalare == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (y_cve2_mul_m1_3round == NULL || vec_cycles_mul == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }*/
    /*
    if (y_cve2_shoup_cve2 == NULL || ntt_roots_shoup == NULL || tmp2 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    */
    /* PER DEBUG MULSHOUP:
    if (outStageA == NULL || outStageB == NULL || outStageC == NULL || outStageA_shoup == NULL || outStageB_shoup == NULL || outStageC_shoup == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (out_qhat == NULL || out_y1 == NULL || out_y2 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (outStageA_shoup_cve2 == NULL || outStageB_shoup_cve2 == NULL || outStageC_shoup_cve2 == NULL || outStageA_shoup_cve2 == NULL || outStageB_shoup_cve2 == NULL || outStageC_shoup_cve2 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (out_qhat_cve2 == NULL || out_y1_cve2 == NULL || out_y2_cve2 == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    if (out_v == NULL || out_v_cve2 == NULL || out_wshoup == NULL || out_wshoup_cve2== NULL){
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
    generate_omegaTable_shoup_u32(ntt_roots, ntt_roots_shoup, n_runtime, &parms);
    uint32_t q = parms.curr_modulus->value;
    */

    /*
    for (int testnum = 0; testnum < 8; testnum ++){                                     
        //printf("---------- Test %d, N = %d----------\n", testnum, N);                 

        // Genero i vettori di input:
        generate_vecs(input, n_runtime, testnum);
        
                                                                                    
        // NTT COOLEY TUKEY SEAL:       
        // Copio "input" in "vec_seal":
        copy_vec(input, vec_seal, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_before);          // LETTURA CSR
        // Uso l'equivalente SEAL Embedded function (che riceve però scalari)
        profile_SEAL_ntt_inpl(&parms, ntt_roots, vec_seal);
        CSR_READ(CSR_REG_MCYCLE, &cycles_seal_after);          // LETTURA CSR
        

        
        // NTT KORN LAMBIOTTE SCALARE:
        // Copio "input" in "x":
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_before);
        ntt_korn_lambiotte(x, y, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, q);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_after);
        

                                                                                      
        // NTT KORN LAMBIOTTE SCALARE CON SOTTOFUNZIONI SEAL:
        // Copio "input" in "x":
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_seal_before);
        ntt_korn_lambiotte_seal(x, y_seal, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, parms.curr_modulus);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_seal_after);
        //compare_vecs(y_seal, y, n_runtime);
        //compare_vecs(y_seal, vec_seal, n_runtime);
        




        //////////////////////
        ////      M1      ////
        //////////////////////                                                                                     
        
        // NTT KORN LAMBIOTTE VETTORIALE:       aspettare vsse32.v
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);
        cve2_ntt_korn_lambiotte_mul_mod(x, y_cve2_m1, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);
        // ATTENZIONE: prova a fare confronto usando X e non Y (perchè fa swap nella ntt kl)
        compare_vecs(y, y_cve2_m1, n_runtime);
        

        
                                                                                    
        // NTT KORN LAMBIOTTE VETTORIALE:       aspettare vsse32.v
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_store_before);
        cve2_ntt_korn_lambiotte_store(x, y_cve2_store_m1, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_store_after);
        // ATTENZIONE: prova a fare confronto usando X e non Y (perchè fa swap nella ntt kl)
        compare_vecs(y, y_cve2_store_m1, n_runtime);
        

                                                                                      
        // NTT KORN LAMBIOTTE VETTORIALE:       aspettare vsse32.v
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_shoup_before);
        cve2_ntt_korn_lambiotte_shoup(x, y_cve2_shoup_cve2, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_shoup_after);
        // ATTENZIONE: prova a fare confronto usando X e non Y (perchè fa swap nella ntt kl)
        compare_vecs(y, y_cve2_shoup_cve2, n_runtime);
        

        // ASPETTARE CHE STRIDED STORE VETTORIALE SIA PRONTA:
        // Copio "input" in "x":
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_before);
        cve2_ntt_korn_lambiotte(x, y_cve2_m1, tmp, n_runtime, VECTOR_LENGTH, omegaTable_kl, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_cve2_after);
        // ATTENZIONE: prova a fare confronto usando X e non Y (perchè fa swap nella ntt kl)
        compare_vecs(y, y_cve2_m1, n_runtime);
        compare_vecs(x, x, n_runtime);
               

        // NTT KORN LAMBIOTTE VETTORIALE:       usa vsse32.v
        copy_vec(input, x, n_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_before);
        vicuna_ntt_korn_lambiotte_shoup(x, y_cve2_shoup_cve2, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_after);
        compare_vecs(y_seal, y_cve2_shoup_cve2, n_runtime);

        ////////////////////////////////
        ////      M1 - 3 ROUND      ////
        ////////////////////////////////
        
        ntt_korn_lambiotte_seal_3round(x, y_seal_3round, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, parms.curr_modulus, vec_cycles_scalare);
        cve2_ntt_korn_lambiotte_mul_mod_3round(x, y_cve2_mul_m1_3round, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, &parms, vec_cycles_mul);
        

    
        
        

        // USATO PER CAPIRE DOVE MULSHOUP SBAGLIAVA
        ////////////////////////////////
        ////      M1 - 3 OUTPUT     ////
        ////////////////////////////////                                                                       
        if(testnum == 7){
            ntt_korn_lambiotte_seal_3output(x, y_seal, tmp, n_runtime, VECTOR_LENGTH, ntt_roots, parms.curr_modulus, outStageA, outStageB, outStageC);                
            ntt_korn_lambiotte_shoup_3output(x, y_cve2_shoup, tmp2, n_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, parms.curr_modulus, outStageA_shoup, outStageB_shoup, outStageC_shoup, out_v, out_wshoup, out_qhat, out_y1, out_y2);
            for(int i=0; i<n_runtime; i++){
                if(outStageA[i] != outStageA_shoup[i]){
                    printf("ERRORE STAGE A i = %d: mulmod=%u shoup=%u \n", i, outStageA[i], outStageA_shoup[i]);
                    break;
                }
                if(outStageB[i] != outStageB_shoup[i]){
                    printf("ERRORE STAGE B i = %d: mulmod=%u shoup=%u \n", i, outStageB[i], outStageB_shoup[i]);
                    break;
                }
                if(outStageC[i] != outStageC_shoup[i]){
                    printf("ERRORE STAGE C i = %d: mulmod=%u shoup=%u \n", i, outStageC[i], outStageC_shoup[i]);
                    break;
                }
            }
            
            
            
            cve2_ntt_korn_lambiotte_shoup_3output(x, y_cve2_shoup_cve2, tmp2, n_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, &parms, outStageA_shoup_cve2, outStageB_shoup_cve2, outStageC_shoup_cve2, out_v_cve2, out_wshoup_cve2, out_qhat_cve2, out_y1_cve2, out_y2_cve2); 
            for(int i=0; i<3*n_runtime; i++){
                if(out_v[i] != out_v_cve2[i]){
                    printf("ERRORE V i = %d: scalare=%u cve2=%u \n", i, out_v[i], out_v_cve2[i]);
                    break;
                }
                if(out_wshoup[i] != out_wshoup_cve2[i]){
                    printf("ERRORE Wshoup i = %d: scalare=%u cve2=%u \n", i, out_wshoup[i], out_wshoup_cve2[i]);
                    break;
                }
                if(out_qhat[i] != out_qhat_cve2[i]){
                    printf("ERRORE QHAT i = %d: scalare=%u cve2=%u \n", i, out_qhat[i], out_qhat_cve2[i]);
                    printf(" -> v_scalare = %u      w_shoup_scal = %u \n", out_v[i],      out_wshoup[i]);
                    printf(" -> v_cve2 = %u         w_shoup_cve2 = %u \n", out_v_cve2[i], out_wshoup_cve2[i]);
                    break;
                }
                if(out_y1[i] != out_y1_cve2[i]){
                    printf("ERRORE Y1 i = %d: scalare=%u cve2=%u \n", i, out_y1[i], out_y1_cve2[i]);
                    break;
                }
                if(out_y2[i] != out_y2_cve2[i]){
                    printf("ERRORE Y2 i = %d: scalare=%u cve2=%u \n", i, out_y2[i], out_y2_cve2[i]);
                    break;
                }
            }
        }
        
        


        /////////////////////////////////
        ////      SHOUP SCALARE      ////
        /////////////////////////////////
        //Modulus *mod = &parms->curr_modulus;
        
        for(int index=0; index < n_runtime; index++){
            uint32_t w = ntt_roots[index];
            uint32_t w_shoup = ntt_roots_shoup[index];

            for(int i=0; i < n_runtime; i++){
                uint32_t out1 = mul_mod(x[i], w, parms.curr_modulus);
                uint32_t out2 = mul_mod_shoup_scalare(x[i], w, w_shoup, MOD_Q);
                if(out1 != out2){
                    printf("Errore indice %d con root %u: mulmod=%u shoup=%u", i, w, out1, out2);
                }
            }
        }
        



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
        



                                                                                   
        printf("TEST:%d - CL SCALARE                        CYCLES:%d\n", testnum, cycles_seal_after               - cycles_seal_before);
        printf("TEST:%d - KL SCALARE (funz mie)             CYCLES:%d\n", testnum, cycles_kl_after                 - cycles_kl_before);
        printf("TEST:%d - KL SCALARE (funz SEAL)            CYCLES:%d\n", testnum, cycles_kl_seal_after            - cycles_kl_seal_before);
        printf(" - COPIA INPUT :%d\n", vec_cycles_scalare[1] - vec_cycles_scalare[0]);
        printf(" - STAGE A     :%d\n", vec_cycles_scalare[3] - vec_cycles_scalare[2]);
        printf(" - - butterfly       :%d\n", (vec_cycles_scalare[11] - vec_cycles_scalare[10])*VECTOR_LENGTH);
        printf(" - - strided store   :%d\n", (vec_cycles_scalare[13] - vec_cycles_scalare[12])*VECTOR_LENGTH);
        printf(" - STAGE B     :%d\n", vec_cycles_scalare[5] - vec_cycles_scalare[4]);
        printf(" - - roots           :%d\n", (vec_cycles_scalare[15] - vec_cycles_scalare[14])*VECTOR_LENGTH);
        printf(" - - butterfly       :%d\n", (vec_cycles_scalare[17] - vec_cycles_scalare[16])*VECTOR_LENGTH);
        printf(" - - strided store   :%d\n", (vec_cycles_scalare[19] - vec_cycles_scalare[18])*VECTOR_LENGTH);
        printf(" - STAGE C     :%d\n", vec_cycles_scalare[7] - vec_cycles_scalare[6]);
        printf(" - - root + butterfly:%d\n", (vec_cycles_scalare[21] - vec_cycles_scalare[20])*VECTOR_LENGTH);
        printf(" - - strided store   :%d\n", (vec_cycles_scalare[23] - vec_cycles_scalare[22])*VECTOR_LENGTH);
        printf(" - COPIA OUTPUT:%d\n", vec_cycles_scalare[9] - vec_cycles_scalare[8]);

        printf("TEST:%d - KL CVE2 STORE e MUL SCALARE (m1)  CYCLES:%d\n", testnum, cycles_cve2_after               - cycles_cve2_before);
        printf(" - COPIA INPUT :%d\n", vec_cycles_mul[1] - vec_cycles_mul[0]);
        printf(" - STAGE A     :%d\n", vec_cycles_mul[3] - vec_cycles_mul[2]);
        printf(" - - butterfly       :%d\n", vec_cycles_mul[11] - vec_cycles_mul[10]);
        printf(" - - strided store   :%d\n", vec_cycles_mul[13] - vec_cycles_mul[12]);
        printf(" - STAGE B     :%d\n", vec_cycles_mul[5] - vec_cycles_mul[4]);
        printf(" - - roots           :%d\n", vec_cycles_mul[15] - vec_cycles_mul[14]);
        printf(" - - butterfly       :%d\n", vec_cycles_mul[17] - vec_cycles_mul[16]);
        printf(" - - strided store   :%d\n", vec_cycles_mul[19] - vec_cycles_mul[18]);
        printf(" - STAGE C     :%d\n", vec_cycles_mul[7] - vec_cycles_mul[6]);
        printf(" - - root + butterfly:%d\n", vec_cycles_mul[21] - vec_cycles_mul[20]);
        printf(" - - strided store   :%d\n", vec_cycles_mul[23] - vec_cycles_mul[22]);
        printf(" - COPIA OUTPUT:%d\n", vec_cycles_mul[9] - vec_cycles_mul[8]);
        printf("TEST:%d - KL CVE2 STORE         SCALARE (m1)  CYCLES:%d\n", testnum, cycles_cve2_store_after         - cycles_cve2_store_before);
        printf("TEST:%d - KL CVE2 SHOUP + STORE SCALARE (m1)  CYCLES:%d\n", testnum, cycles_cve2_shoup_after         - cycles_cve2_shoup_before);   
        
        //printf("TEST:%d - CVE2 (m4)      CYCLES:%d\n", testnum, cycles_cve2_4mul_after          - cycles_cve2_4mul_before);
    }
    */
    

    /*
    // TESTO SOLO VMULHU.VV:
    for(int i =0; i<4; i++){
        if(i % 2 == 0){
            fatt1[i]    = 2;
            fatt2[i]    = 3;
            prod_ref[i] = 0; //perchè 32msb
        }
        else{
            fatt1[i]    =   62062491;
            fatt2[i]    = 4285457617;  
            prod_ref[i] =   61925075; 
        }
    }
    
    //PRODOTTO SCALARE:
    uint32_t a = 62062491;
    uint32_t b = 4285457617;
    uint32_t c;
    asm volatile(
        "mulhu %[c], %[a], %[b]\n"
        : [c] "=r" (c)
        : [a] "r" (a), [b] "r" (b)
    );
    

    
    //PRODOTTO VETTORIALE:
    int n_rimanenti = 4;
    uint32_t *fatt1_ptr = fatt1;
    uint32_t *fatt2_ptr = fatt2;
    uint32_t *prod_obt_ptr = prod_obt;
    asm volatile(                               
        "1:\n"                                  
        "blez %[n_rimanenti], 2f\n"                                                  
        // SET VL:
        "vsetvli t0, %[n_rimanenti], e32, m1\n"         
        // LOAD:
        "vle32.v v1, 0(%[fatt1_ptr])\n"                         
        "vle32.v v2, 0(%[fatt2_ptr])\n"                         
        // ALGORITHM:
        "vmulhu.vv v3, v1, v2\n"
        // STORE:
        "vse32.v v3, 0(%[prod_obt_ptr])\n"             
        // AGGIORNAMENTO PUNTATORI:
        "sub %[n_rimanenti], %[n_rimanenti], t0\n"      // n_rim   = n_rim - t0   = n_rim - vl  
        "slli t1, t0, 2\n"                              // t1      = t0 * 4       = vl * 4     = # byte di 1 elemento uint32_t
        "add %[fatt1_ptr], %[fatt1_ptr], t1\n"          // a_ptr   = a_ptr   + vl              =  a_ptr è un puntatore a memoria quindi lo devo aggiornare usando il # di byte 
        "add %[fatt2_ptr], %[fatt2_ptr], t1\n"
        "add %[prod_obt_ptr], %[prod_obt_ptr], t1\n"    // prod_high_ptr = prod_high_ptr + vl
        // LOOP:
        "j 1b\n"                                        // salta alla label "1" (b = backward)
        "2:\n"                                          // etichetta (label) di fine loop
        
        : [n_rimanenti] "+r"(n_rimanenti), [fatt1_ptr] "+r"(fatt1_ptr), [fatt2_ptr] "+r"(fatt2_ptr), [prod_obt_ptr] "+r"(prod_obt_ptr)                                                     // list output operands 
        :  
        : "t0", "t1", "v1", "v2", "v3", "memory"
    );

    for(int i=0; i<4; i++){
        if(prod_obt[i] != prod_ref[i]){
            printf("%u\n", prod_obt[i]);
        }
        if(((i % 2) != 0) && (c != prod_ref[i])){
            printf("ERRORE SCAL:\n - refr=%u \n - scal=%u\n", prod_ref[i], c);
        }
    
    }
    printf("%u\n", c);
    */
    



      
    // SYM VICUNA: cve32e40x
    volatile int n_sym[3] = {1024, 2048, 4096};
    for(int i=0; i<3; i++){
        volatile int n_sym_runtime = n_sym[i];
        uint16_t *index_map         = (uint16_t *) malloc(n_sym_runtime * sizeof(uint16_t));   
        uint32_t *ntt_roots         = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *input             = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));   
        uint32_t *x                 = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *y                 = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *tmp               = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));  
        uint32_t *y_seal            = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *y_cve2_shoup_cve2 = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
        uint32_t *ntt_roots_shoup   = (uint32_t *) malloc(n_sym_runtime * sizeof(uint32_t));
    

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
        generate_omegaTable_shoup_u32(ntt_roots, ntt_roots_shoup, n_sym_runtime, &parms);
        uint32_t q = parms.curr_modulus->value;
        
        generate_vecs(input, n_sym_runtime, 7);

        copy_vec(input, x, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_seal_before);
        ntt_korn_lambiotte_seal(x, y_seal, tmp, n_sym_runtime, VECTOR_LENGTH, ntt_roots, parms.curr_modulus);
        CSR_READ(CSR_REG_MCYCLE, &cycles_kl_seal_after);
        
        
        copy_vec(input, x, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_before);
        vicuna_ntt_korn_lambiotte_shoup(x, y_cve2_shoup_cve2, tmp, n_sym_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_after);
        compare_vecs(y_seal, y_cve2_shoup_cve2, n_sym_runtime);
        

        // CON 4*VECTOR_LENGTH NON FUNZIONA PERCHE' VREG_W FISICO PER LOW-CONFIG-HW=4096 (128 elementi)
        // CON   VECTOR_LENGTH FUNZIONA
        copy_vec(input, x, n_sym_runtime);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_4mul_before);
        vicuna_ntt_korn_lambiotte_shoup_4mul(x, y_cve2_shoup_cve2, tmp, n_sym_runtime, VECTOR_LENGTH, ntt_roots, ntt_roots_shoup, &parms);
        CSR_READ(CSR_REG_MCYCLE, &cycles_vicuna_shoup_4mul_after);
        compare_vecs(y_seal, y_cve2_shoup_cve2, n_sym_runtime);

        printf("%d %d %d\n", cycles_kl_seal_after - cycles_kl_seal_before, cycles_vicuna_shoup_after - cycles_vicuna_shoup_before, cycles_vicuna_shoup_4mul_after - cycles_vicuna_shoup_4mul_before);
        free(index_map);
        free(ntt_roots);
        free(input);
        free(x);
        free(y);
        free(tmp);
        free(y_seal);
        free(y_cve2_shoup_cve2);
        free(ntt_roots_shoup);  
    }
    
    

    /*
    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(index_map);
    free(ntt_roots);
    free(input);
    free(vec_seal);
    free(x);
    free(y);
    free(tmp);
    free(y_seal);
    free(y_cve2_m1);
    free(y_cve2_store_m1);

    free(y_cve2_shoup_cve2);
    free(ntt_roots_shoup);
    free(tmp2);


    //free(y_seal_3round);
    //free(y_cve2_mul_m1_3round);
    
    
    //free(out_qhat);
    //free(out_y1);
    //free(out_y2);

    // TEST VMULHU.VV
    free(fatt1);
    free(fatt2);
    free(prod_ref);
    free(prod_obt);
    */
    return EXIT_SUCCESS;
}
