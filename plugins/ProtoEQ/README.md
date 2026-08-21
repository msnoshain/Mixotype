# ProtoEQ —— 参数均衡器（已实现）

ProtoEQ 是 Mixotype 自产的 10 频段参数均衡器，交互与视觉参照 FabFilter Pro-Q：
主界面是实时频谱（随时间变化的频域图），上面叠加理论频响曲线，频点以圆点显示在曲线上。
支持每频段动态 EQ 与全局输出段。

## 功能

- **频点**：最多 10 个（槽位 1–10，`type = Off` 表示未使用）
- **类型**：Bell / Low Shelf / High Shelf / Low Cut / High Cut
- **斜率**：6 / 12 / 24 / 48 dB/oct（shelf 与 cut 生效，bell 忽略）
- **动态 EQ**：Bell / Shelf 频段可启用动态处理（`dyn`），按 threshold/range 朝向 0 dB
  拉动增益（boost 压、cut 放），attack/release 控制包络速度；cut 保持静态
- **全局输出段**：output gain / 等功率声像 / 极性反转（作用于 EQ 与频谱分析之后）
- **频段旁通**：每频段 `bypass` 参数；**band solo**：UI 监听辅助（非参数），solo 时输出该频段的隔离滤波信号（bell→带通、shelf/cut→对应侧高/低通），其余频段旁通
- **参数**：每频段 11 个（type / freq / gain / q / slope / dyn / threshold / range /
  attack / release / bypass），经 `AudioProcessorValueTreeState` 管理，可被宿主自动化、
  RPC 与工程状态存取

## 交互

| 操作 | 行为 |
|------|------|
| 双击空白处 | 按点击频率新增一个 bell 频点（增益 0 dB、Q 1、斜率 12） |
| 单击频点 | 选中并弹出编辑弹窗（静态四旋钮 + 动态 Dyn/THRESH/RANGE/ATTACK/RELEASE + 类型 + Solo/Bypass/删除） |
| 拖动频点 | 水平改频率、垂直改增益（cut 仅频率）；Shift 微调 |
| Alt+垂直拖动 | bell 改 Q、shelf/cut 改斜率 |
| 滚轮悬停频点 | bell 改 Q、shelf/cut 改斜率 |
| 双击频点 | 复位（gain=0、Q=1、斜率=12，频率/类型保持） |
| Delete/Backspace | 删除选中频点 |
| 悬停/拖动 | 频点旁显示 freq/gain/Q 读数气泡（动态频段标注 DYN） |
| 弹窗内 Solo | 隔离监听该频段：bell→带通、shelf/cut→对应侧高/低通（其余频段旁通） |
| 弹窗内 Dyn | 开启动态 EQ（仅 bell/shelf 生效；下方 THRESH/RANGE/ATTACK/RELEASE 随之启用） |
| 弹窗内 Bypass | 旁通该频段（频点淡出显示） |
| 弹窗内 Q 旋钮 | 仅 bell 生效，其余类型置灰 |
| 弹窗内 Slope 旋钮 | 仅 shelf/cut 生效，bell 置灰 |

频点位置始终落在曲线上（y 取曲线在频点频率处的响应值）；曲线在参数变化时重算，
与音频路径共用 `EqMath.h` 的同一组系数函数，绘制与处理严格一致。

## DSP

- 频段展开为 biquad 级联（`EqMath.h` 的 `makeBandCoefficients`）：
  - bell：RBJ peaking（1 级，Q 生效）
  - shelf：6 dB/oct 为一阶架式（tan 预畸变，-3dB 点严格落在 fc）；12/24/48 dB/oct 为
    1/2/4 个二阶架式级联（每级增益均分，fc 处总响应 √G）
  - cut：Butterworth 高/低通，阶数 = slope/6（一阶用一阶节、更高阶用二阶节级联，
    Q 取 Butterworth 极点对 Q），-3dB 点严格落在 fc
- 系数经 `juce::SmoothedValue`（线性）逐样本斜坡 ~25ms，参数拖动无 zipper 噪声
- 动态 EQ：检测带通（频段频率为中心）+ attack/release 一阶包络平滑，按 threshold/range
  每样本调制频段增益，增益步进 <0.02 dB 时 snap 重算系数（无 zipper 噪声）
- band solo：隔离滤波器（bell→带通、shelf/cut→二阶高/低通）作用于输入、其余频段旁通；
  系数随 solo 频段的类型/频率/Q 变化重算，逐样本斜坡防爆音
- `processBlock` 零分配、零锁、零 I/O；频段与 biquad 级构造期固定分配（10 × 8 级）
- 频谱分析：FFT(4096) + 归一化 Hann 窗，取 EQ 后输出；3-bin 频域平滑 + 指数时间
  平滑（~100ms，平滑状态与归一化输出分离，避免电平随峰值历史漂移）；**按平滑峰值
  （快攻慢放）归一化**——峰值映射到 0 dB，分轨音量很小时频谱同样可见；结果以
  `std::atomic<float>` 数组发布，编辑器 30Hz 免锁读取
- 频谱显示（FabFilter 同款思路）：每像素列对其覆盖的 bin 区间**取峰值聚合**
  （高频端多 bin 填平谷底），再做 5 列水平加权平均圆滑顶边；归一化频谱整体上移
  24 dB 实现自动范围——峰值落在绘图区上部，峰值以下 54 dB 动态铺满图高，
  与 EQ 曲线的绝对刻度解耦

## 参数（APVTS）

每频段 `band<n>_*`（n = 1..10）：

| 参数 | 范围 | 说明 |
|------|------|------|
| `_type` | Off/Bell/Low Shelf/High Shelf/Low Cut/High Cut | 与 `EqMath.h` 的 `BandType` 枚举一致 |
| `_freq` | 20–20000 Hz（对数映射） | |
| `_gain` | -24..+24 dB | cut 类型不适用 |
| `_q` | 0.1–10 | 仅 bell 生效 |
| `_slope` | 6–48 dB/oct（步进 6） | 仅 shelf/cut 生效 |
| `_dyn` | 0/1 | 动态 EQ 开关（仅 bell/shelf 生效） |
| `_threshold` | -60..0 dB | 动态触发电平 |
| `_range` | 0–24 dB | 动态增益朝向 0 dB 的拉动量 |
| `_attack` | 0.1–1000 ms（对数映射） | 包络上升时间 |
| `_release` | 5–3000 ms（对数映射） | 包络下降时间 |
| `_bypass` | 0/1 | 频段旁通 |

全局：`output_gain`（-24..+24 dB）、`output_pan`（-1..+1 等功率声像）、
`polarity_invert`（0/1）。

## 构建与部署

构建命令见 `../AGENTS.md` §3（`plugins/` 独立 CMake 工程）。产物：
`plugins/build/ProtoEQ_artefacts/Debug/VST3/ProtoEQ.vst3`。拷贝到主程序
`build/Mixotype_artefacts/Debug/plugins/` 后重启主程序即被扫描加载
（增量扫描，见 `../AGENTS.md` §3.1）。
