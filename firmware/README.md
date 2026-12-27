# Firmware SmartBin

[Hệ thống](../README.md) · [Thiết kế trạm](../docs/architecture/station-design.md) · [Giao thức UART](../docs/contracts/uart.md) · [MQTT](../docs/contracts/mqtt.md) · [Sơ đồ chân](../docs/hardware/wiring.md)

Hai bo, ba project PlatformIO, dùng chung một thư viện lõi:

| Thư mục | Bo | Việc |
|---|---|---|
| `devkit/` | ESP32-WROOM-32 DevKit | Điều phối mỗi lượt: cảm biến vật, hỏi bo camera qua UART, kiểm tra ngăn đầy, servo, LCD, MQTT |
| `camera-espdl/` | ESP32-S3 N16R8 + OV3660 | **Thiết kế chính:** nhận diện ngay trên chip bằng ESP-DL (ESP-IDF) |
| `camera/` | ESP32-S3 N16R8 + OV3660 | Ba bản Arduino: `fake` trả nhãn ngẫu nhiên, `relay` gửi ảnh sang laptop, `capture` thu ảnh khay cho bộ dữ liệu |
| `lib/smartbin_core/` | cả hai | Khung UART, máy trạng thái một lượt, mức đầy, payload MQTT, tiền xử lý ảnh. C++11 thuần |
| `test/` | PC | Unit test cho `smartbin_core`, chạy bằng g++ |
| `tools/load_env.py` | lúc build | Đưa `.env` ở gốc repo vào firmware |

**Đã kiểm ở đâu.** `smartbin_core` có 50 test chạy trên PC. Mọi bản firmware biên dịch được bằng PlatformIO. **Chưa bản nào được nạp và chạy trên bo thật**: góc servo, chiều cảm biến IR, địa chỉ LCD, chân camera, hướng ảnh, thời gian suy luận và độ chính xác trên chip đều phải đo trên phần cứng.

## Test trên PC, không cần bo

~~~powershell
sh firmware/test/run-native-tests.sh
~~~

Cần g++ hoặc clang++ hỗ trợ C++11 và một shell POSIX (Git Bash trên Windows). Các test đi theo từng quy tắc trong thiết kế: chờ 2 giây rồi thử lại một lần với cùng `eventId`, bỏ phản hồi cũ, ngăn đầy thì từ chối và không quay servo, sau khi từ chối phải chờ khay trống, bộ đệm 50 sự kiện bỏ cái cũ nhất, `fill` chỉ gửi khi lệch từ 5 điểm hoặc khi ngăn vượt qua ngưỡng đầy.

Phần tiền xử lý ảnh được so **từng byte** với mã huấn luyện (`smartbin.models.prepare` và `tensor_from_canvas`): resize kiểu Pillow, đệm xám 114, chuẩn hóa và lượng tử hóa INT8. Dữ liệu đối chứng nằm ở `test/native/fixtures/preprocess.bin`; chỉ tạo lại khi đổi tiền xử lý hoặc đổi phiên bản Pillow:

~~~powershell
smartbin-ai\.venvs\smartbin-api\Scripts\python.exe firmware/test/make_preprocess_fixtures.py
~~~

## Cấu hình lúc build

Chép `.env.example` ở gốc repo thành `.env` rồi điền `WIFI_SSID`, `WIFI_PASSWORD`, `STATION_ID`, `MQTT_HOST`, `MQTT_PORT` và nếu broker có mật khẩu thì `MQTT_USERNAME`, `MQTT_PASSWORD`. Bản `relay` cần thêm `AI_HOST`, `AI_PORT`; bản `capture` cần Wi-Fi và nên có `CAPTURE_TOKEN`. Các giá trị được biên dịch thẳng vào firmware, nên file `.bin` chứa mật khẩu Wi-Fi: đừng chia sẻ file đó. Không có `.env` thì firmware vẫn build và vẫn phân loại, chỉ không gửi dữ liệu. Bản `camera-espdl` không dùng mạng nên không đọc `.env`.

## Build và nạp

Cài [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html), cắm bo qua USB.

~~~powershell
pio run -d firmware/devkit -t upload
pio run -d firmware/camera-espdl -e s3-224 -t upload
pio device monitor -d firmware/devkit
~~~

