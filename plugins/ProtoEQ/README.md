# ProtoEQ —— 参数均衡器（已实现）

ProtoEQ 是 Mixotype 自产的 10 频段参数均衡器，交互与视觉参照 FabFilter Pro-Q：
主界面是实时频谱（随时间变化的频域图），上面叠加理论频响曲线，频点以圆点显示在曲线上。

## 功能

- **频点**：最多 10 个（槽位 1–10，`type = Off` 表示未使用）
- **类型**：Bell / Low Shelf / High Shelf / Low Cut / High Cut
- **斜率**：6 / 12 / 24 / 48 dB/oct（shelf 与 cut 生效，bell 忽略）
- **参数**：每频段 5 个（type / freq / gain / q / slope），经 `AudioProcessorValueTreeState`
  管理，可被宿主自动化与工程状态存取

## 交互

| 操作 | 行为 |
|------|------|
| 双击空白处 | 按点击频率新增一个 bell 频点（增益 0 dB、Q 1、斜率 12） |
| 单击频点 | 选中并弹出编辑弹窗（频率/增益/Q/斜率四个旋钮 + 类型选择 + 删除） |
| 拖动频点 | 水平改频率、垂直改增益（cut 频段仅频率） |
| 双击频点 | 删除该频点 |
| 弹窗内 Q 旋钮 | 仅 bell 生效，其余类型置灰 |
| 弹窗内 Slope 旋钮 | 仅 shelf/cut 生效，bell 置灰 |

频点位置始终落在曲线上（y 取曲线在频点频率处的响应值）；曲线在参数变化时重算，
与音频路径共用 `EqMath.h` 的同一组系数函数，绘制与处理严格一致。

## DSP

- 频段展开为 1~8 个 biquad 级（`EqMath.h` 的 `makeBandCoefficients`）：
  - bell：RBJ peaking（1 级）
  - shelf：n 个一阶架式滤波器级联，每级增益均分（`n = slope/6`）
  - cut：n 个一阶低通/高通级联
- 系数经 `juce::SmoothedValue`（线性）逐样本斜坡 ~25ms，参数拖动无 zipper 噪声
- `processBlock` 零分配、零锁、零 I/O；频段与 biquad 级构造期固定分配（10 × 8 级）
- 频谱分析：FFT(4096) + 归一化 Hann 窗，取处理后输出；3-bin 频域平滑 + 指数时间
  平滑（~100ms，平滑状态与归一化输出分离，避免电平随峰值历史漂移）；**按平滑峰值
  （快攻慢放）归一化**——峰值映射到 0 dB，分轨音量很小时频谱同样可见；结果以
  `std::atomic<float>` 数组发布，编辑器 30Hz 免锁读取
- 频谱显示（FabFilter 同款思路）：每像素列对其覆盖的 bin 区间**取峰值聚合**
  （高频端多 bin 填平谷底），再做 5 列水平加权平均圆滑顶边；归一化频谱整体上移
  24 dB 实现自动范围——峰值落在绘图区上部，峰值以下 54 dB 动态铺满图高，
  与 EQ 曲线的绝对刻度解耦

## 参数（APVTS）

每频段 `band<n>_type / _freq / _gain / _q / _slope`（n = 1..10）：

| 参数 | 范围 | 说明 |
|------|------|------|
| `_type` | Off/Bell/Low Shelf/High Shelf/Low Cut/High Cut | 与 `EqMath.h` 的 `BandType` 枚举一致 |
| `_freq` | 20–20000 Hz（对数映射） | |
| `_gain` | -24..+24 dB | cut 类型不适用 |
| `_q` | 0.1–10 | 仅 bell 生效 |
| `_slope` | 6–48 dB/oct（步进 6） | 仅 shelf/cut 生效 |

## 构建与部署

构建命令见 `../AGENTS.md` §3（`plugins/` 独立 CMake 工程）。产物：
`plugins/build/ProtoEQ_artefacts/Debug/VST3/ProtoEQ.vst3`。拷贝到主程序
`build/Mixotype_artefacts/Debug/plugins/` 后重启主程序即被扫描加载
（增量扫描，见 `../AGENTS.md` §3.1）。
