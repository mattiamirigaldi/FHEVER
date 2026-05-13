#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <inttypes.h>

#define N 1024

static uint32_t a[N];
static uint32_t b[N];
static uint32_t b_ref[N];

void initialize_vecs(uint32_t *v, int n)
{
    for (int i = 0; i < n; i++) {
        v[i] = 0;
    }
}

void generate_vecs(uint32_t *a, uint32_t *b_ref, int n_strided, uint32_t stride_byte)
{
    int stride_elem = stride_byte / sizeof(uint32_t);

    for (int i = 0; i < n_strided; i++) {
        a[i] = i + 1;
        b_ref[i * stride_elem] = i + 1;
    }
}

int compare_vecs(uint32_t *b, uint32_t *b_ref, int n)
{
    for (int i = 0; i < n; i++) {
        if (b[i] != b_ref[i]) {
            //printf("Errore alla posizione %d:\n", i);
            //printf("got     = %" PRIu32 "\n", b[i]);
            //printf("atteso  = %" PRIu32 "\n", b_ref[i]);
            return 0;
        }
    }

    //printf("Test superato!\n");
    return 1;
}

/* VERSIONE ORIGINALE
void cve2_strided_store(uint32_t *a, uint32_t *b, uint32_t stride_byte, int n_strided)
{
    int n_rimanenti_strided = n_strided;

    uint32_t *a_ptr = a;
    uint32_t *b_ptr = b;

    asm volatile(
        // salvo stride_byte in t2, così non può essere corrotto
        "mv t2, %[stride_byte]\n"

        "1:\n"
        "blez %[n_rimanenti_strided], 2f\n"

        // SET VL
        "vsetvli t0, %[n_rimanenti_strided], e32, m1\n"

        // LOAD CONTIGUO DA a
        "vle32.v v1, 0(%[a_ptr])\n"

        // STORE STRIDED IN b
        "vsse32.v v1, 0(%[b_ptr]), t2\n"

        // n_rimanenti_strided -= vl
        "sub %[n_rimanenti_strided], %[n_rimanenti_strided], t0\n"

        // a_ptr avanza contiguo: vl * 4 byte
        "slli t1, t0, 2\n"
        "add %[a_ptr], %[a_ptr], t1\n"

        // b_ptr avanza strided: vl * stride_byte
        "mul t1, t0, t2\n"
        "add %[b_ptr], %[b_ptr], t1\n"

        "j 1b\n"

        "2:\n"

        : [n_rimanenti_strided] "+r"(n_rimanenti_strided),
          [a_ptr] "+r"(a_ptr),
          [b_ptr] "+r"(b_ptr)
        : [stride_byte] "r"(stride_byte)
        : "t0", "t1", "t2", "v1", "memory"
    );
}
*/


// VERSIONE CON REGISTRI TEMPORANEI
void cve2_strided_store(uint32_t *a, uint32_t *b, uint32_t stride_byte, int n_strided)
{
    asm volatile(
        // Copio gli input C in registri temporanei interni
        "mv t3, %[a]\n"              // t3 = a_ptr
        "mv t4, %[b]\n"              // t4 = b_ptr
        "mv t5, %[n_strided]\n"      // t5 = elementi rimanenti
        "mv t2, %[stride_byte]\n"    // t2 = stride in byte

        "1:\n"
        "blez t5, 2f\n"

        // SET VL
        "vsetvli t0, t5, e32, m1\n"

        // LOAD CONTIGUO DA a
        "vle32.v v1, 0(t3)\n"

        // STORE STRIDED IN b
        "vsse32.v v1, 0(t4), t2\n"

        // t5 -= vl
        "sub t5, t5, t0\n"

        // a_ptr += vl * 4
        "slli t1, t0, 2\n"
        "add t3, t3, t1\n"

        // b_ptr += vl * stride_byte
        "mul t1, t0, t2\n"
        "add t4, t4, t1\n"

        "j 1b\n"

        "2:\n"

        :
        : [a] "r"(a),
          [b] "r"(b),
          [stride_byte] "r"(stride_byte),
          [n_strided] "r"(n_strided)
        : "t0", "t1", "t2", "t3", "t4", "t5", "v1", "memory"
    );
}

int main(void)
{
    for (int testnum = 0; testnum < 3; testnum++) {

        int n_strided;
        uint32_t stride_byte;

        switch (testnum) {
            case 0:
                //printf("\nTest 0: store ogni 2 elementi\n");
                stride_byte = 8;
                n_strided = N / 2;
                break;

            case 1:
                //printf("\nTest 1: store ogni 4 elementi\n");
                stride_byte = 16;
                n_strided = N / 4;
                break;

            case 2:
                //printf("\nTest 2: store ogni 8 elementi\n");
                stride_byte = 32;
                n_strided = N / 8;
                break;

            default:
                return EXIT_FAILURE;
        }

        initialize_vecs(a, N);
        initialize_vecs(b, N);
        initialize_vecs(b_ref, N);

        generate_vecs(a, b_ref, n_strided, stride_byte);

        cve2_strided_store(a, b, stride_byte, n_strided);

        compare_vecs(b, b_ref, N);

        //printf("stride_byte = %" PRIu32 "\n", stride_byte);
        //printf("n_strided   = %d\n", n_strided);

        for (int i = 0; i < 32; i++) {
            //printf("b[%d] = %" PRIu32 "\n", i, b[i]);
        }
    }

    return EXIT_SUCCESS;
}