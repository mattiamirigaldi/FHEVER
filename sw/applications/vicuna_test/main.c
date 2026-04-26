// Copyright TU Wien
// Licensed under the Solderpad Hardware License v2.1, see LICENSE.txt for details
// SPDX-License-Identifier: Apache-2.0 WITH SHL-2.1

#include <stdio.h>

// Forward declaration of the assembly function
extern void vaadd_8_test(void);

int main(void) {
    printf("Starting vaadd_8 test...\n");
    
    // Call the assembly test function
    vaadd_8_test();
    
    printf("vaadd_8 test completed!\n");
    
    return 0;
}