Trên Windows, nếu build báo `CreateProcess: No such file or directory` thì đường dẫn quá dài. Đặt `PLATFORMIO_CORE_DIR` về một đường dẫn ngắn (ví dụ `C:\pio`), và nếu vẫn lỗi thì chép repo về gần gốc ổ đĩa. Đừng gán ổ ảo bằng `subst` cho thư mục repo: PlatformIO vẫn dùng đường dẫn thật, và bước gắn model vào `camera-espdl` sẽ hỏng.

Khi cắm USB để nạp hoặc xem log, rút dây `VIN` của bo đó và giữ GND (quy tắc W-2 trong sơ đồ chân).

## DevKit

- **Hai tác vụ FreeRTOS.** Tác vụ phân loại chạy ở core 1 và không gọi mã mạng. Tác vụ mạng chạy ở core 0, lo Wi-Fi, NTP và MQTT. Hai bên chỉ gặp nhau ở `shared.h`. Mất mạng thì mất telemetry, không mất phân loại.
- **Thứ tự ngăn.** A, B, C lần lượt là `organic`, `recyclable`, `non_recyclable`, khớp ví dụ `A42 B10 C91%` trên LCD.
- **Nút 1** giữ 2 giây khi ba ngăn đang trống: đo và lưu khoảng cách tới đáy từng ngăn vào NVS. Trước khi hiệu chuẩn, bản devkit giả định 30 cm. [Ready2](../docs/hardware/ready2.md) dùng 19,6 / 20,0 / 19,7 cm cho A/B/C.
- **Nút 2** bấm: hiện mã trạm, số lần khởi động và địa chỉ IP trong 4 giây. Ý nghĩa hai nút là đề xuất, nhóm chưa chốt (câu hỏi mở Q16).
- **Góc servo** trong `devkit/src/config.h` (`SB_PAN_*_DEG`, `SB_TILT_*_DEG`) là số tạm. Đo lại trên thân thùng sau buổi thử cơ khí.
- **Ngưỡng tin cậy** `SB_MIN_CONFIDENCE_PERMILLE` mặc định 0, tức chấp nhận mọi nhãn, vì chưa có ngưỡng nào được hiệu chuẩn trên khay thật.

## Bo camera: nhận diện trên chip (`camera-espdl/`)

ESP-IDF 5.5 và ESP-DL 3.3, build bằng PlatformIO hoặc `idf.py`. Model `.espdl` trong `smartbin-ai/models/` được gắn thẳng vào firmware. Lần build đầu PlatformIO tải ESP-IDF (khoảng 1 GB) và tự cài PyYAML vào `.pio/python-deps`, vì các script cấu hình của ESP-DL cần gói này. File nạp khoảng 4 MB.

| Bản build | Model | Ghi chú |
|---|---|---|
| `s3-tray` | [tray-12.1.5-roi/model.espdl](../smartbin-ai/models/tray-12.1.5-roi/README.md) | Ready2, cắt 240×240 tại (55, 0) trước khi resize 224×224 |
| `s3-224` | `mobilenet-v2-224.espdl` | Baseline toàn ảnh |
| `s3-160` | `mobilenet-v2-160.espdl` | Dùng nếu bản 224 quá chậm hoặc thiếu RAM |

Mỗi yêu cầu: chụp JPEG 320×240, giải mã ra RGB, letterbox về kích thước model, lượng tử hóa INT8, chạy model, softmax, trả `RES` qua UART. Lúc khởi động firmware tự kiểm ba thứ và từ chối phục vụ nếu sai:

1. **Test vector của model.** File `.espdl` chứa sẵn một đầu vào và đầu ra mong đợi; firmware chạy lại và so. Sai nghĩa là chip tính khác bản mô phỏng trên PC.
2. **Dạng tensor.** Đầu vào phải là INT8 `1×N×N×3`, đầu ra 3 logit. Số mũ lượng tử hóa được đọc từ model; firmware cảnh báo nếu khác `manifest.json`.
3. **Thứ tự kênh màu của bộ giải mã JPEG**, bằng một ảnh đỏ 16×16 gắn sẵn.

Mỗi lượt firmware in một dòng `bench ...` gồm thời gian chụp, giải mã, tiền xử lý, chạy model và bộ nhớ còn trống, đúng thứ tự cột của [mẫu đo](../smartbin-ai/data/templates/board-events.csv).

**Việc phải làm trên bo trước khi tin kết quả:**

