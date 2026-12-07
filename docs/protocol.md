# PulseFlow ECG BLE GATT 二进制协议 (v1.0)

- **设备广播名**：`PulseFlow-ECG`
- **Service UUID**：`6e400001-b5a3-f393-e0a9-e50e24dcca9e`
- **Data Characteristic (Notify)**：`6e400003-b5a3-f393-e0a9-e50e24dcca9e`（32 字节/包，25 Hz 发送，每包 10 采样点 = 250 Hz）
- **Control Characteristic (Write / Write Without Response)**：`6e400002-b5a3-f393-e0a9-e50e24dcca9e`（2 字节指令）

## 1. 数据帧结构（32 Bytes, Little-Endian）

| Byte 偏移 | 类型 | 字段 | 说明 |
| :--- | :--- | :--- | :--- |
| `0` | `uint8` | `flags` | `bit0`: 导联脱落, `bit1`: 本帧含 R 波, `bit2`: 运动伪影, `bit3`: 60Hz 陷波, `bit4`: 监护模式 |
| `1` | `uint8` | `bpm` | 实时心率 (BPM) |
| `2` | `uint8` | `sqi` | 信号质量指数 (0–100%) |
| `3` | `uint8` | `pnn50` | 相邻 RR 差值 > 50 ms 占比 (0–100%) |
| `4` | `uint8` | `rhythm` | `0`校准 `1`正常窦性 `2`心动过缓 `3`心动过速 `4`心律不齐 `5`运动伪影 `6`导联脱落 |
| `5` | `uint8` | `reserved` | 预留（后续扩展电池电量） |
| `6..7` | `uint16` | `lastRrMs` | 最新 RR 间期 (ms) |
| `8..9` | `uint16` | `sdnnX10` | SDNN × 10 (ms) |
| `10..11` | `uint16` | `rmssdX10` | RMSSD × 10 (ms) |
| `12..31` | `int16[10]` | `samples` | 滤波后心电信号，单位 `10 µV`（除以 `100.0` 得 `mV`） |

## 2. 控制指令（2 Bytes）

| Byte 0 (`cmd`) | Byte 1 (`arg`) | 作用 |
| :--- | :--- | :--- |
| `0x01` | `50` / `60` | 切换 50 Hz (+100 Hz) 或 60 Hz (+120 Hz) 双谐波陷波器 |
| `0x02` | `0` / `1` | `0` = 诊断模式 (0.5–40 Hz)，`1` = 监护模式 (1–30 Hz) |
| `0x03` | `0` | 复位滤波器与 HRV 统计状态 |
