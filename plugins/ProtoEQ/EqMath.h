#pragma once

#include <JuceHeader.h>

// ProtoEQ 的滤波器系数数学（头文件内联，处理器与编辑器共用同一份系数函数，
// 保证音频路径与编辑器绘制的理论频响曲线严格一致）：
// - 频段类型 → 展开为 1~8 个串联 biquad 级（a0 归一化为 1）
// - bell：RBJ peaking（单级，Q 生效）
// - shelf：6 dB/oct 为一阶架式；12/24/48 dB/oct 为 1/2/4 个二阶架式级联，
//   每级增益均分，总响应在转角 fc 处恰为 √G（-3dB 点恒定，标准架式设计）
// - cut：Butterworth 高/低通，阶数 = slope/6；一阶用一阶节、更高阶用二阶节级联
//   （Q 取 Butterworth 极点对 Q），总响应 -3dB 点严格落在 fc（标准设计，
//   不再是"n 个相同一阶节级联"导致的 -3dB 点向通带内漂移）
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

// 一频段最多展开的 biquad 级数：48 dB/oct = 4 个二阶节（预留 8 支持未来 96 dB/oct）
inline constexpr int maxBandStages = 8;

namespace detail
{

// JUCE ArrayCoefficients 的 6 系数 {b0,b1,b2,a0,a1,a2} → a0 归一化的 BiquadCoeffs
inline BiquadCoeffs fromJuce6 (const std::array<float, 6>& c)
{
    const auto a0 = c[3];
    return { c[0] / a0, c[1] / a0, c[2] / a0, c[4] / a0, c[5] / a0 };
}

// JUCE ArrayCoefficients 的 4 系数 {b0,b1,a0,a1}（一阶）→ BiquadCoeffs
inline BiquadCoeffs fromJuce4 (const std::array<float, 4>& c)
{
    const auto a0 = c[2];
    return { c[0] / a0, c[1] / a0, 0.0f, c[3] / a0, 0.0f };
}

// Butterworth N 阶（N 偶）的第 k 个二阶节的 Q 值（k = 0..N/2-1）
inline float butterworthQ (int order, int k)
{
    return 1.0f / (2.0f * std::cos (juce::MathConstants<float>::pi
                                    * (2.0f * k + 1.0f) / (2.0f * order)));
}

} // namespace detail

// 计算一个频段展开后的全部 biquad 级系数（串联），返回级数（0 = Off/旁通）。
// gainDb 用于 bell/shelf；cut 忽略（传 0 即可）。动态 EQ 复用本函数：调制后的
// 增益即用 gainDb 传入，重新生成系数。
inline int makeBandCoefficients (double sampleRate, BandType type, float freqHz, float gainDb,
                                 float q, float slopeDbPerOct, BiquadCoeffs* out)
{
    // 频率钳制到安全范围：接近 Nyquist 时双线性变换极点趋近单位圆
    const auto fc = jlimit (20.0f, float (sampleRate * 0.49), freqHz);
    const auto slope = jlimit (6.0f, 48.0f, slopeDbPerOct);
    const auto order = jmax (1, (int) (slope / 6.0f)); // 1 / 2 / 4 / 8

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
            if (order == 1)
            {
                // 一阶架式（双线性变换 + tan 预畸变）。转角定义在 |H(fc)| = √G
                // （增益行程的 dB 中点），故总响应 -3dB 点严格落在 fc。
                const auto k = std::tan (juce::MathConstants<float>::pi * fc / float (sampleRate));
                const auto rootG = std::sqrt (std::pow (10.0f, gainDb / 20.0f));

                if (type == BandType::lowShelf)
                {
                    // H(z) = [(1 + √G·k) + (√G·k − 1)z⁻¹] / [(1 + k/√G) + (k/√G − 1)z⁻¹]
                    const auto d = 1.0f + k / rootG;
                    out[0] = { (1.0f + rootG * k) / d, (rootG * k - 1.0f) / d, 0.0f,
                               (k / rootG - 1.0f) / d, 0.0f };
                }
                else
                {
                    // H(z) = √G·[(√G + k) + (k − √G)z⁻¹] / [(1 + √G·k) + (√G·k − 1)z⁻¹]
                    const auto d = 1.0f + rootG * k;
                    out[0] = { rootG * (rootG + k) / d, rootG * (k - rootG) / d, 0.0f,
                               (rootG * k - 1.0f) / d, 0.0f };
                }
                return 1;
            }

            // 高阶架式：order/2 个二阶架式（Q = 1/√2，即标准平坦架式）级联，
            // 每级增益均分。级联后 DC/高频端总增益为 G、fc 处为 √G（-3dB 点恒定），
            // 过渡带斜率随级数增大而变陡（与标准二阶节设计一致，非"相同一阶节级联"）。
            const auto numStages = order / 2;
            const auto gainPerStage = std::pow (10.0f, gainDb / (20.0f * numStages));
            for (int i = 0; i < numStages; ++i)
            {
                const auto c = (type == BandType::lowShelf)
                    ? juce::dsp::IIR::ArrayCoefficients<float>::makeLowShelf (
                          sampleRate, fc, 0.70710678f, gainPerStage)
                    : juce::dsp::IIR::ArrayCoefficients<float>::makeHighShelf (
                          sampleRate, fc, 0.70710678f, gainPerStage);
                out[i] = detail::fromJuce6 (c);
            }
            return numStages;
        }

        case BandType::lowCut:
        case BandType::highCut:
        {
            // Butterworth 高/低通（低切 = 高通、高切 = 低通），阶数 = slope/6。
            // 一阶用一阶节；更高阶用 order/2 个二阶节级联，Q 取 Butterworth 极点对 Q，
            // 总响应 -3dB 点严格落在 fc。
            if (order == 1)
            {
                const auto c = (type == BandType::lowCut)
                    ? juce::dsp::IIR::ArrayCoefficients<float>::makeFirstOrderHighPass (sampleRate, fc)
                    : juce::dsp::IIR::ArrayCoefficients<float>::makeFirstOrderLowPass (sampleRate, fc);
                out[0] = detail::fromJuce4 (c);
                return 1;
            }

            const auto numStages = order / 2;
            for (int k = 0; k < numStages; ++k)
            {
                const auto qk = detail::butterworthQ (order, k);
                const auto c = (type == BandType::lowCut)
                    ? juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sampleRate, fc, qk)
                    : juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sampleRate, fc, qk);
                out[k] = detail::fromJuce6 (c);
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
