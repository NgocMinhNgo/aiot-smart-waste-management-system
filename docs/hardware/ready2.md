# Ready2 · Trạm hai bo khi chưa lắp còi và hai nút

Chọn `-e ready2` cho DevKit trên trạm hiện tại. Bản mặc định `-e devkit` vẫn dùng hai nút và còi. Cả hai dùng cùng firmware camera S3 và giao thức UART.

- [Sơ đồ đấu dây toàn hệ thống](SmartBin-Full-Power.pdf) có cả còi và nút. Bỏ qua ba linh kiện này khi dùng Ready2.
- [Danh sách chụp ảnh trên khay](SmartBin-Checklist-1500-anh.pdf) dùng để lập kế hoạch thu dữ liệu.
- [Hướng dẫn TramLive](../../tools/tram-live/README.md) mô tả cách xem ảnh và kiểm tra chu trình servo.

## Mốc trống của trạm Ready2

Các mốc dưới đây được đo và lưu bằng `CAL EMPTY` trên trạm ngày 21/12/2026. DevKit đọc NVS riêng từng ngăn. Khi chưa có giá trị đã lưu, bản `ready2` dùng bảng này. Bản `devkit` có nút và còi vẫn mặc định 30 cm.

| Ngăn | TRIG | ECHO qua cầu chia áp | Trống (0%) | Đầy (100%) |
| --- | --- | --- | ---: | ---: |
| A · Hữu cơ | D18 | D34 | 19,6 cm | 5 cm |
| B · Tái chế | D19 | D35 | 20,0 cm | 5 cm |
| C · Không tái chế | D23 | VN / GPIO39 | 19,7 cm | 5 cm |

Đèn báo đầy bật từ 90%. Thiếu phản hồi hợp lệ cho kết quả chưa xác định. Khi khởi động, xem các dòng `[io] empty` ở 115200 baud để kiểm tra từng mốc và nguồn giá trị (`NVS` hoặc `default`). Nếu thay đổi chiều cao hoặc chuyển bo sang thùng khác, chạy lại `CAL EMPTY`. Nạp ứng dụng không tự thay các giá trị đã lưu.

## Nguồn và chạy độc lập

- Xem trang 3 của [sơ đồ cấp nguồn](SmartBin-Full-Power.pdf). Tắt nguồn và rút USB trước khi đổi dây. Mỗi bo chỉ dùng một đường cấp điện. Nếu chưa xác định được chân đầu vào, dùng nguồn USB riêng cho từng bo. Giữ GND chung.
- Trạm đã có hiện tượng LED sáng yếu khi cấp chung qua breadboard. Chưa xác nhận nguyên nhân. Không dùng lại nhánh có hiện tượng này trước khi kiểm tra cực tính, tải và điện áp. Tách cả dây dương và dây hồi của từng servo tại cầu đấu nguồn.
- S3 TX21 → DevKit D16, S3 RX47 ← DevKit D17. Để khay trống, khởi động S3 trước rồi bật DevKit. Khi thử bàn, giữ servo mất điện và kiểm tra IR ở D32 báo HIGH khi trống, LOW khi có vật.
- Khi đã kiểm tra hành trình và nguồn, chạy thử một vật mỗi lượt. IR kích hoạt yêu cầu phân loại qua UART. DevKit điều khiển PAN và TILT. Trạm có thể phân loại cục bộ khi không mở TramLive và không có Wi-Fi.

## Nạp và kiểm tra tại bàn

Chạy PlatformIO từ thư mục gốc repo. Thay COM12 và COM19 bằng cổng thực tế. Ngắt nguồn servo, dọn khay và đóng các ứng dụng giữ cổng trước khi nạp. Với trạm này, chọn `s3-tray` cho S3 và `ready2` cho DevKit. Nếu S3 đã báo `tray-12.1.5-roi` thì chỉ cần lệnh thứ hai. [Hướng dẫn AI và XemCam](../../smartbin-ai/models/tray-12.1.5-roi/README.md).

