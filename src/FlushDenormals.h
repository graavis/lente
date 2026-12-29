// While one of these exists, the processor treats vanishingly small numbers as zero, which keeps a fading sound cheap.
#pragma once
#include <cstdint>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

namespace lente {
class FlushDenormals {
public:
    FlushDenormals(const FlushDenormals&) = delete; FlushDenormals& operator=(const FlushDenormals&) = delete;
#if defined(__SSE__) || defined(_M_X64)
    FlushDenormals() : before_(_mm_getcsr()) { _mm_setcsr(before_ | 0x8040); }
    ~FlushDenormals() { _mm_setcsr(before_); }
private:
    unsigned before_;
#elif defined(__aarch64__)
    FlushDenormals() { __asm__ volatile("mrs %0, fpcr" : "=r"(before_)); __asm__ volatile("msr fpcr, %0" :: "r"(before_ | (1ull << 24))); }
    ~FlushDenormals() { __asm__ volatile("msr fpcr, %0" :: "r"(before_)); }
private:
    uint64_t before_;
#else
    FlushDenormals() {}
#endif
};
} // namespace lente
