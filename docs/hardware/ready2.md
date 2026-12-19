# Ready2 · Trạm hai bo khi chưa lắp còi và hai nút

Chọn `-e ready2` cho DevKit trên trạm hiện tại. Bản mặc định `-e devkit` vẫn dùng hai nút và còi. Cả hai dùng cùng firmware camera S3 và giao thức UART.

- [Sơ đồ đấu dây toàn hệ thống](SmartBin-Full.pdf) có cả còi và nút. Bỏ qua ba linh kiện này khi dùng Ready2.
- [Danh sách chụp ảnh trên khay](SmartBin-Checklist-1500-anh.pdf) dùng để lập kế hoạch thu dữ liệu.
- [Hướng dẫn TramLive](../../tools/tram-live/README.md) mô tả cách xem ảnh và kiểm tra chu trình servo.

## Nạp và kiểm tra tại bàn

Chạy PlatformIO từ thư mục gốc repo. Thay COM12 và COM19 bằng cổng thực tế. Ngắt nguồn servo, dọn khay và đóng các ứng dụng giữ cổng trước khi nạp. Nếu S3 đã chạy TramLive thì chỉ cần lệnh thứ hai.

```powershell
pio run -d firmware/camera-espdl -e s3-224 -t upload --upload-port COM12
pio run -d firmware/devkit -e ready2 -t upload --upload-port COM19
```

1. Mở [TramLive.html](../../tools/tram-live/TramLive.html) từ bản clone bằng Chrome hoặc Edge. Chỉ cần kết nối S3 để xem khay và bấm **Lưu ảnh xem trước**. Khung bên phải chờ lệnh phân loại từ DevKit qua UART. Nếu chụp riêng, tắt nguồn cả hai bo trước khi tháo TX và RX rồi cấp USB riêng cho S3.
2. Khi thử cả trạm, kiểm tra TX nối RX hai chiều và GND chung khi đã tắt nguồn. Đọc thêm DevKit trong TramLive để xem log. Đóng Serial Monitor hoặc cầu nối USB nếu chúng đang giữ COM19.
3. Sau khi cố định ba cảm biến và để trống cả ba ngăn, nhả COM19 trong TramLive. Mở Serial Monitor 115200 baud, chọn kết dòng LF. Khi trạm rảnh và IR không bị che, gửi `CAL EMPTY`. Kiểm tra đủ ba dòng có `stored`. Ngăn lỗi giữ giá trị trước đó, mặc định 30 cm nếu chưa có số đo. Thử che lần lượt từng HC và kiểm tra mức đầy trên web. Dấu gạch ngang có thể do thiếu mẫu hợp lệ.
4. Đảm bảo cơ cấu không vướng và tay ở ngoài vùng chuyển động trước khi cấp nguồn servo. Đặt một vật che IR. Đối chiếu ảnh, nhãn, ngăn thực tế và lịch sử. Dừng xem camera vẫn cho phép IR kích hoạt cơ cấu.

## Dashboard qua Wi-Fi

Sao chép `.env.example` thành `.env` ở gốc repo nếu chưa có. Đặt `WIFI_SSID` và `WIFI_PASSWORD` cho mạng 2,4 GHz, dùng chuỗi ASCII. Đặt `MQTT_HOST` là IPv4 LAN của máy chạy broker, `MQTT_PORT=1883`, `STATION_ID=sb-01` và cấu hình tài khoản MQTT khớp với broker. Giữ kín .env và firmware đã biên dịch.

Chạy `docker compose up -d --build` theo [README](../../README.md), rồi nạp lại DevKit sau khi thay cấu hình vì firmware đọc biến lúc build. Kiểm tra log IP và MQTT rồi mở [dashboard sb-01](http://localhost:8080/?station=sb-01). Dùng ID khác cho giả lập. Dashboard qua Wi-Fi không cần chiếm COM19.

## Chẩn đoán riêng

Hai chương trình sau thay thế firmware DevKit khi nạp. Giữ nguồn servo tắt và nạp lại Ready2 sau khi thử.

- `pio run -d firmware/bench/sensors -t upload --upload-port COM19` kiểm tra IR và ba HC với [TestCamBien.html](../../firmware/bench/sensors/TestCamBien.html).
- `pio run -d firmware/bench/lcd -t upload --upload-port COM19` quét I²C và thử LCD. Xem log ở 115200 baud.

## Kết quả và giới hạn

Trong lần thử tại bàn, LCD phản hồi ở 0x27. Ba kênh mức đầy thay đổi khi che cảm biến. Dashboard nhận dữ liệu qua Wi-Fi và MQTT. Một lần kiểm tra ghi nhận 46 mẫu mức đầy và 8 sự kiện, gồm 7 lượt báo đã phân loại và 1 lượt báo ngăn đầy. Lần đó chạy dịch vụ cục bộ với Aedes, Node và MongoDB. Các số đếm chỉ xác nhận đường truyền dữ liệu.

Cần hiệu chuẩn lại sau khi lắp vào thùng, kiểm tra vật thực sự rơi đúng ngăn và đánh giá AI bằng ảnh trên khay. Chưa dùng số lượt hoàn thành để tính độ chính xác.
