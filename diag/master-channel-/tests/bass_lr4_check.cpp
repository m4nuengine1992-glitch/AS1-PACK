#include <cmath>
#include <cstdio>

int main()
{
    const float fs = 192000.0f;
    const float hz = 120.0f;
    const float w = 6.28318530718f * hz / fs;
    const float cosine = std::cos(w);
    const float sine = std::sin(w);
    const float alpha = sine / (2.0f * 0.70710678f);
    const float a0 = 1.0f + alpha;
    const float b0 = ((1.0f - cosine) * 0.5f) / a0;
    const float b1 = (1.0f - cosine) / a0;
    const float b2 = b0;
    const float a1 = (-2.0f * cosine) / a0;
    const float a2 = (1.0f - alpha) / a0;
    float z1[2] {}, z2[2] {};
    double peak = 0.0;
    for (int i = 0; i < 192000; ++i)
    {
        float sample = 0.4f * std::sin(6.28318530718f * 60.0f * (float) i / fs);
        for (int stage = 0; stage < 2; ++stage)
        {
            const float output = b0 * sample + z1[stage];
            z1[stage] = b1 * sample - a1 * output + z2[stage];
            z2[stage] = b2 * sample - a2 * output;
            sample = output;
        }
        if (i > 96000)
            peak = std::fmax(peak, std::fabs(sample));
    }
    std::printf("lr4 60Hz peak %.6f b0 %.6f a1 %.6f a2 %.6f\n", peak, b0, a1, a2);
    return 0;
}
