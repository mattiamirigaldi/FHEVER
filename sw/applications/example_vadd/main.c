#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

// Define the vector length (in elements)
#define VECTOR_LENGTH 4

// Function to perform vadd.vv (vector-vector addition) using specified SEW and VLMUL
void vector_add_vv_e8_mf4(int8_t *result, const int8_t *vec1, const int8_t *vec2, int length) {
    //asm volatile (
    //    "vsetvli t0, %0, e8, mf4\n\t"
    //    "vle8.v v1, (%2)\n\t"
    //    "vle8.v v2, (%3)\n\t"
    //    "vadd.vv v0, v1, v2\n\t"
    //    "vse8.v v0, (%1)\n\t"
    //    :
    //    : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
    //    : "t0", "v0", "v1", "v2", "memory"
    //);
    //asm volatile (
    //    "vsetvli t0, %0, e8, mf4\n\t"
    //    "vle8.v v1, (%2)\n\t"
    //    "vle8.v v2, (%3)\n\t"
    //    "li t1, 0x010200\n\t"
    //    "xvadd.vv t1\n\t"
    //    "vse8.v v0, (%1)\n\t"
    //    :
    //    : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
    //    : "t0", "t1", "v0", "v1", "v2", "memory"
    //);
    //asm volatile (
    //    "mv t2, %2\n\t"
    //    "li t1, 0x000001\n\t"
    //    "vsetvli t0, %0, e8, mf4\n\t"
    //    ".word 0x0063800b\n\t"  // vle8.v v1,(%2)
    //    "vle8.v v2, (%3)\n\t"
    //    "li t1, 0x010200\n\t"
    //    "xvadd.vv t1\n\t"
    //    "vse8.v v0, (%1)\n\t"
    //    :
    //    : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
    //    : "t0", "t1", "v0", "v1", "v2", "memory"
    //);
    asm volatile (
        "li t1, 0x000001\n\t"
        "vsetvli t0, %0, e8, mf4\n\t"
        "xvle8.v t1, (%2)\n\t"  // vle8.v v1,(%2)
        "vle8.v v2, (%3)\n\t"
        "li t1, 0x010200\n\t"
        "xvadd.vv t1\n\t"
        "vse8.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
        : "t0", "t1", "v0", "v1", "v2", "memory"
    );
    //asm volatile (
    //    "vsetvli t0, %0, e8, mf4\n\t"
    //    "vle8.v v1, (%2)\n\t"
    //    "vle8.v v2, (%3)\n\t"
    //    "li t1, 0x010200\n\t"
    //    ".word 0x0060005B\n\t"
    //    "vse8.v v0, (%1)\n\t"
    //    :
    //    : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
    //    : "t0", "t1", "v0", "v1", "v2", "memory"
    //);

}

void vector_add_vx_e8_mf4(int8_t *result, const int8_t *vec, int8_t scalar, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, mf4\n\t"
        "vle8.v v1, (%2)\n\t"
        "vadd.vx v0, v1, %3\n\t"
        "vse8.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(scalar)
        : "t0", "v0", "v1", "memory"
    );
}

void vector_add_vi_e8_mf4(int8_t *result, const int8_t *vec, int8_t immediate, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, mf4\n\t"
        "vle8.v v1, (%2)\n\t"
        "vadd.vi v0, v1, 10\n\t"
        "vse8.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(immediate)
        : "t0", "v0", "v1", "memory"
    );
}

// Similar functions for 16-bit and 32-bit elements
void vector_add_vv_e16_m1(int16_t *result, const int16_t *vec1, const int16_t *vec2, int length) {
    asm volatile (
        "vsetvli t0, %0, e16, m1\n\t"
        "vle16.v v1, (%2)\n\t"
        "vle16.v v2, (%3)\n\t"
        "vadd.vv v0, v1, v2\n\t"
        "vse16.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
        : "t0", "v0", "v1", "v2", "memory"
    );
}

void vector_add_vx_e16_m1(int16_t *result, const int16_t *vec, int16_t scalar, int length) {
    asm volatile (
        "vsetvli t0, %0, e16, m1\n\t"
        "vle16.v v1, (%2)\n\t"
        "vadd.vx v0, v1, %3\n\t"
        "vse16.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(scalar)
        : "t0", "v0", "v1", "memory"
    );
}

void vector_add_vi_e16_m1(int16_t *result, const int16_t *vec, int16_t immediate, int length) {
    asm volatile (
        "vsetvli t0, %0, e16, m1\n\t"
        "vle16.v v1, (%2)\n\t"
        "vadd.vi v0, v1, 10\n\t"
        "vse16.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(immediate)
        : "t0", "v0", "v1", "memory"
    );
}

