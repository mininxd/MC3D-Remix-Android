#pragma once

#include <cstddef>
#include <cstdint>

namespace game::guest_fmt {

// Safely formats a guest printf format string reading arguments from guest stack
// slots starting at esp + first_arg_offset (e.g. 8 for cdecl (fmt, ...)).
// Translates %s pointers via guest base + bounds check so invalid/guest addresses
// never SIGSEGV host libc strlen/vsnprintf.
bool FormatGuestPrintf(const uint8_t* base, uint32_t esp, uint32_t fmt_va,
                       uint32_t first_arg_offset, char* out, size_t out_size);

}  // namespace game::guest_fmt