- Đo `model_ms`. Mốc của nhóm là phản hồi trong 1 giây; chưa ai đo MobileNetV2 224 trên chip này.
- Độ chính xác. Bản INT8 mô phỏng trên PC đã tụt còn 90,2 % (224) và 87,5 % (160), lớp tồn dư chỉ còn 73 % và 67 % recall ([báo cáo](../smartbin-ai/docs/edge/README.md)). Firmware này chạy đúng model đó, không làm nó tốt hơn.
- Bộ giải mã JPEG trên chip khác libjpeg của Pillow vài mức xám mỗi điểm ảnh, nên logit sẽ lệch nhẹ so với Python trên cùng một file JPEG. Phần sau giải mã thì khớp từng byte.
- Chân camera, hướng ảnh (`kVflip`, `kHmirror` trong `main/board.h`) và ánh sáng trong thùng.

## Bo camera: hai bản thay thế (`camera/`)

| Bản build | Dùng khi nào | Hoạt động |
|---|---|---|
| `fake` | Bước 4 của kế hoạch lắp ráp, khi chưa cần model | Trả nhãn ngẫu nhiên sau 300 ms. Đặt `-DSB_FAKE_DROP_EVERY=3` để cứ 3 yêu cầu thì im lặng một lần, thử nhánh timeout của DevKit |
| `relay` | Phương án B | Chụp JPEG 800×600, POST tới FastAPI trên laptop, chuyển kết quả về UART |

Bản `relay` cần API nghe trên mạng LAN: chạy `start-api.ps1 -BindHost 0.0.0.0` hoặc `docker compose --profile ai up -d`. Phương án B làm việc phân loại phụ thuộc Wi-Fi, trái với ADR-0002, nên cần một ADR mới trước khi dùng chính thức.

Ba bản nhận diện (`camera-espdl`, `fake`, `relay`) nói cùng một giao thức UART, nên DevKit không cần biết bản nào đang chạy.

## Bo camera: thu ảnh khay (bản `capture` trong `camera/`)

Bản này biến bo camera thành công cụ thu dữ liệu: không UART, không model. Bo vào Wi-Fi và trả một ảnh JPEG vừa chụp mỗi khi laptop hỏi. Mặc định ảnh là 320×240, cùng kích thước, chất lượng JPEG và chiều lật với bản nhận diện trên chip, nên ảnh thu được là thứ model sẽ thấy khi trạm chạy thật.

~~~powershell
pio run -d firmware/camera -e capture -t upload
pio device monitor -d firmware/camera
~~~

Log in ra địa chỉ của bo, ví dụ `ready: http://192.168.1.50/`. Địa chỉ đó trả trạng thái dạng JSON; `/capture` trả một ảnh, thêm `?size=vga` hoặc `?size=svga` nếu cần ảnh lớn hơn. Lệnh `python -m smartbin.collect` trên laptop lấy ảnh, lưu đúng cấu trúc thư mục và ghi sổ duyệt nhãn: xem [hướng dẫn dữ liệu](../smartbin-ai/data/README.md#bổ-sung-và-kiểm-thử-ảnh-khay-thật).

- **Đặt `CAPTURE_TOKEN` trong `.env` trước khi build.** Để trống thì ai cùng Wi-Fi cũng lấy được ảnh từ camera. Kết nối là HTTP không mã hóa, token cũng đi dạng rõ, nên chỉ dùng trong mạng của nhóm.
- **Chụp đúng chỗ trạm sẽ chạy:** camera gắn trên thân thùng, cùng đèn, cùng khay. Ảnh chụp ở chỗ khác không nói được gì về trạm.
- **Chiều ảnh.** `SB_CAMERA_VFLIP`, `SB_CAMERA_HMIRROR` trong `camera/src/config.h` phải bằng `kVflip`, `kHmirror` trong `camera-espdl/main/board.h`. Nếu ảnh thu về bị ngược, sửa cả hai nơi.
- **Thu xong thì nạp lại bản nhận diện.** Bản `capture` không trả lời UART, nên DevKit sẽ hết thời gian chờ ở mọi lượt.

Bản này mới được biên dịch và thử với một bo giả trên PC, chưa chạy trên bo thật.

## Thử UART bằng máy tính

[tools/uart](../tools/uart/README.md) có bộ giả lập cho cả hai phía, dùng một bộ chuyển USB-UART 3,3 V.
