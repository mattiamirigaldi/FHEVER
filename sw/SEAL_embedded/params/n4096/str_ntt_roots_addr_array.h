#pragma once

#include "defines.h"

#if defined(SE_DATA_FROM_CODE_COPY) || defined(SE_DATA_FROM_CODE_DIRECT)

#include <stdint.h>

#ifdef SE_NTT_REG
   #include "str_ntt_roots_4096_1053818881.h"
   #include "str_ntt_roots_4096_1054015489.h"
   #include "str_ntt_roots_4096_1054212097.h"
#elif defined(SE_NTT_FAST)
   #include "str_ntt_fast_roots_4096_1053818881.h"
   #include "str_ntt_fast_roots_4096_1054015489.h"
   #include "str_ntt_fast_roots_4096_1054212097.h"
#endif

ZZ* ntt_roots_addr[3] =
{
  &(((ZZ*)(ntt_roots_save_prime0))[0]),
  &(((ZZ*)(ntt_roots_save_prime1))[0]),
  &(((ZZ*)(ntt_roots_save_prime2))[0])
};

#endif
