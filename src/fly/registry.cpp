// Every function under the address it had in SHOCK.EXE: tables and scripts of the game call by address.
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "functions.h"

namespace fly {

#undef FLY
#undef FLY_STACK
#define FLY(address, result, name, ...) {address, thunkOf<&name>, #name},
#define FLY_STACK(address, result, name, ...) {address, thunkOf<&name, true>, #name},
extern const Function functions[] = {
#include "functions.inc"
};
extern const int functionCount = sizeof(functions) / sizeof(functions[0]);

u32 callAddress(u32 address, const Regs& r) {
    static const auto map = [] {
        std::unordered_map<u32, Thunk> m;
        for (auto& f : functions) m[f.address] = f.thunk;
        return m;
    }();
    auto i = map.find(address);
    if (i != map.end()) return i->second(r);
    if (missing) return missing(address, r);
    throw std::runtime_error("flying mission: no function for address " + std::to_string(address));
}

}  // namespace fly
