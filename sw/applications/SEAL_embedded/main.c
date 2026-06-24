// Copyright (c) Microsoft Corporation. All rights reserved.
// Licensed under the MIT license.

/**
@file main.c

Note: While the tests can run back-to-back, on device it is best to run only one test at a time
(i.e., uncomment the test you want to run and uncomment all others before compiling.)
Note: Not all the tests may run on the devices since tests may consume much more memory than regular
API usage.
*/

#include "defines.h"

#ifndef SE_DISABLE_TESTING_CAPABILITY
#include "util_print.h"

#include "csr.h"

extern void test_add_uint(void);
extern void test_mult_uint(void);
extern void test_add_mod(void);
extern void test_neg_mod(void);
extern void test_mul_mod(void);
extern void test_sample_poly_uniform(size_t n);
extern void test_sample_poly_ternary(size_t n);
extern void test_sample_poly_ternary_small(size_t n);
extern void test_barrett_reduce(void);
extern void test_barrett_reduce_wide(void);
extern void test_poly_mult_ntt(size_t n, size_t nprimes);
extern void test_fft(size_t n);
extern void test_enc_zero_sym(size_t n, size_t nprimes);
extern void test_enc_zero_asym(size_t n, size_t nprimes);
extern void test_ckks_encode(size_t n);
extern void test_ckks_encode_encrypt_sym(size_t n, size_t nprimes);
extern void test_ckks_encode_encrypt_asym(size_t n, size_t nprimes);
extern void test_ckks_api_sym(void);
extern void test_ckks_api_asym(void);

extern int test_network_basic(void);
extern void test_network(void);

int main(void)
{
    // while(1)
    // {
    //     printf("Beginning tests...\n");
    // }
    //printf("Beginning tests...\n");                   // RICK
#ifdef SE_RAND_NRF5
    se_randomness_init();  // required for nrf
#endif

#ifdef SE_USE_MALLOC
    const size_t n =  1024, nprimes = 1;          // FUNZIONAAAAAAA sym
    //const size_t n =  2048, nprimes = 1;        // FAMOSO PROBLEMA NATIVO (dicembre) DI SEAL PER N 2048
    //const size_t n = 4096, nprimes = 3;
    // const size_t n =  8192, nprimes = 6;
    // const size_t n = 16384, nprimes = 13;
#else
    const size_t n       = SE_DEGREE_N;
    const size_t nprimes = SE_NPRIMES;
#endif

    CSR_CLEAR_BITS(CSR_REG_MCOUNTINHIBIT, 0x1);         // ENABLE MCYCLE CSR
    CSR_WRITE(CSR_REG_MCYCLE, 0);                       // RESET CONTATORE

    //test_sample_poly_uniform(n);          
    //test_sample_poly_ternary(n);          
    //test_sample_poly_ternary_small(n);  // Only useful when SE_USE_MALLOC is defined     

    //test_add_uint();              
    //test_mult_uint();             

    //test_barrett_reduce();        
    //test_barrett_reduce_wide();      

    //test_add_mod();               
    //test_neg_mod();              
    //test_mul_mod();              

    //// -- Note: This test sometimes takes a while to run
    ////    because it uses schoolbook multiplication
    //// -- Comment it out unless you need to test it
    //// test_poly_mult_ntt(n, nprimes);

    //test_fft(n);                  

    //test_enc_zero_sym(n, nprimes);                
    //test_enc_zero_asym(n, nprimes);               

    //test_ckks_encode(n);                               

    //// -- Main tests
    //test_ckks_encode_encrypt_sym(n, nprimes);    // FUNZIONA 1024
    test_ckks_encode_encrypt_asym(n, nprimes);    

    //// -- Run these tests to verify api
    //// -- Check the result with the adapter by writing output to a text file
    ////    and passing that to the adapter "verify ciphertexts" functionality
    //// test_ckks_api_sym();
    //// test_ckks_api_asym();

    //// test_network_basic();
    //// test_network();

    //printf("...done with all tests. All tests passed.\n");        // RICK
    printf("Y\n");

    exit(0);
}

#endif
