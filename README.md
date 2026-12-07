# PulseFlow ECG · AD8232 + ESP32 实时心电信号处理与 MD3E 监护终端

一套面向 **SparkFun AD8232** 与 **ESP32 DevKitC (WROOM-32)** 的端到端心电采集、嵌入式双精度数字信号处理（DSP）、HRV 分析与 **Material Design 3 Expressive (MD3E)** 跨端（Web Bluetooth PWA + Android Jetpack Compose）开源工程。

> **安全声明**：本项目仅用于科研、教学与嵌入式原型开发，**不可用于临床医疗诊断**。贴上电极时**严禁**将 ESP32 连接至市电供电的电脑或充电器，请务必使用充电宝或锂电池独立供电。

---

## 核心特性

### 1. 嵌入式认真信号处理（`firmware/lib/ecg_dsp/`）
- **250 Hz 高精度采样**：`esp_timer` 4 ms 定时唤醒 Core 1 独立任务（与 Core 0 蓝牙协议栈隔离），每次执行 **8× 校准毫伏过采样（`analogReadMilliVolts`）**。
- **IEEE-754 双精度级联 IIR 滤波器**：
  - **2 阶巴特沃斯高通**（`0.5 Hz` 诊断模式 / `1.0 Hz` 监护模式），彻底抑制呼吸基线漂移且避免低频极点量化极限环。
  - **基波 + 二次谐波双级陷波器**（`50 + 100 Hz` 或 `60 + 120 Hz`，`Q = 30`，实测衰减 **106.9 dB**），支持客户端通过 BLE 实时切换。
  - **4 阶巴特沃斯低通**（`40 Hz` / `30 Hz`，`-24 dB/oct` 陡峭滚降），强效压制肌电与高频噪声。
- **实时信号质量指数（SQI, 0–100%）**：融合硬件导联脱落、ADC 饱和检测、平直信号检测与带外噪声能量比，自动标记运动伪影并抑制误检。
- **Pan-Tompkins++ R 波检测与 HRV 引擎**：
  - 独立 `5–15 Hz` 带通检测支路（不影响显示波形形态）+ 5 点中心微分 + 平方 + 152 ms 滑动积分 + 自适应双阈值 + 200 ms 不应期 + T 波斜率判别 + 亚采样抛物线峰值插值。
  - 实时计算中位数抗异位搏动滤波后的 **BPM、RR 间期、SDNN、RMSSD、pNN50** 与基础节律分类。
- **本地 C++17 单元测试验证**：在叠加 `0.45 mV` 呼吸漂移、`0.35 mV` 50 Hz 工频与 `83 Hz` 肌电噪声的 72 BPM 合成心电上实测：**检出心率 72 BPM、RR 832 ms（理论 833.3 ms）、双谐波陷波衰减 106.90 dB**。

### 2. Material Design 3 Expressive (MD3E) 跨端 UI
- **Web PWA（`web/index.html`）**：单文件零依赖，支持 **Android Chrome / 桌面 Chrome Web Bluetooth 直连**、内置逼真 P-QRS-T 呼吸窦性心律不齐演示模拟器、12 瓣扇贝形弹簧脉冲 BPM 徽章、60 fps 医疗网格扫描示波器、庞加莱散点图（Poincaré Plot）、RR 趋势图、明暗动态主题与 CSV 导出。
- **Android 原生端（`android/`）**：Kotlin + Jetpack Compose + Material 3 Expressive（动态取色 + 大圆角形状系统 + 60 fps Compose Canvas 示波器 + Android 8–15 BLE 适配）。

---

## 硬件接线（SparkFun AD8232 → ESP32 DevKitC WROOM-32）

| AD8232 引脚 | ESP32 引脚 | 说明 |
| :--- | :--- | :--- |
| `3.3V` | `3V3` | **严禁接 5V**（AD8232 上限 3.5 V） |
| `GND` | `GND` | 共地 |
| `OUTPUT` | `GPIO 34` | ADC1_CH6（仅输入，与射频无冲突） |
| `LO+` | `GPIO 32` | 导联脱落检测 + |
| `LO-` | `GPIO 33` | 导联脱落检测 - |
| `SDN` | `GPIO 25` | 关断控制（高电平工作） |

---

## 快速开始

### 1. 运行 DSP 单元测试（Linux / macOS）
```bash
cd firmware
g++ -std=c++17 -O2 -Wall -Wextra test/test_dsp_native.cpp lib/ecg_dsp/ecg_dsp.cpp -Ilib/ecg_dsp -o test_dsp && ./test_dsp
```

### 2. 烧录 ESP32 固件（PlatformIO）
```bash
cd firmware
pio run -t upload
```

### 3. 启动 Web 监护端
- **在线体验（推荐，Android Chrome 直接可用）**：打开 GitHub Pages 链接即可连接 `PulseFlow-ECG` 或点击「演示模拟」。
- **本地运行**：`cd web && python3 -m http.server 8080`，访问 `http://localhost:8080`。

### 4. 编译 Android 原生 App
用 Android Studio (Ladybug / JDK 17) 打开 `android/` 目录直接 Run / Build APK，或将 `docs/ci-release.yml` 复制到 `.github/workflows/ci-release.yml` 启用云端自动构建固件与 APK。

---

## 仓库结构
- `firmware/` — ESP32 PlatformIO 固件 + 独立 `ecg_dsp` C++17 库 + 单元测试
- `web/` — Material Design 3 Expressive 实时心电 Web Bluetooth PWA
- `android/` — Kotlin + Jetpack Compose MD3E 原生 Android 工程
- `docs/protocol.md` — 32 字节 BLE 二进制协议与控制指令说明
- `docs/ci-release.yml` — GitHub Actions 自动编译 ESP32 `.bin` 与 Android `.apk` 工作流模板
