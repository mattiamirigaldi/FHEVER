#ifndef GLOBALS_PERF_COUNTER_H
#define GLOBALS_PERF_COUNTER_H

#include <stdint.h>

// RICK: GLOBAL VARIABLES FOR PERFORMANCE COUNTER:
extern unsigned long cycl_test;                                                                     // RICK: variabile globale che tiene conto del test in esecuzione (da 0 a 8)
extern unsigned int cycl_ckks_encode_base_START[9], cycl_ckks_encode_base_END[9];                   // RICK: vettore perchè uno per ogni testnum
extern unsigned int cycl_ckks_sym_init_START[9], cycl_ckks_sym_init_END[9];
extern unsigned int cycl_ckks_encode_encrypt_sym_START[9*3], cycl_ckks_encode_encrypt_sym_END[9*3]; // RICK: 9*3 perchè faccio 9 test ed in ognuno su 3 moduli

extern unsigned int cycl_generate_conj_vals_START[9], cycl_generate_conj_vals_END[9];               // RICK: inside ckks_encode_base
extern unsigned int cycl_ifft_inpl_START[9], cycl_ifft_inpl_END[9];                                 // RICK: inside ckks_encode_base
extern unsigned int cycl_generate_conj_vals_int_START[9], cycl_generate_conj_vals_int_END[9];       // RICK: inside ckks_encode_base

extern unsigned long cycl_mod;                                                                      // RICK: variabile globale che tiene conto del modulo in esecuzione (da 0 a 2)
extern unsigned int cycl_SYM_sample_poly_uniform_START[9*3],            cycl_SYM_sample_poly_uniform_END[9*3];          // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_expand_poly_ternary_START[9*3],            cycl_SYM_expand_poly_ternary_END[9*3];          // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_ntt_roots_initialize_START[9*3],           cycl_SYM_ntt_roots_initialize_END[9*3];         // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_ntt_inpl_START[9*3],                       cycl_SYM_ntt_inpl_END[9*3];                     // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_poly_mult_mod_ntt_form_inpl_START[9*3],    cycl_SYM_poly_mult_mod_ntt_form_inpl_END[9*3];  // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_poly_neg_mod_inpl_START[9*3],              cycl_SYM_poly_neg_mod_inpl_END[9*3];            // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_reduce_set_START[9*3],                     cycl_SYM_reduce_set_END[9*3];                   // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_ntt_inpl_2_START[9*3],                     cycl_SYM_ntt_inpl_2_END[9*3];                   // RICK: inside ckks_encode_encrypt_sym
extern unsigned int cycl_SYM_poly_add_mod_inpl_START[9*3],              cycl_SYM_poly_add_mod_inpl_END[9*3];            // RICK: inside ckks_encode_encrypt_sym

#endif // GLOBALS_PERF_COUNTER_H