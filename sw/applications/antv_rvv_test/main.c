/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * antv_rvv_test: checks the RISC-V vector (RVV 1.0) instructions of ANT-V
 * (hw/vendor/edge_group_polito_antv) against a scalar golden model.
 *
 * Covers:
 *   - every instruction of ANT-V's documented subset (its README): vsetvli /
 *     vsetivli / vsetvl, unit-stride and strided loads and stores (EEW 8, 16,
 *     32), add/sub, mul, logical, min/max, vmacc, vmv, slides;
 *   - every instruction the vectorized SEAL-Embedded encryption uses
 *     (sw/applications/SEAL_embedded_rvv/kernels), marked [SEAL], in the same
 *     form (operands, immediates, strides). Some are outside ANT-V's subset.
 *
 * Element-wise e32 instructions run twice: one full register (m1, vl = VLMAX)
 * and a register group with a partial vector (m4, vl = VLMAX - 3). Results are
 * stored with vse32 and compared element by element; the words after vl must
 * stay untouched. A strip-mined kernel (SEAL's poly_add_mod) closes the run.
 *
 * An unimplemented instruction raises an illegal-instruction exception: the
 * handler below skips it, and the test reports UNSUPPORTED (with the
 * instruction word) instead of hanging. Each test prints its name before it
 * runs, so a hang shows which instruction caused it.
 *
 * Build (vector toolchain flags, expected VLEN optional):
 *   make app PROJECT=antv_rvv_test ARCH=rv32imczve32x_zicsr \
 *            COMPILER_FLAGS=-DANTV_VLEN=2048
 * Add -DANTV_TEST_VSSE32=1 to run the strided-store test (see below).
 * Exit code 0 only if every test passes.
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "csr.h"
#include "handler.h"

/* Expected VLEN in bits; 0: take it from the core (vsetvli AVL=~0, e32, m1). */
#ifndef ANTV_VLEN
#define ANTV_VLEN 0
#endif

/* 1: run the vsse32.v test. Skipped by default: on ANT-V rev 6981616 a strided
   store sends its second element to a wrong address, which stops the
   simulation (X-HEEP's bus model halts on an out-of-range access) before the
   other tests run. The test reports it as SKIPPED, among the instructions of
   the SEAL encryption that do not work. */
#ifndef ANTV_TEST_VSSE32
#define ANTV_TEST_VSSE32 0
#endif

#define MAX_VLEN 4096
#define MAXE     (MAX_VLEN / 32 * 8) /* e32 elements of the largest group (m8) */
#define SENTINEL 0xDEADBEEFu

/* A, B: sources (v8, v16); C: old destination (v24); R: result. */
static uint32_t A[MAXE], B[MAXE], C[MAXE], R[MAXE];
static unsigned vlen;

/* ---------------------------------------------------------------------------
 * Illegal-instruction handling
 * ------------------------------------------------------------------------- */
static volatile uint32_t trap_count, trap_insn;

/* Compiled without V: with -march=..._zve32x, GCC 15 makes an interrupt
 * handler save all vector registers (csrr vlenb, vs1r.v), which ANT-V does not
 * implement, so the first illegal instruction would trap again in the handler,
 * recursively, until the stack leaves memory. */
INTERRUPT_HANDLER_ABI __attribute__((target("arch=rv32imc_zicsr"))) void handler_exception(void)
{
    uint32_t mcause, mepc;
    CSR_READ(CSR_REG_MCAUSE, &mcause);
    CSR_READ(CSR_REG_MEPC, &mepc);
    if (mcause == 2) /* illegal instruction: record it, skip it */
    {
        uint32_t lo = *(volatile uint16_t *)mepc;
        uint32_t len = (lo & 3) == 3 ? 4 : 2;
        uint32_t insn = len == 4 ? lo | (uint32_t)*(volatile uint16_t *)(mepc + 2) << 16 : lo;
        if (trap_count++ == 0) trap_insn = insn;
        CSR_WRITE(CSR_REG_MEPC, mepc + len);
        return;
    }
    printf("\nFATAL: exception mcause=%u mepc=0x%08x\n", (unsigned)mcause, (unsigned)mepc);
    exit(EXIT_FAILURE);
}

/* ---------------------------------------------------------------------------
 * Reporting
 * ------------------------------------------------------------------------- */
enum { PASS, FAIL, UNSUP, SKIP };
static int counts[4];

static const char *cur_name;
static int cur_seal;
#define MAX_BAD 64
static const char *bad_name[MAX_BAD];
static int bad_res[MAX_BAD], n_bad;

typedef struct
{
    int errors;
    unsigned checked, bad_i;
    uint32_t got, exp;
} check_t;

#define VL_CHECK ((size_t)-1) /* index of the check of vl itself */

static void check(check_t *c, size_t i, uint32_t got, uint32_t exp)
{
    c->checked++;
    if (got != exp && c->errors++ == 0)
    {
        c->bad_i = (unsigned)i;
        c->got = got;
        c->exp = exp;
    }
}

/* Starts a test line: prints its name, clears the trap record. */
static void start(const char *name, int seal, const char *shape)
{
    cur_name = name;
    cur_seal = seal;
    printf("%s %-16s %-16s ", seal ? "[SEAL]" : "      ", name, shape);
    trap_count = 0;
}

static void note_seal(int res);

/* Ends a test line. */
static int finish(const check_t *c)
{
    int res;
    if (trap_count)
    {
        res = UNSUP;
        printf("UNSUPPORTED (illegal instruction 0x%08x)\n", (unsigned)trap_insn);
    }
    else if (c->errors)
    {
        res = FAIL;
        if (c->bad_i == VL_CHECK)
            printf("FAIL: vl = %u, expected %u\n", (unsigned)c->got, (unsigned)c->exp);
        else
            printf("FAIL: %d of %u wrong, first [%u] = 0x%08x, expected 0x%08x\n", c->errors,
                   c->checked, c->bad_i, (unsigned)c->got, (unsigned)c->exp);
    }
    else
    {
        res = PASS;
        printf("PASS\n");
    }
    counts[res]++;
    note_seal(res);
    return res;
}

/* Lists a SEAL instruction that did not pass (worst result kept). */
static void note_seal(int res)
{
    if (cur_seal && res != PASS)
    {
        int k = 0;
        while (k < n_bad && bad_name[k] != cur_name) k++;
        if (k == n_bad && n_bad < MAX_BAD)
        {
            bad_name[n_bad] = cur_name;
            bad_res[n_bad++] = res;
        }
        else if (k < n_bad && res == FAIL)
            bad_res[k] = FAIL;
    }
}

static void skip(const char *why)
{
    printf("SKIPPED (%s)\n", why);
    counts[SKIP]++;
    note_seal(SKIP);
}

static const char *shape(int sew, int lmul, size_t vl)
{
    static char s[24];
    snprintf(s, sizeof s, "e%d m%d vl=%u", sew, lmul, (unsigned)vl);
    return s;
}

/* ---------------------------------------------------------------------------
 * Data
 * ------------------------------------------------------------------------- */
static uint32_t rng;
static uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static void fill_inputs(void)
{
    static const uint32_t edge[8] = {0,          1,          2,          0x7FFFFFFF,
                                     0x80000000, 0xFFFFFFFF, 0xFFFFFFFE, 0x80000001};
    rng = 0x12345678;
    for (size_t i = 0; i < MAXE; i++)
    {
        A[i] = i < 8 ? edge[i] : rnd();
        B[i] = i < 8 ? edge[7 - i] : rnd();
        C[i] = rnd();
    }
}

static void clear_result(void)
{
    for (size_t i = 0; i < MAXE; i++) R[i] = SENTINEL;
}

static size_t vlmax_of(int sew, int lmul) { return (size_t)vlen / sew * lmul; }

/* ---------------------------------------------------------------------------
 * Element-wise e32 instructions
 * vd = v24 (loaded with C first), vs2 = v8 (whole group loaded with A, so
 * vrgather and vslidedown read defined elements up to VLMAX), vs1 = v16 (B),
 * rs1 = x. Golden: a = A[i], b = B[i], d = C[i].
 * ------------------------------------------------------------------------- */
#define X_BIG 0x9E3779B9u
/* AVL >= 2 VLMAX: vl = VLMAX. Used instead of the rs1 = x0 form of vsetvli,
   which test_vsetvli_vlmax() checks on its own. */
#define AVL_ALL 0xFFFFFFFFu
/* Back to SEW = 32 at the end of every asm block that sets SEW 8 or 16: ANT-V
   replicates the operands of scalar mul/div by SEW (test_scalar_muldiv), so
   no C code may run with SEW < 32. Needs an [all] operand = AVL_ALL. */
#define RESTORE_E32 "vsetvli x0, %[all], e32, m1\n"
#define MULHU(p, q) ((uint32_t)(((uint64_t)(p) * (q)) >> 32))
#define MINU(p, q) ((p) < (q) ? (p) : (q))
#define MAXU(p, q) ((p) > (q) ? (p) : (q))
#define MINS(p, q) ((int32_t)(p) < (int32_t)(q) ? (p) : (q))
#define MAXS(p, q) ((int32_t)(p) > (int32_t)(q) ? (p) : (q))

/*  id             name             SEAL instruction                       x      expected  */
#define E32_OPS(_)                                                                            \
    _(VADD_VV,       "vadd.vv",       1, "vadd.vv       v24, v8, v16",  X_BIG, a + b)         \
    _(VADD_VX,       "vadd.vx",       1, "vadd.vx       v24, v8, %[x]", X_BIG, a + x)         \
    _(VSUB_VV,       "vsub.vv",       1, "vsub.vv       v24, v8, v16",  X_BIG, a - b)         \
    _(VSUB_VX,       "vsub.vx",       1, "vsub.vx       v24, v8, %[x]", X_BIG, a - x)         \
    _(VRSUB_VX,      "vrsub.vx",      1, "vrsub.vx      v24, v8, %[x]", X_BIG, x - a)         \
    _(VRSUB_VI,      "vrsub.vi",      1, "vrsub.vi      v24, v8, 1",    0,     1u - a)        \
    _(VMUL_VV,       "vmul.vv",       1, "vmul.vv       v24, v8, v16",  0,     a * b)         \
    _(VMUL_VX,       "vmul.vx",       1, "vmul.vx       v24, v8, %[x]", X_BIG, a * x)         \
    _(VMULHU_VV,     "vmulhu.vv",     1, "vmulhu.vv     v24, v8, v16",  0,     MULHU(a, b))   \
    _(VMULHU_VX,     "vmulhu.vx",     1, "vmulhu.vx     v24, v8, %[x]", X_BIG, MULHU(a, x))   \
    _(VMINU_VV,      "vminu.vv",      1, "vminu.vv      v24, v8, v16",  0,     MINU(a, b))    \
    _(VMINU_VX,      "vminu.vx",      1, "vminu.vx      v24, v8, %[x]", X_BIG, MINU(a, x))    \
    _(VAND_VX,       "vand.vx",       1, "vand.vx       v24, v8, %[x]", 0x3F,  a & x)         \
    _(VSRL_VI,       "vsrl.vi",       1, "vsrl.vi       v24, v8, 31",   0,     a >> 31)       \
    _(VSRL_VV,       "vsrl.vv",       0, "vsrl.vv       v24, v8, v16",  0,     a >> (b & 31)) \
    _(VSRL_VX,       "vsrl.vx",       0, "vsrl.vx       v24, v8, %[x]", 45,    a >> (x & 31)) \
    _(VSLL_VV,       "vsll.vv",       0, "vsll.vv       v24, v8, v16",  0,     a << (b & 31)) \
    _(VSLL_VX,       "vsll.vx",       0, "vsll.vx       v24, v8, %[x]", 13,    a << (x & 31)) \
    _(VSLL_VI,       "vsll.vi",       0, "vsll.vi       v24, v8, 7",    0,     a << 7)        \
    _(VSRA_VV,       "vsra.vv",       0, "vsra.vv       v24, v8, v16",  0,     (uint32_t)((int32_t)a >> (b & 31))) \
    _(VSRA_VX,       "vsra.vx",       0, "vsra.vx       v24, v8, %[x]", 7,     (uint32_t)((int32_t)a >> (x & 31))) \
    _(VSRA_VI,       "vsra.vi",       0, "vsra.vi       v24, v8, 31",   0,     (uint32_t)((int32_t)a >> 31)) \
    _(VRSUB_VI_NEG,  "vrsub.vi -3",   0, "vrsub.vi      v24, v8, -3",   0,     (uint32_t)-3 - a) \
    _(VID_V,         "vid.v",         0, "vid.v         v24",           0,     i)             \
    _(VRGATHER_VV,   "vrgather.vv",   0, "vrgather.vv   v24, v8, v16",  0,     b < vlmax ? A[b] : 0) \
    _(VADD_VI,       "vadd.vi",       0, "vadd.vi       v24, v8, -7",   0,     a - 7u)        \
    _(VAND_VV,       "vand.vv",       0, "vand.vv       v24, v8, v16",  0,     a & b)         \
    _(VAND_VI,       "vand.vi",       0, "vand.vi       v24, v8, 13",   0,     a & 13u)       \
    _(VOR_VV,        "vor.vv",        0, "vor.vv        v24, v8, v16",  0,     a | b)         \
    _(VOR_VX,        "vor.vx",        0, "vor.vx        v24, v8, %[x]", X_BIG, a | x)         \
    _(VOR_VI,        "vor.vi",        0, "vor.vi        v24, v8, -6",   0,     a | (uint32_t)-6) \
    _(VXOR_VV,       "vxor.vv",       0, "vxor.vv       v24, v8, v16",  0,     a ^ b)         \
    _(VXOR_VX,       "vxor.vx",       0, "vxor.vx       v24, v8, %[x]", X_BIG, a ^ x)         \
    _(VXOR_VI,       "vxor.vi",       0, "vxor.vi       v24, v8, -1",   0,     ~a)            \
    _(VMIN_VV,       "vmin.vv",       0, "vmin.vv       v24, v8, v16",  0,     MINS(a, b))    \
    _(VMIN_VX,       "vmin.vx",       0, "vmin.vx       v24, v8, %[x]", X_BIG, MINS(a, x))    \
    _(VMAXU_VV,      "vmaxu.vv",      0, "vmaxu.vv      v24, v8, v16",  0,     MAXU(a, b))    \
    _(VMAXU_VX,      "vmaxu.vx",      0, "vmaxu.vx      v24, v8, %[x]", X_BIG, MAXU(a, x))    \
    _(VMAX_VV,       "vmax.vv",       0, "vmax.vv       v24, v8, v16",  0,     MAXS(a, b))    \
    _(VMAX_VX,       "vmax.vx",       0, "vmax.vx       v24, v8, %[x]", X_BIG, MAXS(a, x))    \
    _(VMACC_VV,      "vmacc.vv",      0, "vmacc.vv      v24, v16, v8",  0,     d + b * a)     \
    _(VMACC_VX,      "vmacc.vx",      0, "vmacc.vx      v24, %[x], v8", X_BIG, d + x * a)     \
    _(VMV_V_V,       "vmv.v.v",       0, "vmv.v.v       v24, v16",      0,     b)             \
    _(VMV_V_X,       "vmv.v.x",       0, "vmv.v.x       v24, %[x]",     X_BIG, x)             \
    _(VMV_V_I,       "vmv.v.i",       0, "vmv.v.i       v24, -5",       0,     (uint32_t)-5)  \
    _(VSLIDEUP_VX,   "vslideup.vx",   0, "vslideup.vx   v24, v8, %[x]", 3,     i < x ? d : A[i - x]) \
    _(VSLIDEUP_VI,   "vslideup.vi",   0, "vslideup.vi   v24, v8, 5",    5,     i < x ? d : A[i - x]) \
    _(VSLIDEDOWN_VX, "vslidedown.vx", 0, "vslidedown.vx v24, v8, %[x]", 3,     i + x < vlmax ? A[i + x] : 0) \
    _(VSLIDEDOWN_VI, "vslidedown.vi", 0, "vslidedown.vi v24, v8, 5",    5,     i + x < vlmax ? A[i + x] : 0)

enum {
#define _(ID, NAME, SEAL, INSN, X, EXPR) OP_##ID,
    E32_OPS(_)
#undef _
    N_E32_OPS
};

static const struct
{
    const char *name;
    int seal;
    uint32_t x;
} E32_INFO[] = {
#define _(ID, NAME, SEAL, INSN, X, EXPR) {NAME, SEAL, X},
    E32_OPS(_)
#undef _
};

#define VREGS                                                                                  \
    "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19", "v20",  \
        "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31"

/* One e32 instruction on n elements with LMUL m (a string, e.g. "m4"). */
#define ASM_E32(m, insn)                                                                       \
    __asm__ volatile("vsetvli  t0, %[all], e32, " m "\n"                                       \
                     "vle32.v  v8, (%[a])\n"                                                   \
                     "vsetvli  %[vl], %[n], e32, " m "\n"                                      \
                     "vle32.v  v16, (%[b])\n"                                                  \
                     "vle32.v  v24, (%[c])\n" insn "\n"                                        \
                     "vse32.v  v24, (%[r])\n"                                                  \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(A), [b] "r"(B), [c] "r"(C), [r] "r"(R), [x] "r"(x), \
                       [all] "r"(AVL_ALL)                                                      \
                     : "t0", "memory", VREGS)

/* Expands ASM(<LMUL string>, ...) for the run-time LMUL. */
#define BY_LMUL(lmul, ASM, ...)                                                                \
    switch (lmul)                                                                              \
    {                                                                                          \
        case 1: ASM("m1", ##__VA_ARGS__); break;                                               \
        case 2: ASM("m2", ##__VA_ARGS__); break;                                               \
        case 4: ASM("m4", ##__VA_ARGS__); break;                                               \
        default: ASM("m8", ##__VA_ARGS__); break;                                              \
    }

static size_t exec_e32(int id, int lmul, size_t n, uint32_t x)
{
    size_t vl = 0;
    switch (id)
    {
#define _(ID, NAME, SEAL, INSN, X, EXPR)                                                       \
    case OP_##ID: BY_LMUL(lmul, ASM_E32, INSN) break;
        E32_OPS(_)
#undef _
    }
    return vl;
}

static uint32_t expect_e32(int id, size_t i, size_t vlmax, uint32_t x)
{
    const uint32_t a = A[i], b = B[i], d = C[i];
    (void)a, (void)b, (void)d, (void)vlmax;
    switch (id)
    {
#define _(ID, NAME, SEAL, INSN, X, EXPR)                                                       \
    case OP_##ID: return (uint32_t)(EXPR);
        E32_OPS(_)
#undef _
    }
    return 0;
}

static void test_e32(int id, int lmul, size_t n)
{
    const size_t vlmax = vlmax_of(32, lmul);
    const uint32_t x = E32_INFO[id].x;
    check_t c = {0};

    if (id == OP_VRGATHER_VV) /* indices: in range, plus a few out of range (-> 0) */
    {
        for (size_t i = 0; i < n; i++) B[i] = (uint32_t)((i * 7 + 3) % vlmax);
        B[1] = (uint32_t)vlmax;
        B[2] = 0xFFFFFFFF;
        B[3] = (uint32_t)vlmax - 1;
    }
    clear_result();
    start(E32_INFO[id].name, E32_INFO[id].seal, shape(32, lmul, n));
    size_t vl = exec_e32(id, lmul, n, x);
    if (!trap_count)
    {
        check(&c, VL_CHECK, (uint32_t)vl, (uint32_t)n); /* vl from vsetvli */
        for (size_t i = 0; i < n; i++) check(&c, i, R[i], expect_e32(id, i, vlmax, x));
        for (size_t i = n; i < n + 4 && i < MAXE; i++) check(&c, i, R[i], SENTINEL);
    }
    finish(&c);
    if (id == OP_VRGATHER_VV) fill_inputs();
}

/* ---------------------------------------------------------------------------
 * Configuration: vsetvli, vsetivli, vsetvl, vector CSRs
 * ------------------------------------------------------------------------- */
/* vl for vtype vt: form 0 = rs1 = x0 (rd != x0: AVL = ~0, i.e. VLMAX),
   form 1 = AVL ~0 in a register */
#define VSETVLI_MAX(vt, form)                                                                  \
    ({                                                                                         \
        size_t v_;                                                                             \
        if (form == 0)                                                                         \
            __asm__ volatile("vsetvli %0, zero, " vt "\n" RESTORE_E32 : "=&r"(v_)               \
                             : [all] "r"(AVL_ALL));                                            \
        else                                                                                   \
            __asm__ volatile("vsetvli %0, %[all], " vt "\n" RESTORE_E32 : "=&r"(v_)             \
                             : [all] "r"(AVL_ALL));                                            \
        v_;                                                                                    \
    })
#define VLMAX_ROW(g, e, form)                                                                  \
    do                                                                                         \
    {                                                                                          \
        g[0] = VSETVLI_MAX(e ", m1", form);                                                    \
        g[1] = VSETVLI_MAX(e ", m2", form);                                                    \
        g[2] = VSETVLI_MAX(e ", m4", form);                                                    \
        g[3] = VSETVLI_MAX(e ", m8", form);                                                    \
        g[4] = VSETVLI_MAX(e ", mf2", form);                                                   \
        g[5] = VSETVLI_MAX(e ", mf4", form);                                                   \
        g[6] = VSETVLI_MAX(e ", mf8", form);                                                   \
    } while (0)

/* vl = VLMAX for every SEW and LMUL, with rs1 = x0 (form 0, the form SEAL's
   rvv_vlmax() uses) or AVL = ~0 (form 1). LMUL < SEW/ELEN (ELEN = 32) is
   reserved: the core may set vill (vl = 0, as ANT-V's README says) or support
   it; both are accepted. */
static void test_vsetvli_vlmax(int sew, int form)
{
    static const char *const LM[7] = {"m1", "m2", "m4", "m8", "mf2", "mf4", "mf8"};
    size_t got[7] = {0};
    check_t c = {0};
    char sh[16];

    snprintf(sh, sizeof sh, "e%d VLMAX", sew);
    start(form == 0 ? "vsetvli rd,x0" : "vsetvli AVL=~0", sew == 32, sh);
    if (sew == 8) VLMAX_ROW(got, "e8", form);
    else if (sew == 16) VLMAX_ROW(got, "e16", form);
    else VLMAX_ROW(got, "e32", form);
    if (!trap_count)
    {
        for (int j = 0; j < 7; j++)
        {
            size_t exp = j < 4 ? vlmax_of(sew, 1) << j : vlmax_of(sew, 1) >> (j - 3);
            printf("%s=%u ", LM[j], (unsigned)got[j]);
            if (j >= 4 && (sew << (j - 3)) > 32 && got[j] == 0) exp = 0; /* reserved: vill */
            check(&c, j, (uint32_t)got[j], (uint32_t)exp);
        }
    }
    finish(&c);
}

static size_t vsetvli_e32(int lmul, size_t avl)
{
    size_t vl = 0;
#define ASM_VSETVLI(m) __asm__ volatile("vsetvli %0, %1, e32, " m : "=r"(vl) : "r"(avl))
    BY_LMUL(lmul, ASM_VSETVLI)
#undef ASM_VSETVLI
    return vl;
}

/* vl = min(AVL, VLMAX), as SEAL's strip-mining loops use it. */
static void test_vsetvli_avl(int lmul)
{
    const size_t vm = vlmax_of(32, lmul);
    check_t c = {0};
    char sh[16];

    snprintf(sh, sizeof sh, "e32 m%d AVL", lmul);
    start("vsetvli rs1", 1, sh);
    size_t g5 = vsetvli_e32(lmul, 5), gm = vsetvli_e32(lmul, vm), g3 = vsetvli_e32(lmul, 3 * vm);
    size_t g1 = vsetvli_e32(lmul, vm + 1);
    if (!trap_count)
    {
        printf("5->%u %u->%u %u->%u %u->%u ", (unsigned)g5, (unsigned)vm, (unsigned)gm,
               (unsigned)(3 * vm), (unsigned)g3, (unsigned)(vm + 1), (unsigned)g1);
        check(&c, 0, g5, 5);
        check(&c, 1, gm, vm);
        check(&c, 2, g3, vm);
        /* VLMAX < AVL < 2 VLMAX: any vl in [ceil(AVL/2), VLMAX] is legal */
        check(&c, 3, g1 >= (vm + 2) / 2 && g1 <= vm, 1);
    }
    finish(&c);
}

static void test_vsetivli_vsetvl(void)
{
    check_t c = {0};
    size_t vl = 0;

    start("vsetivli", 0, "e32 m1 AVL=7");
    __asm__ volatile("vsetivli %0, 7, e32, m1" : "=r"(vl));
    if (!trap_count) check(&c, 0, vl, 7);
    finish(&c);

    c = (check_t){0};
    start("vsetvl", 0, "vtype=e32,m4");
    __asm__ volatile("vsetvl %0, %1, %2" : "=r"(vl) : "r"(AVL_ALL), "r"(0x12)); /* e32, m4 */
    if (!trap_count) check(&c, 0, vl, vlmax_of(32, 4));
    finish(&c);
}

static void test_csrs(void)
{
    uint32_t v = 0;
    size_t vl;
    check_t c = {0};

    __asm__ volatile("vsetvli %0, %1, e32, m4" : "=r"(vl) : "r"(10));
    start("csrr vl", 0, "after vl=10");
    __asm__ volatile("csrr %0, vl" : "=r"(v));
    if (!trap_count) check(&c, 0, v, 10);
    finish(&c);

    c = (check_t){0};
    start("csrr vtype", 0, "e32,m4");
    __asm__ volatile("csrr %0, vtype" : "=r"(v));
    if (!trap_count) check(&c, 0, v, 0x12);
    finish(&c);

    c = (check_t){0};
    start("csrr vlenb", 0, "VLEN/8");
    __asm__ volatile("csrr %0, vlenb" : "=r"(v));
    if (!trap_count) check(&c, 0, v, vlen / 8);
    finish(&c);
}

/* ---------------------------------------------------------------------------
 * Loads and stores
 * ------------------------------------------------------------------------- */
#define ASM_COPY32(m)                                                                          \
    __asm__ volatile("vsetvli %[vl], %[n], e32, " m "\n"                                       \
                     "vle32.v v8, (%[a])\n"                                                    \
                     "vse32.v v8, (%[r])\n"                                                    \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(A), [r] "r"(R)                                      \
                     : "memory", VREGS)
#define ASM_LSE32(m)                                                                           \
    __asm__ volatile("vsetvli %[vl], %[n], e32, " m "\n"                                       \
                     "vlse32.v v8, (%[a]), %[st]\n"                                            \
                     "vse32.v  v8, (%[r])\n"                                                   \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(A), [r] "r"(R), [st] "r"(8)                         \
                     : "memory", VREGS)
#define ASM_SSE32(m)                                                                           \
    __asm__ volatile("vsetvli %[vl], %[n], e32, " m "\n"                                       \
                     "vle32.v  v8, (%[a])\n"                                                   \
                     "vsse32.v v8, (%[r]), %[st]\n"                                            \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(A), [r] "r"(R), [st] "r"(8)                         \
                     : "memory", VREGS)

/* kind 0: vle32 + vse32; 1: vlse32 (stride 8) + vse32; 2: vle32 + vsse32 (stride 8,
   SEAL's interleaved NTT stores) */
static void test_mem32(int kind, int lmul, size_t n)
{
    static const char *const NAME[3] = {"vle32.v/vse32.v", "vlse32.v", "vsse32.v"};
    size_t vl = 0;
    check_t c = {0};

    clear_result();
    start(NAME[kind], kind != 1, shape(32, lmul, n));
    if (kind == 2 && !ANTV_TEST_VSSE32)
    {
        skip("ANTV_TEST_VSSE32=0");
        return;
    }
    if (kind == 0) { BY_LMUL(lmul, ASM_COPY32) }
    else if (kind == 1) { BY_LMUL(lmul, ASM_LSE32) }
    else { BY_LMUL(lmul, ASM_SSE32) }
    if (!trap_count)
    {
        check(&c, VL_CHECK, vl, n);
        for (size_t i = 0; i < n; i++)
        {
            if (kind == 0) check(&c, i, R[i], A[i]);
            else if (kind == 1) check(&c, i, R[i], A[2 * i]);
            else
            {
                check(&c, 2 * i, R[2 * i], A[i]);
                check(&c, 2 * i + 1, R[2 * i + 1], SENTINEL); /* gaps untouched */
            }
        }
        size_t end = kind == 2 ? 2 * n : n;
        for (size_t i = end; i < end + 4 && i < MAXE; i++) check(&c, i, R[i], SENTINEL);
    }
    finish(&c);
}

/* ---------------------------------------------------------------------------
 * SEW 8 and 16 (fracturable ALU and multiplier), m1, vl = VLMAX
 * ------------------------------------------------------------------------- */
/*  id      name        instruction                   expected */
#define NARROW_OPS(_)                                              \
    _(COPY, "vle/vse",  "vmv.v.v  v24, v8",           a)           \
    _(ADD,  "vadd.vv",  "vadd.vv  v24, v8, v16",      a + b)       \
    _(SUB,  "vsub.vv",  "vsub.vv  v24, v8, v16",      a - b)       \
    _(MUL,  "vmul.vv",  "vmul.vv  v24, v8, v16",      a * b)       \
    _(MINU, "vminu.vv", "vminu.vv v24, v8, v16",      MINU(a, b))

#define ASM_NARROW(e, insn)                                                                    \
    __asm__ volatile("vsetvli %[vl], %[n], e" e ", m1\n"                                        \
                     "vle" e ".v v8, (%[a])\n"                                                 \
                     "vle" e ".v v16, (%[b])\n" insn "\n"                                      \
                     "vse" e ".v v24, (%[r])\n" RESTORE_E32                                    \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(A), [b] "r"(B), [r] "r"(R), [all] "r"(AVL_ALL)      \
                     : "memory", VREGS)

static void test_narrow(int sew)
{
    static const char *const NAME[] = {
#define _(ID, NAME, INSN, EXPR) NAME,
        NARROW_OPS(_)
#undef _
    };
    const size_t n = vlmax_of(sew, 1);

    for (int op = 0; op < (int)(sizeof NAME / sizeof NAME[0]); op++)
    {
        size_t vl = 0;
        check_t c = {0};
        clear_result();
        start(NAME[op], 0, shape(sew, 1, n));
        int k = 0;
#define _(ID, NAME, INSN, EXPR)                                                                \
    if (op == k++)                                                                             \
    {                                                                                          \
        if (sew == 8) ASM_NARROW("8", INSN);                                                   \
        else ASM_NARROW("16", INSN);                                                           \
    }
        NARROW_OPS(_)
#undef _
        if (!trap_count)
        {
            check(&c, VL_CHECK, vl, n);
            for (size_t i = 0; i < n; i++)
            {
                uint32_t a, b, got;
                if (sew == 8)
                {
                    a = ((uint8_t *)A)[i];
                    b = ((uint8_t *)B)[i];
                    got = ((uint8_t *)R)[i];
                }
                else
                {
                    a = ((uint16_t *)A)[i];
                    b = ((uint16_t *)B)[i];
                    got = ((uint16_t *)R)[i];
                }
                uint32_t exp = 0, mask = sew == 8 ? 0xFF : 0xFFFF;
                int j = 0;
#define _(ID, NAME, INSN, EXPR) if (op == j++) exp = (EXPR) & mask;
                NARROW_OPS(_)
#undef _
                check(&c, i, got, exp);
            }
            /* first element after vl (bytes / halfwords) */
            size_t nb = n * sew / 8;
            check(&c, n, ((uint8_t *)R)[nb], SENTINEL & 0xFF);
        }
        finish(&c);
    }
}

/* ---------------------------------------------------------------------------
 * Scalar M extension under a SEW 8 / 16 vtype: scalar instructions must not
 * depend on vtype. (ANT-V replicates the mul/div operands by vsew.)
 * ------------------------------------------------------------------------- */
#define ASM_SCALAR_MULDIV(e)                                                                   \
    __asm__ volatile("vsetvli x0, %[all], " e ", m1\n"                                         \
                     "mul   %[m], %[p], %[q]\n"                                                 \
                     "mulhu %[h], %[p], %[q]\n"                                                 \
                     "divu  %[d], %[p], %[q]\n"                                                 \
                     "remu  %[r], %[p], %[q]\n" RESTORE_E32                                     \
                     : [m] "=&r"(res[0]), [h] "=&r"(res[1]), [d] "=&r"(res[2]), [r] "=&r"(res[3]) \
                     : [p] "r"(p), [q] "r"(q), [all] "r"(AVL_ALL))

static void test_scalar_muldiv(int sew)
{
    const uint32_t p = 0x12345678, q = 1000;
    const uint32_t exp[4] = {p * q, MULHU(p, q), p / q, p % q};
    uint32_t res[4] = {0};
    check_t c = {0};

    start("scalar M ext", 0, sew == 8 ? "after e8 vsetvli" : "after e16 vsetvli");
    if (sew == 8) ASM_SCALAR_MULDIV("e8");
    else ASM_SCALAR_MULDIV("e16");
    if (!trap_count)
        for (int k = 0; k < 4; k++) check(&c, k, res[k], exp[k]);
    if (c.errors) printf("(mul, mulhu, divu, remu: %d wrong) ", c.errors);
    finish(&c);
}

/* ---------------------------------------------------------------------------
 * Strip-mined kernel: SEAL's rvv_poly_add_mod_inpl (kernels/rvv_poly_add_mod.c)
 * ------------------------------------------------------------------------- */
#define ASM_ADDMOD(m)                                                                          \
    __asm__ volatile("vsetvli   %[vl], %[n], e32, " m "\n"                                     \
                     "vle32.v   v8,  (%[a])\n"                                                 \
                     "vle32.v   v16, (%[b])\n"                                                 \
                     "vadd.vv   v8,  v8, v16\n"                                                \
                     "vsub.vx   v16, v8, %[q]\n"                                               \
                     "vminu.vv  v8,  v8, v16\n"                                                \
                     "vse32.v   v8,  (%[a])\n"                                                 \
                     : [vl] "=&r"(vl)                                                          \
                     : [n] "r"(n), [a] "r"(p1), [b] "r"(p2), [q] "r"(q)                         \
                     : "memory", VREGS)

static void test_add_mod_kernel(int lmul)
{
    const uint32_t q = 0x3FFFC001; /* 30-bit prime-like modulus, q < 2^31 */
    const size_t total = 1000;     /* several strips, the last one partial */
    check_t c = {0};
    char sh[24];

    for (size_t i = 0; i < total; i++)
    {
        R[i] = A[i] % q;
        C[i] = B[i] % q;
    }
    for (size_t i = total; i < MAXE; i++) R[i] = SENTINEL;
    snprintf(sh, sizeof sh, "e32 m%d n=%u", lmul, (unsigned)total);
    start("poly_add_mod", 1, sh);
    uint32_t *p1 = R;
    const uint32_t *p2 = C;
    size_t n = total, strips = 0;
    while (n > 0 && !trap_count && strips < total)
    {
        size_t vl = 0;
        BY_LMUL(lmul, ASM_ADDMOD)
        if (vl == 0 || vl > n) break;
        p1 += vl;
        p2 += vl;
        n -= vl;
        strips++;
    }
    if (!trap_count)
    {
        check(&c, total, (uint32_t)n, 0); /* elements left unprocessed */
        for (size_t i = 0; i < total; i++)
        {
            uint32_t s = A[i] % q + B[i] % q;
            check(&c, i, R[i], s >= q ? s - q : s);
        }
        check(&c, total, R[total], SENTINEL);
        printf("(%u strips) ", (unsigned)strips);
    }
    finish(&c);
    fill_inputs();
}

/* ---------------------------------------------------------------------------
 * Main
 * ------------------------------------------------------------------------- */
int main(void)
{
    static const char *const RES[4] = {"PASS", "FAIL", "UNSUPPORTED", "SKIPPED"};
    size_t vl1 = 0;

    printf("antv_rvv_test: RVV instructions of ANT-V vs. a scalar golden model\n");
    trap_count = 0;
    __asm__ volatile("vsetvli %0, %1, e32, m1" : "=r"(vl1) : "r"(AVL_ALL));
    if (trap_count)
    {
        printf("vsetvli is an illegal instruction (0x%08x): no vector unit (RV32VX = 0)\n",
               (unsigned)trap_insn);
        return EXIT_FAILURE;
    }
    vlen = (unsigned)vl1 * 32;
    printf("VLEN = %u bits (vsetvli AVL=~0, e32, m1 -> vl = %u)", vlen, (unsigned)vl1);
    if (ANTV_VLEN && vlen != ANTV_VLEN)
    {
        printf(" FAIL: expected %u\n", (unsigned)ANTV_VLEN);
        counts[FAIL]++;
    }
    else
        printf("%s\n", ANTV_VLEN ? " as expected" : "");
    if (vlen < 32 || vlen > MAX_VLEN || (vlen & (vlen - 1)))
    {
        printf("unsupported VLEN for this test (power of two, 32..%u)\n", MAX_VLEN);
        return EXIT_FAILURE;
    }
    fill_inputs();

    printf("\n-- configuration\n");
    for (int form = 0; form < 2; form++)
    {
        test_vsetvli_vlmax(8, form);
        test_vsetvli_vlmax(16, form);
        test_vsetvli_vlmax(32, form);
    }
    test_vsetvli_avl(1);
    test_vsetvli_avl(4);
    test_vsetivli_vsetvl();
    test_csrs();

    printf("\n-- loads and stores (e32)\n");
    for (int k = 0; k < 3; k++)
    {
        test_mem32(k, 1, vlmax_of(32, 1));
        test_mem32(k, 4, vlmax_of(32, 4) - 3);
    }

    printf("\n-- e32 arithmetic: m1 vl = VLMAX, then m4 vl = VLMAX - 3\n");
    for (int id = 0; id < N_E32_OPS; id++)
    {
        test_e32(id, 1, vlmax_of(32, 1));
        test_e32(id, 4, vlmax_of(32, 4) - 3);
    }

    printf("\n-- register groups: vadd.vv for every LMUL\n");
    test_e32(OP_VADD_VV, 2, vlmax_of(32, 2));
    test_e32(OP_VADD_VV, 8, vlmax_of(32, 8));

    printf("\n-- SEW 8 and 16\n");
    test_narrow(8);
    test_narrow(16);
    test_scalar_muldiv(8);
    test_scalar_muldiv(16);

    printf("\n-- strip-mined kernel\n");
    test_add_mod_kernel(1);
    test_add_mod_kernel(4);

    printf("\n== VLEN %u: %d PASS, %d FAIL, %d UNSUPPORTED, %d SKIPPED\n", vlen, counts[PASS],
           counts[FAIL], counts[UNSUP], counts[SKIP]);
    if (n_bad == 0)
        printf("All instructions of the vectorized SEAL-Embedded encryption work.\n");
    else
    {
        printf("Instructions of the vectorized SEAL-Embedded encryption that do not work:\n");
        for (int k = 0; k < n_bad; k++) printf("  %-16s %s\n", bad_name[k], RES[bad_res[k]]);
    }
    return counts[FAIL] || counts[UNSUP] || counts[SKIP] ? EXIT_FAILURE : EXIT_SUCCESS;
}
