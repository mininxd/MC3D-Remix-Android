// Native ARM64 HLE replacements for MC3D Remix's hottest unhooked MSVC XBE CRT routines.
// Every symbol, calling convention, stack adjustment, and return-register contract is
// verified directly against generated/game/x86_recomp.43.cpp.
#include "game/mod_cars.h"
#include "cpu/x86_ops.h"

#include <climits>
#include <cstdint>
#include <cstring>

// sub_002DAE60: _ftol2 (842 call sites)
// Pops x87 ST(0), truncates toward zero to signed 64-bit integer in EDX:EAX (INT64_MIN on overflow/NaN).
X86_FUNC(sub_002DAE60) {
    (void)base;
    const double v = X87_ST(0);
    x87_pop(ctx);
    int64_t r;
    if (v >= -9223372036854775808.0 && v < 9223372036854775808.0) {
        r = static_cast<int64_t>(v);
    } else {
        r = INT64_MIN;
    }
    ctx.eax = static_cast<uint32_t>(r);
    ctx.edx = static_cast<uint32_t>(static_cast<uint64_t>(r) >> 32);
    ctx.esp += 4u;
}

// sub_002DB20D: _stricmp (685 call sites, cdecl)
// ASCII case-insensitive comparison returning <0, 0, >0 in EAX.
X86_FUNC(sub_002DB20D) {
    // The showroom compares model names to decide whether a stock car is owned.
    if ((X86_MEM32(ctx.esp) == 0x145B17u || X86_MEM32(ctx.esp) == 0x145B88u) &&
        game::mods::cars::IgnoreOwnershipComparison(X86_MEM32(ctx.esp + 8))) {
        ctx.eax = 1;
        ctx.esp += 4;
        return;
    }
    const auto* s1 = reinterpret_cast<const uint8_t*>(base + X86_MEM32(ctx.esp + 4u));
    const auto* s2 = reinterpret_cast<const uint8_t*>(base + X86_MEM32(ctx.esp + 8u));
    int32_t diff = 0;
    for (;;) {
        uint8_t c1 = *s1++;
        uint8_t c2 = *s2++;
        if (c1 != c2) {
            if (c1 >= 'A' && c1 <= 'Z') c1 = static_cast<uint8_t>(c1 + 32u);
            if (c2 >= 'A' && c2 <= 'Z') c2 = static_cast<uint8_t>(c2 + 32u);
            if (c1 != c2) {
                diff = static_cast<int32_t>(c1) - static_cast<int32_t>(c2);
                break;
            }
        }
        if (c1 == 0u) break;
    }
    ctx.eax = static_cast<uint32_t>(diff);
    ctx.esp += 4u;
}

// sub_002DB430: _chkstk / _alloca_probe (541 call sites)
// Guest thread stacks are committed upfront by host memory; adjust ESP by EAX without probing pages.
X86_FUNC(sub_002DB430) {
    if (ctx.eax != 0u) {
        const uint32_t ret_addr = X86_MEM32(ctx.esp);
        ctx.esp = ctx.esp + 4u - ctx.eax;
        ctx.eax = ret_addr;
    } else {
        ctx.esp += 4u;
    }
}

// sub_002DB9DB: wcslen on 16-bit Xbox UTF-16LE strings (204 call sites, cdecl)
X86_FUNC(sub_002DB9DB) {
    const uint32_t p = X86_MEM32(ctx.esp + 4u);
    uint32_t len = 0u;
    while (X86_MEM16(p + len * 2u) != 0u) {
        ++len;
    }
    ctx.eax = len;
    ctx.esp += 4u;
}

// sub_002DBE10: strncmp (81 call sites, cdecl)
X86_FUNC(sub_002DBE10) {
    const uint32_t s1_va = X86_MEM32(ctx.esp + 4u);
    const uint32_t s2_va = X86_MEM32(ctx.esp + 8u);
    const uint32_t n = X86_MEM32(ctx.esp + 12u);
    if (n == 0u) {
        ctx.eax = 0u;
    } else {
        const int r = std::strncmp(reinterpret_cast<const char*>(base + s1_va),
                                   reinterpret_cast<const char*>(base + s2_va), n);
        ctx.eax = static_cast<uint32_t>(r < 0 ? -1 : (r > 0 ? 1 : 0));
    }
    ctx.esp += 4u;
}