void vector_add_vv_e32_m4(int32_t *result, const int32_t *vec1, const int32_t *vec2, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m4\n\t"
        "vle32.v v4, (%2)\n\t"
        "vle32.v v8, (%3)\n\t"
        "vadd.vv v0, v4, v8\n\t"
        "vse32.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec1), "r"(vec2)
        : "t0", "v0", "v4", "v8", "memory"
    );
}

void vector_add_vx_e32_m4(int32_t *result, const int32_t *vec, int32_t scalar, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m4\n\t"
        "vle32.v v4, (%2)\n\t"
        "vadd.vx v0, v4, %3\n\t"
        "vse32.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(scalar)
        : "t0", "v0", "v4", "memory"
    );
}

void vector_add_vi_e32_m4(int32_t *result, const int32_t *vec, int32_t immediate, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m4\n\t"
        "vle32.v v4, (%2)\n\t"
        "vadd.vi v0, v4, 10\n\t"
        "vse32.v v0, (%1)\n\t"
        :
        : "r"(length), "r"(result), "r"(vec), "r"(immediate)
        : "t0", "v0", "v4", "memory"
    );
}

// Helper function to print a vector
void print_vector(const char* label, const void *vec, int length, int width) {
    printf("%s: ", label);
    for (int i = 0; i < length; ++i) {
        if (width == 8) {
            printf("%d ", ((int8_t*)vec)[i]);
        } else if (width == 16) {
            printf("%d ", ((int16_t*)vec)[i]);
        } else if (width == 32) {
            printf("%d ", ((int32_t*)vec)[i]);
        }
    }
    printf("\n");
}

int main() {
    // Define test vectors for 8-bit, 16-bit, and 32-bit elements
    int8_t vec1_8[VECTOR_LENGTH] = {1, 2, 3, 4};
    int8_t vec2_8[VECTOR_LENGTH] = {5, 6, 7, 8};
    int8_t result_8[VECTOR_LENGTH];
    
    int16_t vec1_16[VECTOR_LENGTH] = {1, 2, 3, 4};
    int16_t vec2_16[VECTOR_LENGTH] = {5, 6, 7, 8};
    int16_t result_16[VECTOR_LENGTH];

    int32_t vec1_32[VECTOR_LENGTH] = {1, 2, 3, 4};
    int32_t vec2_32[VECTOR_LENGTH] = {5, 6, 7, 8};
    int32_t result_32[VECTOR_LENGTH];

    // Test vadd.vv
    vector_add_vv_e8_mf4(result_8, vec1_8, vec2_8, VECTOR_LENGTH);
    print_vector("vadd.vv e8 mf4", result_8, VECTOR_LENGTH, 8);
//
    //vector_add_vv_e16_m1(result_16, vec1_16, vec2_16, VECTOR_LENGTH);
    //print_vector("vadd.vv e16 m1", result_16, VECTOR_LENGTH, 16);
//
    //vector_add_vv_e32_m4(result_32, vec1_32, vec2_32, VECTOR_LENGTH);
    //print_vector("vadd.vv e32 m4", result_32, VECTOR_LENGTH, 32);
//
    //// Test vadd.vx
    //vector_add_vx_e8_mf4(result_8, vec1_8, 10, VECTOR_LENGTH);
    //print_vector("vadd.vx e8 mf4", result_8, VECTOR_LENGTH, 8);
//
    //vector_add_vx_e16_m1(result_16, vec1_16, 10, VECTOR_LENGTH);
    //print_vector("vadd.vx e16 m1", result_16, VECTOR_LENGTH, 16);
//
    //vector_add_vx_e32_m4(result_32, vec1_32, 10, VECTOR_LENGTH);
    //print_vector("vadd.vx e32 m4", result_32, VECTOR_LENGTH, 32);
//
    //// Test vadd.vi
    //vector_add_vi_e8_mf4(result_8, vec1_8, 10, VECTOR_LENGTH);
    //print_vector("vadd.vi e8 mf4", result_8, VECTOR_LENGTH, 8);
//
    //vector_add_vi_e16_m1(result_16, vec1_16, 10, VECTOR_LENGTH);
    //print_vector("vadd.vi e16 m1", result_16, VECTOR_LENGTH, 16);
//
    //vector_add_vi_e32_m4(result_32, vec1_32, 10, VECTOR_LENGTH);
    //print_vector("vadd.vi e32 m4", result_32, VECTOR_LENGTH, 32);

    return 0;
}