```powershell
pio run -d firmware/camera-espdl -e s3-tray -t upload --upload-port COM12
pio run -d firmware/devkit -e ready2 -t upload --upload-port COM19
```

1. Mở [TramLive.html](../../tools/tram-live/TramLive.html) từ bản clone bằng Chrome hoặc Edge. Chỉ cần kết nối S3 để xem khay và bấm **Lưu ảnh xem trước**. Khung bên phải chờ lệnh phân loại từ DevKit qua UART. Nếu chụp riêng, tắt nguồn cả hai bo trước khi tháo TX và RX rồi cấp USB riêng cho S3.
2. Khi thử cả trạm, kiểm tra TX nối RX hai chiều và GND chung khi đã tắt nguồn. Đọc thêm DevKit trong TramLive để xem log. Đóng Serial Monitor hoặc cầu nối USB nếu chúng đang giữ COM19.
3. Sau khi cố định ba cảm biến và để trống cả ba ngăn, nhả COM19 trong TramLive. Mở Serial Monitor 115200 baud, chọn kết dòng LF. Khi trạm rảnh và IR không bị che, gửi `CAL EMPTY`. Kiểm tra đủ ba dòng có `stored`. Ngăn lỗi giữ giá trị trước đó, dùng mốc riêng trong bảng trên nếu chưa có số đo. Thử che lần lượt từng HC và kiểm tra mức đầy trên web. Dấu gạch ngang có thể do thiếu mẫu hợp lệ.
4. Đảm bảo cơ cấu không vướng và tay ở ngoài vùng chuyển động trước khi cấp nguồn servo. Đặt một vật che IR. Đối chiếu ảnh, nhãn, ngăn thực tế và lịch sử. Dừng xem camera vẫn cho phép IR kích hoạt cơ cấu.

## Dashboard qua Wi-Fi

Sao chép `.env.example` thành `.env` ở gốc repo nếu chưa có. Đặt `WIFI_SSID` và `WIFI_PASSWORD` cho mạng 2,4 GHz, dùng chuỗi ASCII. Đặt `MQTT_HOST` là IPv4 LAN của máy chạy broker, `MQTT_PORT=1883`, `STATION_ID=sb-01` và cấu hình tài khoản MQTT khớp với broker. Nếu dùng MQTT TLS, làm theo [hướng dẫn TLS](../security/security-review.md) trước khi biên dịch. Giữ kín .env và firmware đã biên dịch.

Chạy `docker compose up -d --build` theo [README](../../README.md), rồi nạp lại DevKit sau khi thay cấu hình vì firmware đọc biến lúc build. Kiểm tra log IP và MQTT rồi mở [dashboard sb-01](http://localhost:8080/?station=sb-01). Dùng ID khác cho giả lập. Dashboard qua Wi-Fi không cần chiếm COM19.

## Chẩn đoán riêng

Hai chương trình sau thay thế firmware DevKit khi nạp. Giữ nguồn servo tắt và nạp lại Ready2 sau khi thử.

- `pio run -d firmware/bench/sensors -t upload --upload-port COM19` kiểm tra IR và ba HC với [TestCamBien.html](../../firmware/bench/sensors/TestCamBien.html).
- `pio run -d firmware/bench/lcd -t upload --upload-port COM19` quét I²C và thử LCD. Xem log ở 115200 baud.

## Kết quả và giới hạn

Trong lần thử tại bàn, LCD phản hồi ở 0x27. Ba kênh mức đầy thay đổi khi che cảm biến. Dashboard nhận dữ liệu qua Wi-Fi và MQTT. Một lần kiểm tra ghi nhận 46 mẫu mức đầy và 8 sự kiện, gồm 7 lượt báo đã phân loại và 1 lượt báo ngăn đầy. Lần đó chạy dịch vụ cục bộ với Aedes, Node và MongoDB. Các số đếm chỉ xác nhận đường truyền dữ liệu.

Cần hiệu chuẩn lại sau khi lắp vào thùng, kiểm tra vật thực sự rơi đúng ngăn và đánh giá AI bằng ảnh trên khay. Chưa dùng số lượt hoàn thành để tính độ chính xác.
