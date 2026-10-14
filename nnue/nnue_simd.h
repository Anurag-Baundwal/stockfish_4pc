/*
  Stockfish 4PC, a 4-Player Chess Engine derived from Stockfish
  NNUE Instruction Set Selection
*/

#ifndef NNUE_SIMD_H_INCLUDED
#define NNUE_SIMD_H_INCLUDED

// The NNUE code has AVX2 and NEON versions. NEON is used on 64-bit ARM only,
// because some of the instructions it needs don't exist on 32-bit ARM. With
// neither, the scalar code computes the same values.
#if defined(__AVX2__)
    #define NNUE_SIMD
    #define NNUE_AVX2
    #include <immintrin.h>
#elif defined(__ARM_NEON) && defined(__aarch64__)
    #define NNUE_SIMD
    #define NNUE_NEON
    #include <arm_neon.h>
#endif

#endif  // NNUE_SIMD_H_INCLUDED
