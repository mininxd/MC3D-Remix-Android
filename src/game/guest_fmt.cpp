#include "game/guest_fmt.h"

#include <algorithm>
#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "game/guest_mem_safe.h"

namespace game::guest_fmt {
namespace {

size_t ReadGuestCString(const uint8_t* base, uint32_t va, char* dst, size_t dst_cap, bool* ok) {
    if (ok) *ok = false;
    if (!base || !va || !dst || dst_cap == 0u || !game::safe_mem::CanAccess(va, 1u)) {
        if (dst && dst_cap > 0u) dst[0] = '\0';
        return 0u;
    }
    size_t len = 0u;
    while (len + 1u < dst_cap) {
        if (!game::safe_mem::CanAccess(va + static_cast<uint32_t>(len), 1u)) {
            break;
        }
        const char ch = static_cast<char>(base[va + len]);
        if (ch == '\0') {
            dst[len] = '\0';
            if (ok) *ok = true;
            return len;
        }
        dst[len++] = ch;
    }
    dst[len] = '\0';
    if (ok) *ok = (len > 0u);
    return len;
}

void AppendStr(char* out, size_t out_size, size_t& pos, const char* s) {
    if (!s || pos + 1u >= out_size) return;
    const size_t avail = out_size - 1u - pos;
    const size_t n = std::min(avail, std::strlen(s));
    std::memcpy(out + pos, s, n);
    pos += n;
    out[pos] = '\0';
}

uint32_t ReadStack32(const uint8_t* base, uint32_t esp, uint32_t& off) {
    const uint32_t va = esp + off;
    off += 4u;
    if (!base || !game::safe_mem::CanAccess(va, 4u)) return 0u;
    uint32_t v = 0u;
    std::memcpy(&v, base + va, 4u);
    return v;
}

}  // namespace

bool FormatGuestPrintf(const uint8_t* base, uint32_t esp, uint32_t fmt_va,
                       uint32_t first_arg_offset, char* out, size_t out_size) {
    if (!out || out_size == 0u) return false;
    out[0] = '\0';

    char fmt_buf[512];
    bool fmt_ok = false;
    const size_t fmt_len = ReadGuestCString(base, fmt_va, fmt_buf, sizeof(fmt_buf), &fmt_ok);
    if (!fmt_ok || fmt_len == 0u) return false;

    uint32_t arg_off = first_arg_offset;
    size_t pos = 0u;

    for (size_t i = 0u; fmt_buf[i] != '\0' && pos + 1u < out_size;) {
        if (fmt_buf[i] != '%') {
            out[pos++] = fmt_buf[i++];
            out[pos] = '\0';
            continue;
        }
        const size_t spec_start = i++;
        if (fmt_buf[i] == '%') {
            out[pos++] = '%';
            out[pos] = '\0';
            ++i;
            continue;
        }

        // Skip standard flags
        while (fmt_buf[i] == '-' || fmt_buf[i] == '+' || fmt_buf[i] == ' ' ||
               fmt_buf[i] == '#' || fmt_buf[i] == '0') {
            ++i;
        }
        // Width (support dynamic '*')
        bool width_dyn = false;
        int dyn_w = 0;
        if (fmt_buf[i] == '*') {
            width_dyn = true;
            dyn_w = static_cast<int>(ReadStack32(base, esp, arg_off));
            ++i;
        } else {
            while (fmt_buf[i] >= '0' && fmt_buf[i] <= '9') ++i;
        }
        // Precision (support dynamic '.*')
        bool prec_dyn = false;
        int dyn_p = 0;
        if (fmt_buf[i] == '.') {
            ++i;
            if (fmt_buf[i] == '*') {
                prec_dyn = true;
                dyn_p = static_cast<int>(ReadStack32(base, esp, arg_off));
                ++i;
            } else {
                while (fmt_buf[i] >= '0' && fmt_buf[i] <= '9') ++i;
            }
        }
        // Length modifiers
        int len_mod = 0;  // 0=default, 1=ll/I64
        if (fmt_buf[i] == 'l' && fmt_buf[i + 1] == 'l') {
            len_mod = 1;
            i += 2;
        } else if (fmt_buf[i] == 'I' && fmt_buf[i + 1] == '6' && fmt_buf[i + 2] == '4') {
            len_mod = 1;
            i += 3;
        } else if (fmt_buf[i] == 'h' && fmt_buf[i + 1] == 'h') {
            i += 2;
        } else if (fmt_buf[i] == 'l' || fmt_buf[i] == 'h' || fmt_buf[i] == 'z' ||
                   fmt_buf[i] == 't' || fmt_buf[i] == 'j' || fmt_buf[i] == 'L') {
            ++i;
        }

        const char conv = fmt_buf[i];
        if (conv == '\0') break;
        ++i;

        // Copy raw specifier for safe single-argument host formatting
        char spec[64];
        const size_t spec_len = std::min<size_t>(i - spec_start, sizeof(spec) - 1u);
        std::memcpy(spec, fmt_buf + spec_start, spec_len);
        spec[spec_len] = '\0';

        // Stop feeding extra args beyond a reasonable limit (safety against runaway formats)
        if (arg_off > first_arg_offset + 64u) {
            AppendStr(out, out_size, pos, "<arg_limit>");
            break;
        }

        char piece[512];
        piece[0] = '\0';

        switch (conv) {
            case 's': {
                const uint32_t s_va = ReadStack32(base, esp, arg_off);
                if (!s_va) {
                    std::snprintf(piece, sizeof(piece), "(null)");
                } else {
                    char str_buf[256];
                    bool s_ok = false;
                    ReadGuestCString(base, s_va, str_buf, sizeof(str_buf), &s_ok);
                    if (!s_ok) {
                        std::snprintf(piece, sizeof(piece), "<bad_ptr:0x%08X>", s_va);
                    } else if (width_dyn && prec_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_w, dyn_p, str_buf);
                    } else if (width_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_w, str_buf);
                    } else if (prec_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_p, str_buf);
                    } else {
                        std::snprintf(piece, sizeof(piece), spec, str_buf);
                    }
                }
                break;
            }
            case 'c': {
                const int ch = static_cast<int>(ReadStack32(base, esp, arg_off) & 0xFFu);
                if (width_dyn && prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, dyn_p, ch);
                else if (width_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, ch);
                else if (prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_p, ch);
                else std::snprintf(piece, sizeof(piece), spec, ch);
                break;
            }
            case 'd':
            case 'i': {
                if (len_mod == 1) {
                    const uint64_t lo = ReadStack32(base, esp, arg_off);
                    const uint64_t hi = ReadStack32(base, esp, arg_off);
                    const auto v = static_cast<int64_t>(lo | (hi << 32));
                    std::snprintf(piece, sizeof(piece), "%" PRId64, v);
                } else {
                    const auto v = static_cast<int32_t>(ReadStack32(base, esp, arg_off));
                    if (width_dyn && prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, dyn_p, v);
                    else if (width_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, v);
                    else if (prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_p, v);
                    else std::snprintf(piece, sizeof(piece), spec, v);
                }
                break;
            }
            case 'u':
            case 'x':
            case 'X':
            case 'o':
            case 'p': {
                if (len_mod == 1 && conv != 'p') {
                    const uint64_t lo = ReadStack32(base, esp, arg_off);
                    const uint64_t hi = ReadStack32(base, esp, arg_off);
                    const uint64_t v = lo | (hi << 32);
                    std::snprintf(piece, sizeof(piece),
                                  conv == 'X' ? "%" PRIX64 : (conv == 'x' ? "%" PRIx64 : (conv == 'o' ? "%" PRIo64 : "%" PRIu64)),
                                  v);
                } else {
                    const uint32_t v = ReadStack32(base, esp, arg_off);
                    if (conv == 'p') {
                        std::snprintf(piece, sizeof(piece), "0x%08X", v);
                    } else if (width_dyn && prec_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_w, dyn_p, v);
                    } else if (width_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_w, v);
                    } else if (prec_dyn) {
                        std::snprintf(piece, sizeof(piece), spec, dyn_p, v);
                    } else {
                        std::snprintf(piece, sizeof(piece), spec, v);
                    }
                }
                break;
            }
            case 'f':
            case 'F':
            case 'e':
            case 'E':
            case 'g':
            case 'G': {
                const uint64_t lo = ReadStack32(base, esp, arg_off);
                const uint64_t hi = ReadStack32(base, esp, arg_off);
                const uint64_t bits = lo | (hi << 32);
                double d = 0.0;
                std::memcpy(&d, &bits, sizeof(d));
                if (width_dyn && prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, dyn_p, d);
                else if (width_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_w, d);
                else if (prec_dyn) std::snprintf(piece, sizeof(piece), spec, dyn_p, d);
                else std::snprintf(piece, sizeof(piece), spec, d);
                break;
            }
            case 'n':
                (void)ReadStack32(base, esp, arg_off);
                break;
            default:
                AppendStr(out, out_size, pos, spec);
                continue;
        }
        AppendStr(out, out_size, pos, piece);
    }

    return true;
}

}  // namespace game::guest_fmt
