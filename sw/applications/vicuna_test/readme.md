
# Vicuna Vector Extension Tests

This directory contains test applications for the Vicuna vector extension. The tests are adapted from the original Vicuna test suite.

## Source

These tests are derived from the [Vicuna project test directory](https://github.com/vproc/vicuna/tree/main/test).

## Test Structure

### vaadd_8.S

This assembly test performs vector addition on 8-bit data:

1. Load 8-bit vector data from memory
2. Add 1 to each element using the `vaadd.vx` instruction
3. Store the result back to memory
4. Return to the caller

## X-HEEP Integration Notes

- **C/C++ Entry Point Required**: X-HEEP's build system expects a C or C++ file as the main entry point. Assembly tests are compiled and linked with the C main function (see `main.c`).

- **Cache Removal**: The original `spill_cache` routine has been removed since X-HEEP does not feature a cache hierarchy. This simplifies the test and removes unnecessary memory operations.


