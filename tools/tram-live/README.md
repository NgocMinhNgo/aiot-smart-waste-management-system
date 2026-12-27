# Bàn giao TramLive · 19/12/2026

**Trạm V12.1.5** dùng `-e s3-tray` thay cho `-e s3-224` trong các lệnh cũ bên dưới. Mở [XemCam.html](XemCam.html) để thử AI bằng tay hoặc [TramLive.html](TramLive.html) để theo dõi cả hệ thống. Chỉ một trang được giữ cổng S3 tại một thời điểm. [Chi tiết](../../smartbin-ai/models/tray-12.1.5-roi/README.md).

**Trạm chưa lắp còi và hai nút** dùng [Ready2](../../docs/hardware/ready2.md). Thay `-e devkit` bằng `-e ready2` trong lệnh cho DevKit ở dưới. S3 giữ nguyên.

Nhánh `feat/tram-live-camera-servo` dựa trên `b7b3b06`. Người nhận cần [TramLive.html](TramLive.html), hai cáp USB dữ liệu và trạm hai bo. Nếu dùng đúng trạm đã nạp ngày 18/12, chuyển thẳng đến mục 3 sau khi kiểm tra dây. Không cần Arduino IDE, Wi-Fi, SD, Docker, MQTT hay máy tính chạy AI để thử tại bàn.

## 1. Đã làm đến đâu?

- S3 chạy ESP-IDF và ESP-DL với MobileNetV2 INT8 224 × 224 của nhóm. Camera OV3660 thu JPEG 320 × 240. S3 giải mã RGB, letterbox, lượng tử hóa và suy luận trên chip. Không huấn luyện lại hoặc đổi trọng số. Mô hình trả một trong ba nhóm cho cả ảnh, không phát hiện vị trí vật hay nhận ra khay trống.
- DevKit chạy firmware Arduino của nhóm qua PlatformIO. IR phát hiện vật, DevKit gửi yêu cầu UART, kiểm tra kết quả và ngăn đầy rồi điều khiển hai servo. Giữ nguyên DevKit và giao thức UART giữa hai bo.
- Bổ sung ở [main.cpp](../../firmware/camera-espdl/main/main.cpp) và [classifier.cpp](../../firmware/camera-espdl/main/classifier.cpp). Khi không có dữ liệu UART1, S3 phục vụ xem trước qua USB-UART0. Ảnh nhận diện được sao chép từ đúng JPEG trước giải mã và gửi sau phản hồi AI. Trang ghép ảnh và kết quả theo mã lượt, lưu được JPEG và hiển thị log DevKit. Không có lệnh từ web để quay servo.
- Thử offline với một IR và một HC-SR04. Chưa hiệu chuẩn mức đầy ba ngăn, chưa kiểm tra LCD, nút, LED, buzzer, MQTT hay dashboard trong lượt này.

## 2. Đấu dây và nạp lại khi đổi bo

