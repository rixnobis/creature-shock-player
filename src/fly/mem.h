// The memory of the flying missions.
//
// Their levels are data in SHOCK.EXE: object descriptions, flight paths, 3D models and a small script language, all
// linked by pointers. Rather than convert that web, the program's image is loaded at its own addresses and our code
// works on it in place. A pointer inside this memory is a 32-bit Ptr; our functions take ordinary C++ pointers.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <type_traits>
#include <utility>
#include <vector>

namespace fly {

using u8 = uint8_t;
using i8 = int8_t;
using u16 = uint16_t;
using i16 = int16_t;
using u32 = uint32_t;
using i32 = int32_t;

constexpr u32 MemSize = 0x1000000;   // 16 MB
constexpr u32 HeapStart = 0x200000;  // above the program's image
constexpr u32 HeapEnd = 0xe00000;
extern u8 mem[MemSize];

// Address of something that lives in this memory; 0 for a null pointer.
// It goes by integers, so that a compiler does not take it for a promise that p points into `mem`.
inline u32 addressOf(const void* p) { return p ? u32(reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(mem)) : 0; }

template <class T>
struct Ptr {
    u32 a;
    Ptr() = default;
    Ptr(T* p) : a(addressOf(p)) {}
    static Ptr at(u32 address) {
        Ptr p;
        p.a = address;
        return p;
    }
    T* get() const { return a ? reinterpret_cast<T*>(mem + a) : nullptr; }
    operator T*() const { return get(); }
    // Address 0 reads as zeros, as it did for the original.
    T* operator->() const { return reinterpret_cast<T*>(mem + a); }
};

// A function pointer in this memory: the address the function had in SHOCK.EXE. call() finds ours.
struct Fn {
    u32 a;
    explicit operator bool() const { return a != 0; }
};

struct Regs {
    u32 r[4];          // EAX EDX EBX ECX: the first four arguments
    const u32* stack;  // the rest
};
using Thunk = u32 (*)(const Regs&);

struct Function {
    u32 address;
    Thunk thunk;
    const char* name;
};
u32 callAddress(u32 address, const Regs& r);
extern u32 (*missing)(u32 address, const Regs& r);  // called for an address we have no function for

namespace detail {
template <class T>
u32 toWord(T v) {
    if constexpr (std::is_pointer_v<T>)
        return addressOf(v);
    else if constexpr (std::is_class_v<T>)
        return v.a;
    else
        return u32(v);
}
template <class T>
T fromWord(u32 v) {
    if constexpr (std::is_void_v<T>)
        return;
    else if constexpr (std::is_pointer_v<T>)
        return v ? reinterpret_cast<T>(mem + v) : nullptr;
    else if constexpr (std::is_same_v<T, bool>)
        return (v & 0xff) != 0;
    else if constexpr (std::is_class_v<T>) {
        T t;
        t.a = v;
        return t;
    } else
        return T(v);
}
inline u32 argument(const Regs& r, int i, bool onStack) {
    return onStack ? r.stack[i] : i < 4 ? r.r[i] : r.stack[i - 4];
}
template <auto F, bool OnStack, class R, class... A, int... I>
u32 thunk(R (*)(A...), const Regs& r, std::integer_sequence<int, I...>) {
    if constexpr (std::is_void_v<R>) {
        F(fromWord<A>(argument(r, I, OnStack))...);
        return 0;
    } else
        return toWord(F(fromWord<A>(argument(r, I, OnStack))...));
}
}  // namespace detail

template <auto F, bool OnStack = false>
u32 thunkOf(const Regs& r) {
    return []<class R, class... A>(R (*f)(A...), const Regs& r) {
        return detail::thunk<F, OnStack>(f, r, std::make_integer_sequence<int, sizeof...(A)>());
    }(F, r);
}

template <class R = void, class... A>
R call(Fn f, A... args) {
    u32 w[sizeof...(A) + 16] = {detail::toWord(args)...};
    return detail::fromWord<R>(callAddress(f.a, Regs{{w[0], w[1], w[2], w[3]}, w + 4}));
}
// The same for a function that takes all its arguments on the stack.
template <class R = void, class... A>
R callStack(Fn f, A... args) {
    u32 w[sizeof...(A) + 16] = {detail::toWord(args)...};
    return detail::fromWord<R>(callAddress(f.a, Regs{{0, 0, 0, 0}, w}));
}

// A variable of the original at its own address.
template <class T>
T& at(u32 address) {
    return *reinterpret_cast<T*>(mem + address);
}
#define FLY_VAR(type, name, address) inline type& name = *reinterpret_cast<type*>(mem + address)

// A local variable with an address in this memory, for functions that are called by address: an ordinary local has
// none. The space above the heap is used as a stack.
inline u32 localTop = HeapEnd + 0x80000;
template <class T>
class Local {
  public:
    Local() : address_(localTop) {
        localTop += (sizeof(T) + 15) & ~15u;
        memset(static_cast<void*>(get()), 0, sizeof(T));
    }
    ~Local() { localTop = address_; }
    Local(const Local&) = delete;
    Local& operator=(const Local&) = delete;
    T* get() const { return &at<T>(address_); }
    T* operator->() const { return get(); }
    T& operator*() const { return *get(); }

  private:
    u32 address_;
};

// The original's malloc, calloc and free.
void* allocate(u32 bytes);
void* allocateClear(u32 bytes);
void release(void* p);

struct Heap {
    u32 top = HeapStart;
    std::map<u32, u32> size;
    std::map<u32, std::vector<u32>> free;
};
Heap& theHeap();

// 0x4d0a0
i32 random();
void seedRandom(u32 seed);

// A file of the game: 8 = FLY, 0x13 = VOC.
struct File {
    const u8* data;
    u32 size;
};
File readFile(int directory, const char* name);
void playSound(const u8* voc, int priority);  // 0x188f4
void loopSound(const u8* voc, int priority);  // 0x1893f

}  // namespace fly
