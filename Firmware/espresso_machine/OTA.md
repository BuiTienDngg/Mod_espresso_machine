# Cập nhật Crema qua Wi-Fi nhà

Chạy lệnh từ thư mục Firmware/espresso_machine với Python, pyserial và PlatformIO.
Lần đầu nạp firmware hỗ trợ OTA bằng UART. Không xóa toàn bộ flash nếu cần giữ hiệu chuẩn.

## Lưu Wi-Fi lần đầu

1. Để máy ở chế độ giám sát, tắt nguồn tải và giữ nguồn logic ổn định.
2. Đóng Serial Monitor, nhấn OTA trên TFT.
3. Chạy `python crema.py wifi COM11`. Thay COM11 nếu bộ chuyển USB đổi cổng.
4. Nhập SSID mạng 2,4 GHz và mật khẩu 8–63 byte khi được hỏi. Mật khẩu không hiện trên terminal.
5. Chờ IP trên TFT. Thông báo Settings saved chỉ xác nhận đã lưu vào NVS. Nếu sai mật khẩu, chạy lại bước 3. Mật khẩu Wi-Fi lưu trên thiết bị, không được mã hóa riêng trong NVS.

## Nạp các lần sau

1. Máy tính và ESP32 cần liên lạc được trên cùng mạng nội bộ tin cậy. Không mở cổng ra Internet.
2. Mở OTA trên TFT, chạy `python crema.py ota`. Lệnh build bằng PlatformIO trước khi nạp.
3. Nhập IPv4 rồi nhập mã OTA 12 ký tự trên TFT. Mã này khác mật khẩu Wi-Fi.
4. Chờ máy khởi động lại. Không ngắt nguồn trong lúc ghi. Firmware chỉ cập nhật vùng ứng dụng, giữ nguyên NVS và bảng phân vùng. Không dùng quy trình này để đổi bảng phân vùng.
5. Khi không nạp, BACK hoặc hết 5 phút sẽ đóng phiên và tắt Wi-Fi. Mở lại để lấy mã mới.

Nếu không kết nối được, kiểm tra mạng khách có cách ly thiết bị không. Giao thức ArduinoOTA dùng UDP 3232 tới ESP32 và TCP 3233 từ ESP32 về máy tính. Chỉ dùng trên LAN tin cậy vì đường truyền firmware không có TLS. Giữ USB để phục hồi khi firmware mới không chạy hoặc không hỗ trợ OTA.
## Gh?p m?y t?nh m?t l?n

- Tr?n m?ng T5, firmware m?i d?ng IP 192.168.55.109/24 v? gateway 192.168.55.1. D?nh IP n?y tr?n router cho MAC C0:49:EF:E7:9F:EC ?? tr?nh c?p tr?ng. M?ng kh?c d?ng DHCP.
- Ch?y `python crema.py pair` ?? t?o kh?a n?u ch?a c?. Gi? b?n sao ri?ng c?a `include/ota_local.h`. Kh?ng chia s? kh?a ho?c file firmware ch?a kh?a.
- N?u TFT v?n hi?n m? 12 k? t?, d?ng `python crema.py ota --legacy` r?i nh?p m? hi?n t?i. N?u c?n, th?m `--ip <IPv4>` ?? ch? ??nh IP kh?c.
- Khi m?t kh?a, kh?i ph?c file t? b?n sao ho?c gh?p l?i qua USB. Build kh?ng c? file kh?a s? d?ng ch? ?? m? 12 k? t?.

## N?p c?c l?n sau

1. M?y t?nh v? ESP32 c?n li?n l?c ???c tr?n c?ng m?ng n?i b? tin c?y. Kh?ng m? c?ng ra Internet.
2. Ch?y `python crema.py ota` ?? build v? ch? kho?ng 30 gi?y sau khi build. B?m OTA tr?n TFT khi th?y th?ng b?o ch?. C? th? m? trang OTA tr??c khi ch?y l?nh.
3. Khi th?y OTA ready, m?y t?nh d?ng kh?a ?? l?u ?? n?p m?t l?n. Kh?ng c?n nh?p IP ho?c m?. Kh?ng c? ti?n tr?nh t? n?p ch?y ng?m sau khi l?nh k?t th?c.
4. Ch? m?y kh?i ??ng l?i. Kh?ng ng?t ngu?n trong l?c ghi. Firmware ch? c?p nh?t v?ng ?ng d?ng, gi? nguy?n NVS v? b?ng ph?n v?ng.
5. Khi kh?ng n?p, BACK ho?c h?t 5 ph?t s? ??ng phi?n v? t?t Wi-Fi.

N?u kh?ng k?t n?i ???c, ki?m tra m?ng kh?ch c? c?ch ly thi?t b? kh?ng. ArduinoOTA d?ng UDP 3232 t?i ESP32 v? TCP 3233 t? ESP32 v? m?y t?nh. Ch? d?ng tr?n LAN tin c?y v? ???ng truy?n firmware kh?ng c? TLS.
