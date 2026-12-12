# Mod_espresso_machine

Độ lại máy pha cà phê espresso bằng ESP32: điều khiển PID nhiệt độ thermal block, PID áp suất bơm rung, màn hình cảm ứng và Bluetooth cho cân điện tử.

> Trạng thái: đang thiết kế phần cứng (schematic). Chưa có PCB và firmware.

## Mục tiêu

- PID nhiệt cho thermal block 1300 W.
- Cảm biến áp suất trên đường nước trước thermal block, PID áp suất cho bơm rung 230 V (có dư công suất để nâng cấp bơm mạnh hơn sau này).
- Màn hình TFT 2.8" cảm ứng.
- Bluetooth (BLE) để kết nối cân điện tử.
- Cảm biến nhiệt dự phòng (PT100) và cảm biến lưu lượng là phần có thể thêm sau.

## Kiến trúc phần cứng

| Khối | Linh kiện chính |
|---|---|
| MCU | ESP32-WROOM-32 |
| Nguồn | HLK-10M05 (5 V), HLK-5M24 (24 V), AMS1117-3.3 (3.3 V) |
| Lọc EMI đầu vào | Cầu chì 10 A, MOV S14K275, tụ X2 100 nF, cuộn lọc common-mode 2×2 mH |
| Phát hiện zero-cross (dùng chung) | H11AA1 (bắt cả hai nửa chu kỳ) |
| Điều khiển bơm rung | BTA16-600CW + MOC3021 (random-phase) + snubber 39 Ω / 47 nF X2, điều khiển PSM |
| Điều khiển thermal block | BTA16-600CW + MOC3041 (zero-cross), cầu chì nhiệt KSD301 nối tiếp, burst firing |
| Cảm biến áp suất | PT-506, 4-20 mA, 25 bar, G1/4, cấp 24 V, điện trở shunt 100 Ω |
| ADC | ADS1115 (I2C, 0x48): AIN0 áp suất, AIN1 NTC |
| Cảm biến nhiệt | NTC trên thermal block (dự phòng: PT100 + MAX31865) |
| Màn hình | TFT 2.8" cảm ứng (SPI) |

### Cảnh báo an toàn

Mạch có phần **điện lưới 230 V AC** (triac, bơm, thermal block). Chỉ thao tác khi đã ngắt điện và hiểu rõ về an toàn điện. Phần AC và phần điều khiển phải được cách ly bằng optocoupler. Dây N không được nối với GND. Vỏ máy phải được nối đất.

## Cấu trúc thư mục

```
Mod_espMachine/
├── Hardware/
│   ├── ESP_PCB/          # Dự án Altium (ESP_PCB.PrjPcb)
│   │   ├── main.SchDoc       # Sơ đồ ESP32 + cảm biến
│   │   └── AC_Power.SchDoc   # Sơ đồ nguồn AC, lọc EMI, zero-cross, triac
│   └── Library/          # Thư viện linh kiện tích hợp (.IntLib)
├── README.md
└── .gitignore
```

## Cách mở dự án

1. Mở `Hardware/ESP_PCB/ESP_PCB.PrjPcb` bằng Altium Designer.
2. Thư viện `.IntLib` nằm trong `Hardware/Library/`. Nếu thiếu linh kiện, thêm thư mục này vào Installed Libraries.

## Lộ trình

- [x] Chọn linh kiện và vẽ schematic nguồn AC, zero-cross, hai kênh triac
- [x] Schematic ESP32, cảm biến áp suất, NTC
- [ ] Thiết kế PCB
- [ ] Firmware ESP32 (ISR zero-cross, PSM bơm, burst heater, LVGL, BLE scale)
- [ ] Hiệu chuẩn cảm biến áp suất bằng đồng hồ cơ ở tay pha
- [ ] Thêm PT100 dự phòng và cảm biến lưu lượng (tùy chọn)

## Ghi chú thiết kế

- Cảm biến áp suất đặt trên đường nước lạnh giữa bơm và thermal block (qua T-fitting), đo áp suất đầu ra bơm, không phải áp suất tại puck.
- Bơm rung tạo xung 50 Hz nên đọc ADS1115 ở 475/860 SPS và lấy trung bình tối thiểu 20 ms.
- Công thức áp suất: `I = V(AIN0) / 100 Ω`, `P = (I − 4 mA) / 16 mA × 25 bar`. Dòng dưới 3.8 mA coi là đứt dây.
- ESP32-WROOM-32: tránh GPIO6–11 (flash), IO34–39 chỉ là input, chú ý chân strapping 0, 2, 5, 12, 15.
