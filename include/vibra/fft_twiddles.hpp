#ifndef VIBRA_PORTABLE_FFT_TWIDDLES_HPP
#define VIBRA_PORTABLE_FFT_TWIDDLES_HPP

#include <array>
#include <cstddef>

namespace vibra::portable {

// Native 128-point CStatFFTW coefficients, decoded as binary64 from the
// cosines/sines blobs of four pipeline traces. Every trace contains the same
// 128 bit patterns. The table is fixed at compile time, so the portable
// transform does not call the host's trigonometric library at run time.
//
// For coefficient k, cosine[k] and sine[k] describe a clockwise angle of
// 2*pi*k/128. The negative zero in sine[0] is native and intentionally kept.
struct FftTwiddles128 {
    std::array<double, 64> cosine;
    std::array<double, 64> sine;
};

inline const FftTwiddles128& observed_fft_twiddles_128() noexcept {
    static constexpr FftTwiddles128 table{
        {
            0x1.0000000000000p+0, 0x1.ff621e3796d7ep-1, 0x1.fd88da3d12526p-1, 0x1.fa7557f08a517p-1,
            0x1.f6297cff75cb0p-1, 0x1.f0a7efb9230d7p-1, 0x1.e9f4156c62ddap-1, 0x1.e212104f686e5p-1,
            0x1.d906bcf328d46p-1, 0x1.ced7af43cc773p-1, 0x1.c38b2f180bdb1p-1, 0x1.b728345196e3ep-1,
            0x1.a9b66290ea1a3p-1, 0x1.9b3e047f38741p-1, 0x1.8bc806b151741p-1, 0x1.7b5df226aafb0p-1,
            0x1.6a09e667f3bcdp-1, 0x1.57d69348cec9fp-1, 0x1.44cf325091dd6p-1, 0x1.30ff7fce17036p-1,
            0x1.1c73b39ae68c9p-1, 0x1.073879922ffedp-1, 0x1.e2b5d3806f63ep-2, 0x1.b5d1009e15cc2p-2,
            0x1.87de2a6aea964p-2, 0x1.58f9a75ab1fddp-2, 0x1.294062ed59f05p-2, 0x1.f19f97b215f1ep-3,
            0x1.8f8b83c69a60dp-3, 0x1.2c8106e8e613ap-3, 0x1.917a6bc29b438p-4, 0x1.91f65f10dd824p-5,
            0x1.1a62633145c07p-54, -0x1.91f65f10dd813p-5, -0x1.917a6bc29b42fp-4, -0x1.2c8106e8e6136p-3,
            -0x1.8f8b83c69a608p-3, -0x1.f19f97b215f1ap-3, -0x1.294062ed59f02p-2, -0x1.58f9a75ab1fdbp-2,
            -0x1.87de2a6aea962p-2, -0x1.b5d1009e15cbcp-2, -0x1.e2b5d3806f63cp-2, -0x1.073879922ffecp-1,
            -0x1.1c73b39ae68c6p-1, -0x1.30ff7fce17035p-1, -0x1.44cf325091dd5p-1, -0x1.57d69348ceca0p-1,
            -0x1.6a09e667f3bccp-1, -0x1.7b5df226aafadp-1, -0x1.8bc806b151741p-1, -0x1.9b3e047f38740p-1,
            -0x1.a9b66290ea1a4p-1, -0x1.b728345196e3dp-1, -0x1.c38b2f180bdb0p-1, -0x1.ced7af43cc773p-1,
            -0x1.d906bcf328d46p-1, -0x1.e212104f686e4p-1, -0x1.e9f4156c62ddap-1, -0x1.f0a7efb9230d7p-1,
            -0x1.f6297cff75cb0p-1, -0x1.fa7557f08a517p-1, -0x1.fd88da3d12525p-1, -0x1.ff621e3796d7ep-1,
        },
        {
            -0x0.0p+0, -0x1.91f65f10dd814p-5, -0x1.917a6bc29b42cp-4, -0x1.2c8106e8e613ap-3,
            -0x1.8f8b83c69a60ap-3, -0x1.f19f97b215f1ap-3, -0x1.294062ed59f05p-2, -0x1.58f9a75ab1fddp-2,
            -0x1.87de2a6aea963p-2, -0x1.b5d1009e15cc0p-2, -0x1.e2b5d3806f63bp-2, -0x1.073879922ffedp-1,
            -0x1.1c73b39ae68c8p-1, -0x1.30ff7fce17035p-1, -0x1.44cf325091dd6p-1, -0x1.57d69348cec9fp-1,
            -0x1.6a09e667f3bcdp-1, -0x1.7b5df226aafafp-1, -0x1.8bc806b151740p-1, -0x1.9b3e047f38740p-1,
            -0x1.a9b66290ea1a3p-1, -0x1.b728345196e3ep-1, -0x1.c38b2f180bdb0p-1, -0x1.ced7af43cc773p-1,
            -0x1.d906bcf328d46p-1, -0x1.e212104f686e5p-1, -0x1.e9f4156c62ddbp-1, -0x1.f0a7efb9230d7p-1,
            -0x1.f6297cff75cb0p-1, -0x1.fa7557f08a517p-1, -0x1.fd88da3d12525p-1, -0x1.ff621e3796d7ep-1,
            -0x1.0000000000000p+0, -0x1.ff621e3796d7ep-1, -0x1.fd88da3d12526p-1, -0x1.fa7557f08a517p-1,
            -0x1.f6297cff75cb0p-1, -0x1.f0a7efb9230d7p-1, -0x1.e9f4156c62ddbp-1, -0x1.e212104f686e5p-1,
            -0x1.d906bcf328d46p-1, -0x1.ced7af43cc774p-1, -0x1.c38b2f180bdb1p-1, -0x1.b728345196e3ep-1,
            -0x1.a9b66290ea1a4p-1, -0x1.9b3e047f38741p-1, -0x1.8bc806b151742p-1, -0x1.7b5df226aafaep-1,
            -0x1.6a09e667f3bcdp-1, -0x1.57d69348ceca1p-1, -0x1.44cf325091dd6p-1, -0x1.30ff7fce17036p-1,
            -0x1.1c73b39ae68c8p-1, -0x1.073879922ffeep-1, -0x1.e2b5d3806f63ep-2, -0x1.b5d1009e15cbfp-2,
            -0x1.87de2a6aea965p-2, -0x1.58f9a75ab1fe2p-2, -0x1.294062ed59f06p-2, -0x1.f19f97b215f21p-3,
            -0x1.8f8b83c69a617p-3, -0x1.2c8106e8e613cp-3, -0x1.917a6bc29b43cp-4, -0x1.91f65f10dd80dp-5,
        },
    };
    return table;
}

} // namespace vibra::portable

#endif
