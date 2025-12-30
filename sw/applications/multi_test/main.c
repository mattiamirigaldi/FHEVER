#include <stdio.h>
#include <stdint.h>

#define VECTOR_LENGTH 4

int main() {
    // Test data arrays
    int32_t vec1[VECTOR_LENGTH]   = {1, 2, 3, 4};
    int32_t vec2[VECTOR_LENGTH]   = {5, 7, 7, 8};
    int32_t shift[VECTOR_LENGTH]  = {1, 1, 1, 1};  // for vector shift instructions
    int32_t result[VECTOR_LENGTH];
    int32_t reduction_result;
    int32_t scalar = 2;        // common scalar for arithmetic and logical scalar ops

    printf("Testing RISC-V Vector Instructions\n");

    // vadd.vv: Vector + Vector addition: result = vec1 + vec2
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"    // Set VL to VECTOR_LENGTH with e32 and m1
        "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
        "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
        "vadd.vv v0, v2, v4\n\t"         // v0 = vec1 + vec2
        "vse32.v v0, (%3)\n\t"           // Store result to memory
        :
        : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
        : "t0", "v0", "v2", "v4", "memory"
    );
    printf("vadd.vv: ");
    for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    printf("\n");

    // vadd.vx: Vector + Scalar addition: result = vec1 + scalar
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"
        "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
        "vadd.vx v0, v2, %2\n\t"         // v0 = vec1 + scalar
        "vse32.v v0, (%3)\n\t"
        :
        : "r"(VECTOR_LENGTH), "r"(vec1), "r"(scalar), "r"(result)
        : "t0", "v0", "v2", "memory"
    );
    printf("vadd.vx: ");
    for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    printf("\n");

    // vsub.vv: Vector - Vector subtraction: result = vec1 - vec2
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
    //    "vsub.vv v0, v2, v4\n\t"         // v0 = vec1 - vec2
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vsub.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vsub.vx: Vector - Scalar subtraction: result = vec2 - scalar
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec2 into v2
    //    "vsub.vx v0, v2, %2\n\t"         // v0 = vec2 - scalar
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec2), "r"(scalar), "r"(result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vsub.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vmul.vv: Vector * Vector multiplication: result = vec1 * vec2
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
    //    "vmul.vv v0, v2, v4\n\t"         // v0 = vec1 * vec2
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vmul.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vmul.vx: Vector * Scalar multiplication: result = vec1 * scalar
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vmul.vx v0, v2, %2\n\t"         // v0 = vec1 * scalar
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(scalar), "r"(result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vmul.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vand.vv: Bitwise AND (vector-vector): result = vec1 & vec2
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
    //    "vand.vv v0, v2, v4\n\t"         // v0 = vec1 & vec2
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vand.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vand.vx: Bitwise AND (vector-scalar): result = vec1 & scalar
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vand.vx v0, v2, %2\n\t"         // v0 = vec1 & scalar
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(scalar), "r"(result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vand.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vor.vv: Bitwise OR (vector-vector): result = vec1 | vec2
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
    //    "vor.vv v0, v2, v4\n\t"          // v0 = vec1 | vec2
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vor.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vor.vx: Bitwise OR (vector-scalar): result = vec1 | scalar
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vor.vx v0, v2, %2\n\t"          // v0 = vec1 | scalar
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(scalar), "r"(result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vor.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vsrl.vv: Logical shift right (vector-vector): result = vec1 >> shift
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load shift amounts into v4
    //    "vsrl.vv v0, v2, v4\n\t"         // v0 = vec1 >> shift (element-wise)
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(shift), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vsrl.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vsrl.vx: Logical shift right (vector-scalar): result = vec1 >> 1
    //{
    //    int32_t shift_scalar = 1;
    //    asm volatile (
    //        "vsetvli t0, %0, e32, m1\n\t"
    //        "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //        "vsrl.vx v0, v2, %2\n\t"         // v0 = vec1 >> shift_scalar
    //        "vse32.v v0, (%3)\n\t"
    //        :
    //        : "r"(VECTOR_LENGTH), "r"(vec1), "r"(shift_scalar), "r"(result)
    //        : "t0", "v0", "v2", "memory"
    //    );
    //}
    //printf("vsrl.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vsll.vv: Logical shift left (vector-vector): result = vec1 << shift
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load shift amounts into v4
    //    "vsll.vv v0, v2, v4\n\t"         // v0 = vec1 << shift (element-wise)
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(shift), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vsll.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vsll.vx: Logical shift left (vector-scalar): result = vec1 << 1
    //{
    //    int32_t shift_scalar = 1;
    //    asm volatile (
    //        "vsetvli t0, %0, e32, m1\n\t"
    //        "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //        "vsll.vx v0, v2, %2\n\t"         // v0 = vec1 << shift_scalar
    //        "vse32.v v0, (%3)\n\t"
    //        :
    //        : "r"(VECTOR_LENGTH), "r"(vec1), "r"(shift_scalar), "r"(result)
    //        : "t0", "v0", "v2", "memory"
    //    );
    //}
    //printf("vsll.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vxor.vv: Bitwise XOR (vector-vector): result = vec1 ^ vec2
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vle32.v v4, (%2)\n\t"           // Load vec2 into v4
    //    "vxor.vv v0, v2, v4\n\t"         // v0 = vec1 XOR vec2
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(vec2), "r"(result)
    //    : "t0", "v0", "v2", "v4", "memory"
    //);
    //printf("vxor.vv: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    //// vxor.vx: Bitwise XOR (vector-scalar): result = vec1 ^ scalar
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vle32.v v2, (%1)\n\t"           // Load vec1 into v2
    //    "vxor.vx v0, v2, %2\n\t"         // v0 = vec1 XOR scalar
    //    "vse32.v v0, (%3)\n\t"
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(scalar), "r"(result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vxor.vx: ");
    //for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
    //printf("\n");
//
    // vredsum.vs: Vector reduction sum: result = sum(vec1)
    // Note: The instruction requires a third operand (accumulator).
    //asm volatile (
    //    "vsetvli t0, %0, e32, m1\n\t"
    //    "vmv.v.i v0, 0\n\t"            // Initialize accumulator in v0 to 0
    //    "vle32.v v2, (%1)\n\t"         // Load vec1 into v2
    //    "vredsum.vs v0, v2, v0\n\t"     // v0 = 0 + sum(vec1)
    //    "vse32.v v0, (%2)\n\t"         // Store the reduction result
    //    :
    //    : "r"(VECTOR_LENGTH), "r"(vec1), "r"(&reduction_result)
    //    : "t0", "v0", "v2", "memory"
    //);
    //printf("vredsum.vs: %d\n", reduction_result);

    // vmacc.vv: Vector Multiply-Accumulate (vector-vector)
    {
        int32_t acc_in[VECTOR_LENGTH] = {1, 1, 1, 1}; // initial accumulator
        asm volatile (
            "vsetvli t0, %0, e32, m1\n\t"
            "vle32.v v0, (%1)\n\t"        // Load accumulator into v0
            "vle32.v v2, (%2)\n\t"        // Load vec1 into v2
            "vle32.v v4, (%3)\n\t"        // Load vec2 into v4
            "vmacc.vv v0, v2, v4\n\t"      // v0 = acc + (vec1 * vec2)
            "vse32.v v0, (%4)\n\t"
            :
            : "r"(VECTOR_LENGTH), "r"(acc_in), "r"(vec1), "r"(vec2), "r"(result)
            : "t0", "v0", "v2", "v4", "memory"
        );
        printf("vmacc.vv: ");
        for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
        printf("\n");
    }

    // vmacc.vx: Vector Multiply-Accumulate (vector-scalar)
    // Force the scalar into register a5 instead of t1.
    {
        int32_t acc_in[VECTOR_LENGTH] = {1, 2, 1, 2}; // initial accumulator
        register int scalar_reg asm("a5") = scalar;
        asm volatile (
            "vsetvli t0, %0, e32, m1\n\t"
            "vle32.v v0, (%1)\n\t"        // Load accumulator into v0
            "vle32.v v2, (%2)\n\t"        // Load vec1 into v2
            "vmacc.vx v0, %3, v2\n\t"      // v0 = acc + (vec1 * scalar)
            "vse32.v v0, (%4)\n\t"
            :
            : "r"(VECTOR_LENGTH), "r"(acc_in), "r"(vec1), "r"(scalar_reg), "r"(result)
            : "t0", "v0", "v2", "memory"
        );
        printf("vmacc.vx: ");
        for (int i = 0; i < VECTOR_LENGTH; i++) printf("%d ", result[i]);
        printf("\n");
    }

    return 0;
}
