#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>


//#define N 10            // CASO 1: FUNZIONA
//#define N 1024        // CASO 2: FUNZIONA
#define N 4096        // CASO 3
//#define N 1030        // CASO 4: per testare caso in cui n non è multiplo di VLMAX




int main(int argc, char *argv[])
{

    // ALLOCAZIONE DINAMICA DEI VETTORI (che quindi vanno nel heap):
    uint32_t *a =       (uint32_t *) malloc(N * sizeof(uint32_t));   
    uint32_t *b =       (uint32_t *) malloc(N * sizeof(uint32_t));
    uint32_t *sum =     (uint32_t *) malloc(N * sizeof(uint32_t));     
    uint32_t *sum_ref = (uint32_t *) malloc(N * sizeof(uint32_t));


    // CONTROLLO CHE ALLOCAZIONE DINAMICA SIA ANDATA A BUON FINE:
    if (a == NULL || b == NULL || sum == NULL || sum_ref == NULL) {
        fprintf(stderr, "Errore nell'allocazione della memoria\n");
        return EXIT_FAILURE;
    }
    
    // GENERO INPUT E SOMMA ATTESA
    for(int i = 0; i < N; i++) {
        a[i] = 10;
        b[i] = 20;
        sum_ref[i] = 30;
    }


    // CALCOLO LA SOMMA:
    for(int i = 0; i < N; i++) {
        sum[i] = a[i] + b[i];
    }


    for(int i = 0; i < N; i++) {
        if( a[i] != 10 ) {
            printf("Errore su a alla posizione. %d\n", i);
            return EXIT_FAILURE;
        }
        if( b[i] != 20 ) {
            printf("Errore su b alla posizione. %d\n", i);
            return EXIT_FAILURE;
        }
        if( sum_ref[i] != 30 ) {
            printf("Errore su sum_ref alla posizione. %d\n", i);
            return EXIT_FAILURE;
        }
        if( sum[i] != 30 ) {
            printf("Errore su sum alla posizione. %d\n", i);
            return EXIT_FAILURE;
        }

    }

    

    

    // LIBERO LA MEMORIA ALLOCATA DINAMICAMENTE
    free(a);
    free(b);            
    free(sum);
    free(sum_ref);

    

    return EXIT_SUCCESS;
}