// sub_002DBBC0: strstr (68 call sites, cdecl)
X86_FUNC(sub_002DBBC0) {
    const uint32_t h_va = X86_MEM32(ctx.esp + 4u);
    const uint32_t n_va = X86_MEM32(ctx.esp + 8u);
    const char* h = reinterpret_cast<const char*>(base + h_va);
    const char* n = reinterpret_cast<const char*>(base + n_va);
    const char* found = std::strstr(h, n);
    ctx.eax = found ? (h_va + static_cast<uint32_t>(found - h)) : 0u;
    ctx.esp += 4u;
}

// sub_002DBC60: strchr (62 call sites, cdecl)
X86_FUNC(sub_002DBC60) {
    const uint32_t s_va = X86_MEM32(ctx.esp + 4u);
    const uint8_t ch = static_cast<uint8_t>(X86_MEM32(ctx.esp + 8u));
    const char* s = reinterpret_cast<const char*>(base + s_va);
    const char* found = std::strchr(s, static_cast<int>(ch));
    ctx.eax = found ? (s_va + static_cast<uint32_t>(found - s)) : 0u;
    ctx.esp += 4u;
}

// sub_002DB2B0: strncpy (58 call sites, cdecl)
X86_FUNC(sub_002DB2B0) {
    const uint32_t dst_va = X86_MEM32(ctx.esp + 4u);
    const uint32_t src_va = X86_MEM32(ctx.esp + 8u);
    const uint32_t n = X86_MEM32(ctx.esp + 12u);
    if (n != 0u) {
        std::strncpy(reinterpret_cast<char*>(base + dst_va),
                     reinterpret_cast<const char*>(base + src_va), n);
    }
    ctx.eax = dst_va;
    ctx.esp += 4u;
}

// sub_002DB480: _allmul (50 call sites, stdcall ret 0x10)
X86_FUNC(sub_002DB480) {
    const uint64_t a = X86_MEM64(ctx.esp + 4u);
    const uint64_t b = X86_MEM64(ctx.esp + 12u);
    const uint64_t p = a * b;
    ctx.eax = static_cast<uint32_t>(p);
    ctx.edx = static_cast<uint32_t>(p >> 32);
    ctx.esp += 20u;
}

// sub_002DB9BF: wcscpy on 16-bit Xbox UTF-16LE strings (46 call sites, cdecl)
X86_FUNC(sub_002DB9BF) {
    const uint32_t dst_va = X86_MEM32(ctx.esp + 4u);
    const uint32_t src_va = X86_MEM32(ctx.esp + 8u);
    uint32_t i = 0u;
    for (;;) {
        const uint16_t ch = X86_MEM16(src_va + i * 2u);
        X86_MEM16(dst_va + i * 2u) = ch;
        if (ch == 0u) break;
        ++i;
    }
    ctx.eax = dst_va;
    ctx.esp += 4u;
}

// sub_002DB958: wcsncpy on 16-bit Xbox UTF-16LE strings (39 call sites, cdecl)
X86_FUNC(sub_002DB958) {
    const uint32_t dst_va = X86_MEM32(ctx.esp + 4u);
    const uint32_t src_va = X86_MEM32(ctx.esp + 8u);
    const uint32_t n = X86_MEM32(ctx.esp + 12u);
    uint32_t i = 0u;
    for (; i < n; ++i) {
        const uint16_t ch = X86_MEM16(src_va + i * 2u);
        X86_MEM16(dst_va + i * 2u) = ch;
        if (ch == 0u) {
            ++i;
            break;
        }
    }
    if (i < n) {
        std::memset(base + dst_va + i * 2u, 0, size_t(n - i) * 2u);
    }
    ctx.eax = dst_va;
    ctx.esp += 4u;
}
