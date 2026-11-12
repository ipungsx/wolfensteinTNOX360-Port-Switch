#pragma once

// The generated tree comes from the stock ReXGlue 0.10.0 generator. GCC wants the alias attributes after the
// extern "C" declaration, where the stock generator puts them before it (as F.E.A.R. NX does for its tree).
#if defined(__GNUC__) && !defined(__clang__)
#define DEFINE_REX_FUNC(name)                                 \
  extern "C" REX_FUNC(name)                                   \
      __attribute__((alias("__imp__" #name), weak, noinline)); \
  REX_EXTERN(__imp__##name)
#endif

#include "wtno_pch.h"
