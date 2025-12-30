#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

// Define the vector lengths (in elements)
#define VECTOR_LENGTH_32 3
#define VECTOR_LENGTH_8 15

// Function to slide vector elements up with a scalar offset using vslideup.vx for 32-bit elements
void vector_slideup_vx_e32_m1(int32_t *result, const int32_t *vec, int offset, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"     // Set VL to the maximum vector length with e32 and m1
        "vle32.v v4, (%2)\n\t"            // Load vector v4 from memory
        "vslideup.vx v5, v4, %3\n\t"      // Slide up elements in v4 by offset, store in v5
        "vse32.v v5, (%1)\n\t"            // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec), "r"(offset)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements up with an immediate offset using vslideup.vi for 32-bit elements
void vector_slideup_vi_e32_m1(int32_t *result, const int32_t *vec, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"     // Set VL to the maximum vector length with e32 and m1
        "vle32.v v4, (%2)\n\t"            // Load vector v4 from memory
        "vslideup.vi v5, v4, 2\n\t"       // Slide up elements in v4 by immediate offset, store in v5
        "vse32.v v5, (%1)\n\t"            // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements up with a scalar offset using vslideup.vx for 8-bit elements
void vector_slideup_vx_e8_m1(uint8_t *result, const uint8_t *vec, int offset, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, m1\n\t"      // Set VL to the maximum vector length with e8 and m1
        "vle8.v v4, (%2)\n\t"             // Load vector v4 from memory
        "vslideup.vx v5, v4, %3\n\t"      // Slide up elements in v4 by offset, store in v5
        "vse8.v v5, (%1)\n\t"             // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec), "r"(offset)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements up with an immediate offset using vslideup.vi for 8-bit elements
void vector_slideup_vi_e8_m1(uint8_t *result, const uint8_t *vec, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, m1\n\t"      // Set VL to the maximum vector length with e8 and m1
        "vle8.v v4, (%2)\n\t"             // Load vector v4 from memory
        "vslideup.vi v5, v4, 2\n\t"       // Slide up elements in v4 by immediate offset, store in v5
        "vse8.v v5, (%1)\n\t"             // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements down with a scalar offset using vslidedown.vx for 32-bit elements
void vector_slidedown_vx_e32_m1(int32_t *result, const int32_t *vec, int offset, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"     // Set VL to the maximum vector length with e32 and m1
        "vle32.v v4, (%2)\n\t"            // Load vector v4 from memory
        "vslidedown.vx v5, v4, %3\n\t"    // Slide down elements in v4 by offset, store in v5
        "vse32.v v5, (%1)\n\t"            // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec), "r"(offset)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements down with an immediate offset using vslidedown.vi for 32-bit elements
void vector_slidedown_vi_e32_m1(int32_t *result, const int32_t *vec, int length) {
    asm volatile (
        "vsetvli t0, %0, e32, m1\n\t"     // Set VL to the maximum vector length with e32 and m1
        "vle32.v v4, (%2)\n\t"            // Load vector v4 from memory
        "vslidedown.vi v5, v4, 2\n\t"     // Slide down elements in v4 by immediate offset, store in v5
        "vse32.v v5, (%1)\n\t"            // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements down with a scalar offset using vslidedown.vx for 8-bit elements
void vector_slidedown_vx_e8_m1(uint8_t *result, const uint8_t *vec, int offset, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, m1\n\t"      // Set VL to the maximum vector length with e8 and m1
        "vle8.v v4, (%2)\n\t"             // Load vector v4 from memory
        "vslidedown.vx v5, v4, %3\n\t"    // Slide down elements in v4 by offset, store in v5
        "vse8.v v5, (%1)\n\t"             // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec), "r"(offset)
        : "t0", "v5", "v4", "memory"
    );
}

// Function to slide vector elements down with an immediate offset using vslidedown.vi for 8-bit elements
void vector_slidedown_vi_e8_m1(uint8_t *result, const uint8_t *vec, int length) {
    asm volatile (
        "vsetvli t0, %0, e8, m1\n\t"      // Set VL to the maximum vector length with e8 and m1
        "vle8.v v4, (%2)\n\t"             // Load vector v4 from memory
        "vslidedown.vi v5, v4, 2\n\t"     // Slide down elements in v4 by immediate offset, store in v5
        "vse8.v v5, (%1)\n\t"             // Store the result vector v5 to memory
        :
        : "r"(length), "r"(result), "r"(vec)
        : "t0", "v5", "v4", "memory"
    );
}

// Helper function to print a vector
void print_vector(const char* label, const void *vec, int length, int width) {
    printf("%s: ", label);
    for (int i = 0; i < length; ++i) {
        if (width == 32) {
            printf("%d ", ((int32_t*)vec)[i]);
        } else if (width == 8) {
            printf("%d ", ((uint8_t*)vec)[i]);
        }
    }
    printf("\n");
}

// Helper function to verify the result against the golden value
bool verify_result(const void *result, const void *golden, int length, int width) {
    for (int i = 0; i < length; ++i) {
        if (width == 32 && ((int32_t*)result)[i] != ((int32_t*)golden)[i]) {
            printf("VF at idx %d: exp %d, got %d\n", i, ((int32_t*)golden)[i], ((int32_t*)result)[i]);
            return false;
        } else if (width == 8 && ((uint8_t*)result)[i] != ((uint8_t*)golden)[i]) {
            printf("VF at idx %d: exp %d, got %d\n", i, ((uint8_t*)golden)[i], ((uint8_t*)result)[i]);
            return false;
        }
    }
    printf("VP.\n");
    return true;
}

int main() {
    int32_t vec1_32[VECTOR_LENGTH_32] = {1, 2, 3};
    int32_t result_32[VECTOR_LENGTH_32] = {0};

    // Golden values for verification (assuming sliding up by 2 positions)
    int32_t golden_slideup_32_vx[VECTOR_LENGTH_32] = {0, 0, 1, 2};
    int32_t golden_slideup_32_vi[VECTOR_LENGTH_32] = {0, 0, 1, 2};

    // Test vector_slideup_vx with e32, m1
//    vector_slideup_vx_e32_m1(result_32, vec1_32, 2, VECTOR_LENGTH_32);
//    //print_vector("Slideup VX e32 m1 Result", result_32, VECTOR_LENGTH_32, 32);
//    verify_result(result_32, golden_slideup_32_vx, VECTOR_LENGTH_32, 32);
//
//    // Test vector_slideup_vi with e32, m1
//    vector_slideup_vi_e32_m1(result_32, vec1_32, VECTOR_LENGTH_32);
//    //print_vector("Slideup VI e32 m1 Result", result_32, VECTOR_LENGTH_32, 32);
//    verify_result(result_32, golden_slideup_32_vi, VECTOR_LENGTH_32, 32);
//
//    // Golden values for verification (assuming sliding down by 2 positions)
//    int32_t golden_slidedown_32_vx[VECTOR_LENGTH_32] = {3, 0, 0};
//    int32_t golden_slidedown_32_vi[VECTOR_LENGTH_32] = {3, 0, 0};
//
//    // Test vector_slidedown_vx with e32, m1
//    vector_slidedown_vx_e32_m1(result_32, vec1_32, 2, VECTOR_LENGTH_32);
//    //print_vector("Slidedown VX e32 m1 Result", result_32, VECTOR_LENGTH_32, 32);
//    verify_result(result_32, golden_slidedown_32_vx, VECTOR_LENGTH_32, 32);
//
//    // Test vector_slidedown_vi with e32, m1
//    vector_slidedown_vi_e32_m1(result_32, vec1_32, VECTOR_LENGTH_32);
//    //print_vector("Slidedown VI e32 m1 Result", result_32, VECTOR_LENGTH_32, 32);
//    verify_result(result_32, golden_slidedown_32_vi, VECTOR_LENGTH_32, 32);

    uint8_t vec1_8[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    uint8_t result_8[VECTOR_LENGTH_8] = {0};

    // Golden values for verification (assuming sliding up by 2 positions)
    uint8_t golden_slideup_8_vx[VECTOR_LENGTH_8] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    uint8_t golden_slideup_8_vi[VECTOR_LENGTH_8] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
//
    //// Test vector_slideup_vx with e8, m1
    // /vector_slideup_vx_e8_m1(result_8, vec1_8, 2, VECTOR_LENGTH_8);
    //print_vector("Slideup VX e8 m1 Result", result_8, VECTOR_LENGTH_8, 8);
    // /verify_result(result_8, golden_slideup_8_vx, VECTOR_LENGTH_8, 8);
//
    //// Test vector_slideup_vi with e8, m1
    //vector_slideup_vi_e8_m1(result_8, vec1_8, VECTOR_LENGTH_8);
    ////print_vector("Slideup VI e8 m1 Result", result_8, VECTOR_LENGTH_8, 8);
    //verify_result(result_8, golden_slideup_8_vi, VECTOR_LENGTH_8, 8);
//
    // Golden values for verification (assuming sliding down by 2 positions)
    uint8_t golden_slidedown_8_vx[VECTOR_LENGTH_8] = { 15, 0};
    uint8_t golden_slidedown_8_vi[VECTOR_LENGTH_8] = { 15, 0};

    // Test vector_slidedown_vx with e8, m1
    vector_slidedown_vx_e8_m1(result_8, vec1_8, 14, VECTOR_LENGTH_8);
    //print_vector("Slidedown VX e8 m1 Result", result_8, VECTOR_LENGTH_8, 8);
    verify_result(result_8, golden_slidedown_8_vx, VECTOR_LENGTH_8, 8);

    // Test vector_slidedown_vi with e8, m1
    //vector_slidedown_vi_e8_m1(result_8, vec1_8, VECTOR_LENGTH_8);
    ////print_vector("Slidedown VI e8 m1 Result", result_8, VECTOR_LENGTH_8, 8);
    //verify_result(result_8, golden_slidedown_8_vi, VECTOR_LENGTH_8, 8);

    return 0;
}
