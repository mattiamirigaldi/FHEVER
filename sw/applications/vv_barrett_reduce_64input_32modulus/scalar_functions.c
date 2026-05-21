#include "kernels.h"
#include "../../SEAL_embedded/lib/modulus.h"        // per struct Modulus

__attribute__((noinline)) void wrap_SEAL_barrett_reduce_64input(const uint32_t *input_0, const uint32_t *input_1, uint32_t *bar_res_seal, const Modulus *modulus, int n) {
    uint32_t input[2];
    for(int i = 0; i < n; i++) {
            input[0] = input_0[i];
            input[1] = input_1[i];
            bar_res_seal[i] = wrap_barrett_reduce_64input_32modulus(input, modulus);
    }
    return;
}


__attribute__((noinline)) uint32_t wrap_barrett_reduce_64input_32modulus(const uint32_t *input, const Modulus *modulus)
{
    const uint32_t *const_ratio = modulus->const_ratio;

    // -- The following code is essentially multiplying input (128-bit)
    //    with modulus->const_ratio (63-bit--> ~64 bits), but is optimized
    //    to only calculate the highest word of the 192-bit result since
    //    it is equivalent to the reduced result.
    //    (hw = high_word, lw = low_word)

    // -- Round 1
    uint32_t right_hw = wrap_mul_uint32_high(input[0], const_ratio[0]);

    uint32_t middle_temp[2];
    wrap_mul_uint32_wide(input[0], const_ratio[1], middle_temp);
    uint32_t middle_lw;
    uint32_t middle_lw_carry = wrap_add_uint32(right_hw, middle_temp[0], &middle_lw);
    uint32_t middle_hw       = middle_temp[1] + middle_lw_carry;

    // -- Round 2
    uint32_t middle2_temp[2];
    wrap_mul_uint32_wide(input[1], const_ratio[0], middle2_temp);
    uint32_t middle2_lw;
    uint32_t middle2_lw_carry = wrap_add_uint32(middle_lw, middle2_temp[0], &middle2_lw);
    uint32_t middle2_hw       = middle2_temp[1] + middle2_lw_carry;  // We don't need the carry

    uint32_t tmp = input[1] * const_ratio[1] + middle_hw + middle2_hw;

    // -- Barrett subtraction
    tmp = input[0] - tmp * modulus->value;
    return wrap_shift_result(tmp, modulus->value);
}



__attribute__((noinline)) uint32_t wrap_mul_uint32_high(uint32_t op1, uint32_t op2)
{
    uint32_t res[2];
    wrap_mul_uint32_wide(op1, op2, res);
    return res[1];
}




__attribute__((noinline)) void wrap_mul_uint32_wide(uint32_t op1, uint32_t op2, uint32_t *res)
{
#ifdef SE_USE_ASM_ARITH
    __asm("UMULL %0, %1, %2, %3" : "=r"(res[0]), "=r"(res[1]) : "r"(op1), "r"(op2));
#else
    uint64_t res_temp = (uint64_t)op1 * (uint64_t)op2;
    res[0]            = (uint32_t)(res_temp & 0xFFFFFFFF);
    res[1]            = (uint32_t)((res_temp >> 32) & 0xFFFFFFFF);
#endif
}




__attribute__((noinline)) uint8_t wrap_add_uint32(uint32_t op1, uint32_t op2, uint32_t *res)
{
    *res = op1 + op2;
    return (uint8_t)(*res < op1);
}



__attribute__((noinline)) ZZ wrap_shift_result(ZZ input, ZZ q)
{
    // -- If input is in [0, 2q) instead of [0, q), is_2q = 1 (case 1)
    //    Otherwise, is_2q = 0 (case 2)
    ZZsign is_2q = (ZZsign)(input >= q);

    // -- If case 1, mask = all 1s; if case 2, mask = all 0s;
    ZZ mask = (ZZ)(-is_2q);

    // -- Use mask to subtract q if necessary
    return (ZZ)(input) - (q & mask);
}