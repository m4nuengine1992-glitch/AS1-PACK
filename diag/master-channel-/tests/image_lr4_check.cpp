#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace
{
using C = std::complex<double>;
struct Biquad { double b0, b1, b2, a1, a2; };

Biquad butterworth(double sampleRate, double frequency, bool highpass)
{
    const double w = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
    const double c = std::cos(w);
    const double alpha = std::sin(w) / (2.0 * 0.7071067811865476);
    const double a0 = 1.0 + alpha;
    const double a1 = -2.0 * c / a0;
    const double a2 = (1.0 - alpha) / a0;
    if (highpass)
        return { (1.0 + c) * 0.5 / a0, -(1.0 + c) / a0, (1.0 + c) * 0.5 / a0, a1, a2 };
    return { (1.0 - c) * 0.5 / a0, (1.0 - c) / a0, (1.0 - c) * 0.5 / a0, a1, a2 };
}

C response(const Biquad& b, double frequency, double sampleRate)
{
    const C z1 = std::polar(1.0, -2.0 * 3.14159265358979323846 * frequency / sampleRate);
    const C z2 = z1 * z1;
    return (b.b0 + b.b1 * z1 + b.b2 * z2) / (1.0 + b.a1 * z1 + b.a2 * z2);
}

C lr4(const Biquad& b, double frequency, double sampleRate)
{
    const C h = response(b, frequency, sampleRate);
    return h * h;
}

C allpass(const Biquad& b, double frequency, double sampleRate)
{
    const C z1 = std::polar(1.0, -2.0 * 3.14159265358979323846 * frequency / sampleRate);
    const C z2 = z1 * z1;
    return (b.a2 + b.a1 * z1 + z2) / (1.0 + b.a1 * z1 + b.a2 * z2);
}

}

int main()
{
    constexpr double fs = 384000.0;
    const auto lowLp = butterworth(fs, 180.0, false);
    const auto lowHp = butterworth(fs, 180.0, true);
    const auto highLp = butterworth(fs, 2500.0, false);
    const auto highHp = butterworth(fs, 2500.0, true);
    double worstBass = 0.0;
    double worstThreeBand = 0.0;
    for (int i = 0; i <= 600; ++i)
    {
        const double hz = 20.0 * std::pow(1000.0, (double)i / 600.0);
        const C bassSum = lr4(lowLp, hz, fs) + lr4(lowHp, hz, fs);
        const C apLow = allpass(highLp, hz, fs);
        const C low = apLow * lr4(lowLp, hz, fs);
        const C highPassedLow = lr4(lowHp, hz, fs);
        const C mid = lr4(highLp, hz, fs) * highPassedLow;
        const C high = lr4(highHp, hz, fs) * highPassedLow;
        const C sum = low + mid + high;
        worstBass = std::max(worstBass, std::abs(std::abs(bassSum) - 1.0));
        worstThreeBand = std::max(worstThreeBand, std::abs(std::abs(sum) - 1.0));
    }
    std::printf("Bass LR4 complementary magnitude error: %.9f\n", worstBass);
    std::printf("Three-band LR4 magnitude error: %.9f\n", worstThreeBand);
    const bool passed = worstBass < 1.0e-8 && worstThreeBand < 1.0e-8;
    std::printf("image_lr4_check: %s\n", passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}
