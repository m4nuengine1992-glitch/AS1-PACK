#include <cmath>
#include <cstdio>

static float run(int poles, float cutoff, float hz)
{
    const float fs = 192000.0f;
    const float alpha = std::exp(-2.0f * 3.14159265f * cutoff / fs);
    float lowL[4] {}, lowR[4] {};
    float maxL = 0.0f;
    const int n = 96000;
    for (int i = 0; i < n; ++i)
    {
        const float x = 0.4f * std::sin(2.0f * 3.14159265f * hz * (float) i / fs);
        float left = x;
        float right = -x;
        float stageL = left;
        float stageR = right;
        for (int pole = 0; pole < poles; ++pole)
        {
            lowL[pole] = alpha * lowL[pole] + (1.0f - alpha) * stageL;
            lowR[pole] = alpha * lowR[pole] + (1.0f - alpha) * stageR;
            stageL = lowL[pole];
            stageR = lowR[pole];
        }
        const float lowMono = 0.5f * (stageL + stageR);
        left += lowMono - stageL;
        right += lowMono - stageR;
        if (i > 48000)
            maxL = std::fmax(maxL, std::fabs(left));
    }
    return maxL;
}

int main()
{
    const int poles[] { 1, 2, 3 };
    const float cutoffs[] { 120.0f, 180.0f, 250.0f };
    for (int pole : poles)
        for (float cutoff : cutoffs)
            std::printf("poles %d cutoff %.0f peak50 %.4f peak2k %.4f\n",
                pole, cutoff, run(pole, cutoff, 50.0f), run(pole, cutoff, 2000.0f));
}
