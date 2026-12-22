// The functions of the flying missions, each with the address it had in SHOCK.EXE.
#pragma once
#include "world.h"

// FLY(address, result, name, arguments). FLY_STACK: all arguments on the stack.
namespace fly {
#define FLY(address, result, name, ...) result name(__VA_ARGS__);
#define FLY_STACK FLY
#include "functions.inc"
#undef FLY

// For what the game keeps in memory as a pointer to a function.
namespace address {
#define FLY(address, result, name, ...) constexpr Fn name{address};
#include "functions.inc"
}  // namespace address
#undef FLY
#undef FLY_STACK
}  // namespace fly