Ngắt điện trước khi đấu. Xem [sơ đồ nhóm](../../docs/hardware/wiring.md), [IR](../../docs/hardware/ir-sensor-setup.md) và [hướng dẫn nguồn servo](https://learn.adafruit.com/using-servos-with-circuitpython/hardware). Dùng bo S3 camera 16 MB flash, 8 MB PSRAM có chân khớp [board.h](../../firmware/camera-espdl/main/board.h) và ESP32 DevKit WROOM 4 MB như bản thử.

| Từ | Đến |
|---|---|
| S3 TX GPIO21 | DevKit RX GPIO16 |
| S3 RX GPIO47 | DevKit TX GPIO17 |
| GND hai bo | GND chung với cảm biến và âm nguồn servo |
| IR 5 V, tác động mức thấp | VCC tới 5 V, GND chung. OUT → 10 kΩ → nút GPIO32 → 20 kΩ → GND |
| HC-SR04 ngăn A | VCC tới 5 V, GND chung. TRIG tới GPIO18. ECHO → 1 kΩ → nút GPIO34 → 2 kΩ → GND |
| Servo xoay PAN 180° | Tín hiệu tới DevKit GPIO25 |
| Servo lật TILT 180° | Tín hiệu tới DevKit GPIO26 |

Chỉ nối tín hiệu tại nút giữa hai điện trở. Không đưa mức 5 V thẳng vào GPIO. Nếu lắp thêm HC, cặp TRIG/ECHO cho B là 19/35, C là 23/39, mỗi ECHO có cầu chia riêng. Không suy ra ngăn B/C đầy hay trống từ chân chưa kết nối.

Khi dùng USB cho hai bo, tháo dây cấp dương ngoài vào VIN/5V của hai bo. Hai servo lấy điện trực tiếp từ nguồn ngoài đúng điện áp và đủ dòng cho cả hai theo thông số servo, chung GND. Không cấp dòng servo qua bo hay breadboard. Theo thiết kế nhóm, đặt một tụ 1000 µF sát mỗi servo, cực âm về GND, điện áp định mức cao hơn nguồn. Trước khi nạp, reset hoặc kết nối USB, tắt nguồn servo và để khay trống vì lúc khởi động cả hai nhận lệnh 90°.

### Lệnh từ thư mục gốc repo

Cài Git và PlatformIO Core hoặc dùng terminal PlatformIO trong VS Code. Với bản clone mới, chọn nhánh bằng lệnh dưới. Nếu máy đang có thay đổi riêng, dùng thư mục clone khác. Đóng Serial Monitor, cầu nối MQTT và các tab giữ COM. USB-UART trên S3 là cổng cần dùng.

```powershell
git clone --branch feat/tram-live-camera-servo https://github.com/NgocMinhNgo/aiot-smart-waste-management-system.git
Set-Location aiot-smart-waste-management-system
pio device list
```

Xác định cổng bằng cách cắm từng bo. Thay COM12 và COM19 nếu khác. Trên máy thử S3 là CH343, DevKit là CH340. PlatformIO tải thư viện lúc build lần đầu. Không cần ZIP SmartBinAI của sketch một bo.

```powershell
pio run -d firmware/camera-espdl -e s3-224
pio run -d firmware/camera-espdl -e s3-224 -t upload --upload-port COM12
```

Chờ S3 khởi động. Nếu DevKit đã chạy bản nhóm thì giữ nguyên. Chỉ nạp các lệnh sau khi cần cài lại DevKit. Để chạy offline dùng bản clone sạch không có cấu hình Wi-Fi/MQTT trong .env.

```powershell
pio run -d firmware/devkit -e devkit
pio run -d firmware/devkit -e devkit -t upload --upload-port COM19
```

Chỉ tiếp tục sau khi mỗi lệnh thành công. Không nạp chéo cổng. Để trở lại bản nhóm, clone riêng repo, checkout `b7b3b06` trong bản đó và nạp lại riêng S3 theo lệnh trên. Trang TramLive sẽ không nhận JPEG với firmware gốc.

## 3. Thử bằng TramLive

1. Giữ nguồn servo tắt. Tải repo về, mở trực tiếp `tools/tram-live/TramLive.html` trong Chrome hoặc Edge trên máy tính. Không mở trang xem mã trên GitHub. Bấm **Kết nối S3** và chọn COM12, sau đó **Đọc DevKit** và chọn COM19. Cả hai dùng 115200 baud. Trang lọc theo VID/PID của hai bộ USB đã thử (1A86:55D3 và 1A86:7523). Nếu dùng USB khác, sửa filters trong connect sau khi kiểm tra thiết bị.
2. Căn camera sao cho thấy trọn khay ở vị trí nghỉ. Khung trái cập nhật khoảng một ảnh/giây với JPEG 5–6 KB. Khi AI chạy, hình có thể dừng. **Tạm dừng xem** vẫn nhận ảnh AI. Đóng trang hoặc rút cáp xem không phải lệnh dừng cơ cấu.
3. Quan sát khay trống 15 giây. Nếu tự sinh lượt, chỉnh hướng, độ nhạy IR và kiểm tra GPIO32 trước khi cấp nguồn servo. Đặt vật nhẹ chắn IR ít nhất 300 ms rồi rút tay. Đối chiếu mã lượt ở khung phải với log `classify`, `bench event` và JSON DevKit. Chờ khay trống ít nhất 600 ms sau chu trình mới thử lại. Lưu JPEG nếu nhãn sai. Thời gian trên trang là tổng các bước AI, chưa gồm truyền USB và chuyển động.
4. Sau khi kiểm tra nguồn và giới hạn cơ khí, thử servo không tải, tháo tay đòn nếu chưa căn tâm. Giữ tay tránh xa, cấp nguồn servo, kiểm tra tâm. Ngắt nguồn để lắp lại tay đòn. Thử với vật nhẹ, luôn có thể ngắt nguồn ngay nếu kẹt, rung, nóng hoặc reset. Không đưa tay vào khay đang chạy. Không dùng ảnh trễ trên màn hình để đánh giá an toàn.
5. Với mỗi nhãn AI thực sự trả về, ghi mã lượt, vật thật, nhãn, góc thực tế, ngăn vật rơi và việc trở về tâm. Thử đủ ba ngăn. Nếu nhãn sai, đánh giá riêng cơ khí theo nhãn nhận được. Không có điều khiển tay trên trang.

| Nhãn | PAN D25 | TILT D26 |
|---|---:|---|
| organic · A | 30° | 90° → 150° → 90° |
| recyclable · B | 90° (có thể đứng yên) | như trên |
| non_recyclable · C | 150° | như trên |

PAN về 90° sau khi TILT về. Chu trình mặc định khoảng 3,3 giây sau khi chấp nhận kết quả. Các góc là giá trị thử trong [config.h](../../firmware/devkit/src/config.h). Nếu cơ khí khác, chỉnh rồi nạp lại riêng DevKit. `sorted` chỉ xác nhận phần mềm đã kết thúc chu trình, không có phản hồi đo góc. Nếu `rejected`, đọc reason trước khi kiểm tra dây servo.

## 4. Bằng chứng và việc còn lại

- Bản S3 build thành công, kiểm tra model trên bo báo Test Pass, RGB đúng thứ tự. Đã xác minh ghi ứng dụng S3, thu và giải mã 12 ảnh xem trước, phát lại qua bộ đọc HTML. Một phiên sau nhận 21 ảnh xem trước. Có cảnh báo căn chỉnh địa chỉ model và NO-SOI lúc khởi động. Nếu cảnh báo JPEG lặp liên tục, kiểm tra cáp camera, nguồn và log trước khi vận hành.
- Lượt 1-39 trong khi đang xem có ảnh AI 5.956 byte, nhãn organic 53,1%. Chụp 37 ms, giải mã 13 ms, xử lý 52 ms, suy luận 606 ms, UART báo 717 ms. Khung này không thấy rõ khay tròn. Cần căn lại góc nhìn và kiểm tra IR. Lượt 1-43 nhận organic 55,9% và DevKit báo sorted. Đây là số đo từng lượt, chưa đánh giá accuracy trên khay thật hoặc xác nhận hai servo đã đổ đúng ngăn.
- Tiếp theo cần thử cơ khí có tải, hiệu chuẩn ba cảm biến, đo nhiều lượt để so độ trễ khi bật/tắt xem trước, thu ảnh khay có nhãn thật và kiểm tra luồng báo cáo mạng. Không đưa ảnh, log USB, .env hoặc dump flash vào Git.

## 5. Dành cho người bảo trì

UART1 giữ nguyên [hợp đồng nhóm](../../docs/contracts/uart.md). UART0 nhận V để xem, S để chỉ nhận ảnh phân loại, X để dừng gửi ảnh. Trang làm mới mỗi 2 giây, S3 hết hạn sau 6 giây. Dòng SBJ gồm số ảnh, mã lượt (~ cho xem trước), số byte, offset, dữ liệu hex. Bộ đệm PSRAM tối đa 65.536 byte. Một ảnh mới có thể thay ảnh xem trước đang gửi. Không dùng cùng cổng với serial bridge.

Kiểm tra giao diện từ thư mục gốc bằng Node.js và jsdom. Lệnh sau cài thư viện kiểm thử trong thư mục tạm.

```powershell
$deps = Join-Path $env:TEMP 'tram-live-test'
npm install --prefix $deps jsdom@24
$env:NODE_PATH = Join-Path $deps 'node_modules'
node tools/tram-live/test-live.cjs
```
