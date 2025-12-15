#include <stdio.h>
#include <stdlib.h>
#include "x-heep.h"
#include "csr.h"

int main(int argc, char *argv[])
{
    int a, b, sum, mul;
    unsigned int cycl_start;
    unsigned int cycl_init, cycl_print, cycl_add, cycl_mul;
    
    //enable mcycle csr:
    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);
    CSR_WRITE(CSR_REG_MCYCLE, 0);


    // leggo valore di partenza di performance counter:
    CSR_READ(CSR_REG_MCYCLE, &cycl_start);

    a = 5;
    b = 10;
    CSR_READ(CSR_REG_MCYCLE, &cycl_init);

    CSR_SET_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);   // disable mcycle csr per non contare le operazioni di printf
    printf("hello world!\n");
    CSR_READ(CSR_REG_MCYCLE, &cycl_print);
    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1); // enable mcycle csr per riprendere a contare

    sum = a + b;
    CSR_READ(CSR_REG_MCYCLE, &cycl_add);

    mul = a * b;
    CSR_READ(CSR_REG_MCYCLE, &cycl_mul);
    
    printf("VALUE OF PERFORMANCE COUNTER TO SEE IF DISABLE MYCICLE WORKS:\n\r");
    printf("Start          : %d\n\r", cycl_start);
    printf("After init     : %d\n\r", cycl_init);
    printf("After print    : %d\n\r", cycl_print);
    printf("After addition : %d\n\r", cycl_add);
    printf("After multiply : %d\n\r", cycl_mul);

    printf("TOTAL CYCLES: %d\n\r", cycl_mul - cycl_start);
    printf("Cycles Initialization: %d\n\r", cycl_init - cycl_start);
    printf("Cycles print         : %d\n\r", cycl_print - cycl_init);
    printf("Cycles addition      : %d\n\r", cycl_add - cycl_print);
    printf("Cycles multiplication: %d\n\r", cycl_mul - cycl_add);
    return EXIT_SUCCESS;
}
