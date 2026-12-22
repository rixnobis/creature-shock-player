#pragma once
#include "types.h"

// FLY(address in SHOCK.EXE, result, name, arguments). FLY_STACK: all arguments on the stack.
#define FLY(address, result, name, ...) result name(__VA_ARGS__);
#define FLY_STACK(address, result, name, ...) result name(__VA_ARGS__);
namespace fly {
#include "functions.inc"
}
