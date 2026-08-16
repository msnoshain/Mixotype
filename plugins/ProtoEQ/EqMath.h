#pragma once

#include <JuceHeader.h>

// ProtoEQ 的滤波器系数数学（头文件内联，处理器与编辑器共用同一份系数函数，
// 保证音频路径与编辑器绘制的理论频响曲线严格一致）：
// - 频段类型 → 展开为 1~8 个串联 biquad 级（a0 归一化为 1）
// - bell 用 RBJ peaking；shelf/cut 按斜率展开为 n 个一阶级（每级 6 dB/oct）
// - 编辑器用 evalMagnitude 逐点计算 |H(f)| 绘制响应曲线

namespace proto_eq
{

// 频段类型（与 APVTS band*_type 参数索引一一对应，勿乱序）
enum class BandType
{
    off = 0,
    bell,      // 钟形（peaking），Q 生效
    lowShelf,  // 低架
    highShelf, // 高架
    lowCut,    // 低切（增益不适用）
    highCut    // 高切（增益不适用）
};

struct BiquadCoeffs
{
    float b0, b1, b2, a1, a2; // a0 已归一化为 1
};

// 一频段最多展开的 biquad 级数：48 dB/oct = 8 个一阶级
inline constexpr int maxBandStages = 8;

// 计算一个频段展开后的全部 biquad 级系数（串联），返回级数（0 = Off/旁通）。
// - bell: 1 级 RBJ peaking（Q 生效，slope 忽略）
// - shelf: slope/6 个一阶架式级联，每级增益均分（级联后总增益与目标一致）
// - cut: slope/6 个一阶低通/高通级联
inline int makeBandCoefficients (double sampleRate, BandType type, float freqHz, float gainDb,
                                 float q, float slopeDbPerOct, BiquadCoeffs* out)
{
    // 频率钳制到安全范围：接近 Nyquist 时一阶双线性变换极点趋近单位圆
    const auto fc = jlimit (20.0f, float (sampleRate * 0.49), freqHz);
    const auto slope = jlimit (6.0f, 48.0f, slopeDbPerOct);
    const auto numStages = jmax (1, (int) (slope / 6.0f));

    switch (type)
    {
        case BandType::bell:
        {
            // RBJ cookbook peaking EQ
            const auto w0 = juce::MathConstants<float>::twoPi * fc / float (sampleRate);
            const auto alpha = std::sin (w0) / (2.0f * jmax (0.1f, q));
            const auto a = std::pow (10.0f, gainDb / 40.0f);
            const auto b0 = 1.0f + alpha * a;
            const auto b1 = -2.0f * std::cos (w0);
            const auto b2 = 1.0f - alpha * a;
            const auto a0 = 1.0f + alpha / a;
            const auto a1 = -2.0f * std::cos (w0);
            const auto a2 = 1.0f - alpha / a;
            out[0] = { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
            return 1;
        }

        case BandType::lowShelf:
        case BandType::highShelf:
        {
            // 一阶架式滤波器（双线性变换解析推导）级联：k = π·fc/fs。
            // 每级增益 g = G^(1/n)，级联后低频端（low shelf）/高频端（high shelf）
            // 总增益等于目标，过渡带斜率为 n × 6 dB/oct。
            const auto k = juce::MathConstants<float>::pi * fc / float (sampleRate);
            const auto gainPerStage = std::pow (10.0f, gainDb / (20.0f * numStages));
            const auto rootG = std::sqrt (gainPerStage);

            for (int i = 0; i < numStages; ++i)
            {
                if (type == BandType::lowShelf)
                {
                    // H(z) = [(1/k + √G) + (√G - 1/k)z⁻¹] / [(1/k + 1/√G) + (1/√G - 1/k)z⁻¹]
                    const auto d = 1.0f / k + 1.0f / rootG;
                    out[i] = { (1.0f / k + rootG) / d, (rootG - 1.0f / k) / d, 0.0f,
                               (1.0f / rootG - 1.0f / k) / d, 0.0f };
                }
                else
                {
                    // H(z) = G·[(1/k + 1/√G) + (1/√G - 1/k)z⁻¹] / [(1/k + √G) + (√G - 1/k)z⁻¹]
                    // 注意分子首项系数是 G（= √G²）而非 √G：高频端渐近增益才是 G
                    const auto d = 1.0f / k + rootG;
                    out[i] = { rootG * (rootG / k + 1.0f) / d,
                               (rootG - rootG * rootG / k) / d, 0.0f,
                               (rootG - 1.0f / k) / d, 0.0f };
                }
            }
            return numStages;
        }

        case BandType::lowCut:
        case BandType::highCut:
        {
            // 低切 = 高通、高切 = 低通：n 个一阶级级联，斜率为级数 × 6 dB/oct
            const auto k = juce::MathConstants<float>::pi * fc / float (sampleRate);
            for (int i = 0; i < numStages; ++i)
            {
                if (type == BandType::lowCut)
                {
                    // 一阶高通：H(z) = (1 - z⁻¹) / [(1 + k) + (k - 1)z⁻¹]
                    // （分母 z⁻¹ 系数为 k-1：Nyquist 处 |H| = 1，极点 z = (1-k)/(1+k) 在单位圆内）
                    out[i] = { 1.0f / (k + 1.0f), -1.0f / (k + 1.0f), 0.0f,
                               (k - 1.0f) / (k + 1.0f), 0.0f };
                }
                else
                {
                    // 一阶低通：H(z) = k(1 + z⁻¹) / [(k + 1) + (k - 1)z⁻¹]
                    const auto b = k / (k + 1.0f);
                    out[i] = { b, b, 0.0f, (k - 1.0f) / (k + 1.0f), 0.0f };
                }
            }
            return numStages;
        }

        case BandType::off:
        default:
            return 0;
    }
}

// 单个 biquad 在归一化角频率 w（2π·f/fs）处的线性幅度响应
inline float evalMagnitude (const BiquadCoeffs& c, float w)
{
    const auto c1 = std::cos (w);
    const auto s1 = std::sin (w);
    const auto c2 = std::cos (2.0f * w);
    const auto s2 = std::sin (2.0f * w);

    const auto numRe = c.b0 + c.b1 * c1 + c.b2 * c2;
    const auto numIm = -(c.b1 * s1 + c.b2 * s2);
    const auto denRe = 1.0f + c.a1 * c1 + c.a2 * c2;
    const auto denIm = -(c.a1 * s1 + c.a2 * s2);

    return std::sqrt ((numRe * numRe + numIm * numIm) / (denRe * denRe + denIm * denIm));
}

} // namespace proto_eq
