# SmartBin · Hệ thống phân loại rác AIoT

**AI trên khay** · [V12.1.5 ROI INT8](smartbin-ai/models/tray-12.1.5-roi/README.md) dùng cấu hình `s3-tray` cho ESP32-S3. Ghép với `ready2` trên DevKit.

**Ready2** đã thử truyền dữ liệu qua Wi-Fi và MQTT lên dashboard. Xem [cách nạp DevKit khi chưa lắp còi và nút, hiệu chuẩn USB và sơ đồ dây](docs/hardware/ready2.md).

Mỗi lượt, người dùng đặt một vật lên khay. Hệ thống cần nhận diện vật, kiểm tra ngăn đích và điều khiển khay để phân loại vào một trong ba ngăn. Khi không có kết quả hợp lệ hoặc ngăn đã đầy, trạm từ chối lượt đó.

**Thử nghiệm phần cứng 18–19/12/2026.** Hai bo đã chạy offline. ESP32-S3 nhận diện bằng ESP-DL, DevKit gửi yêu cầu qua UART và báo kết thúc chu trình. Đã nhận JPEG khi xem trực tiếp. Cần kiểm chứng chuyển động và ngăn đổ thực tế, hiệu chuẩn mức đầy và đo độ chính xác trên khay. Xem [bàn giao, cách nạp và thử hai servo với TramLive](tools/tram-live/README.md).

## Đọc theo thứ tự nào?

1. [Thuật ngữ](GLOSSARY.md) và [thiết kế trạm](docs/architecture/station-design.md) giải thích một lượt phân loại. [Slide checkpoint 1](docs/presentations/checkpoint-1/Group01_SmartBin_Design.pptx) lưu thiết kế giai đoạn đầu. Khi có khác biệt, đối chiếu các quyết định [nguồn điện](docs/adr/0001-mains-power-for-prototype.md) và [hai bo nối UART](docs/adr/0002-two-boards-linked-by-uart.md).
2. [Bàn giao AI, dữ liệu và kết quả](smartbin-ai/docs/edge/README.md) tổng hợp các thí nghiệm, giới hạn và công việc tiếp theo. [Hướng dẫn chạy](smartbin-ai/README.md) có các lệnh train, đánh giá và khởi động FastAPI.
3. [Kế hoạch lắp ráp](docs/hardware/build-plan.md), [sơ đồ chân](docs/hardware/wiring.md), [hướng dẫn cảm biến IR](docs/hardware/ir-sensor-setup.md), [bản vẽ](docs/hardware/smartbin-v1-drawings-assembly.html) và [mô hình 3D](docs/hardware/smartbin-v1-assembly-3d.html) dành cho phần cứng. Mở file HTML cục bộ sau khi clone.
4. [Hợp đồng MQTT dự thảo](docs/contracts/mqtt.md) dành cho firmware và backend, và [giao thức UART dự thảo](docs/contracts/uart.md) giữa hai bo. Cả hai còn chờ nhóm duyệt.

## Kiến trúc dự kiến

~~~text
Cảm biến phát hiện vật → DevKit ── yêu cầu qua UART ──→ ESP32-S3 + OV3660
                            ←── nhãn, điểm tin cậy ───
                          │
                          ├─ kiểm tra ngăn đầy → điều khiển servo hoặc từ chối
                          └─ MQTT → backend → lưu sự kiện và hiển thị trên web
~~~

DevKit quản lý lượt và truyền dữ liệu mạng. Theo thiết kế chính, S3 phân loại tại chỗ. Nếu cần dùng laptop, S3 sẽ phải gửi JPEG qua mạng đến FastAPI rồi chuyển kết quả về UART. Nhóm cần thống nhất thay đổi kiến trúc trước khi bật phương án dự phòng.

## Chạy toàn hệ thống trên một máy

Cần Docker Desktop. Lệnh dưới dựng broker MQTT, MongoDB, backend và web. Chép `.env.example` thành `.env` nếu muốn đổi cổng hoặc đặt mật khẩu broker; không có `.env` thì dùng mặc định.

~~~powershell
docker compose up -d --build
~~~

Mở http://localhost:8080. Khi chưa có trạm thật, chạy một trạm giả lập (cần Node.js 20.19 trở lên):

~~~powershell
Set-Location backend
npm install
npm run simulate -- --station sb-01
~~~

Trạm thật kết nối tới cổng 1883 của máy này qua Wi-Fi. Cổng đó mở ra mạng LAN, vì vậy hãy đặt `MQTT_USERNAME` và `MQTT_PASSWORD` trong `.env` khi không ở mạng thử nghiệm riêng. Cũng trong `.env`, `DASHBOARD_PASSWORD` bật màn hình đăng nhập cho web, còn `MONGO_USER` và `MONGO_PASSWORD` đặt tài khoản cho cơ sở dữ liệu (phải đặt trước lần chạy đầu tiên). Dừng bằng `docker compose down`, thêm `-v` để xóa cả dữ liệu.

## Kiểm thử

Mỗi lần push, GitHub Actions chạy các bộ test dưới đây (`.github/workflows/ci.yml`); khi firmware hoặc model thay đổi, nó biên dịch thêm mọi bản firmware (`firmware.yml`).

| Phần | Lệnh, chạy từ gốc repo | Cần |
|---|---|---|
| AI | `Set-Location smartbin-ai; .\.venvs\smartbin-api\Scripts\python.exe -m unittest discover -s tests` | môi trường do `start-api.ps1` tạo |
| Giao thức UART (Python) | `Set-Location tools/uart; py -3.12 -m unittest` | Python 3.12 |
| Lõi firmware | `sh firmware/test/run-native-tests.sh` | g++ và Git Bash |
| Backend | `Set-Location backend; npm install; npm test` | Node.js 20.19+ |
| Web | `Set-Location web; npm install; npm test` | Node.js 20.19+ |
| Firmware | `pio run -d firmware/devkit`, `pio run -d firmware/camera-espdl -e s3-224 -e s3-160`, `pio run -d firmware/camera -e fake -e relay -e capture` | PlatformIO |

## Kiểm tra nhanh sau khi clone

Với Python 3.12, chạy tại gốc repo. Lệnh chỉ đọc metadata và không tải ảnh hay trọng số.

~~~powershell
Set-Location smartbin-ai
py -3.12 -m smartbin.manifests
py -3.12 -m unittest discover -s tests -p test_manifests.py -v
~~~

## Chạy AI ngay sau khi clone

Repo có sẵn [checkpoint, ONNX và ESP-DL](smartbin-ai/models/README.md). Từ thư mục gốc trên Windows có Python 3.12 x64, chạy lệnh sau để tạo môi trường CPU riêng, kiểm tra model và mở API tại http://127.0.0.1:8000/docs.

~~~powershell
powershell.exe -NoProfile -File .\smartbin-ai\start-api.ps1
~~~

Nếu máy chặn script, dùng [lệnh cài thủ công](smartbin-ai/README.md). Dùng Ctrl+C để dừng. [Kiểm thử JPEG và giao tiếp với backend](smartbin-ai/models/README.md). Chỉ cần xin bộ ảnh riêng khi train, đánh giá dataset hoặc tạo lại calibration. Giữ ảnh, cache, ZIP và các lần train cá nhân ngoài Git.

## Mốc tích hợp

Mục tiêu 20/12 trong kế hoạch nhóm là phản hồi trong 1 giây và đúng tối thiểu 21/30 vật thật. Ưu tiên chạy thử UART bằng bộ giả lập, kiểm tra model trên bo, rồi đo trong thùng. Ghi cả lỗi và thời gian chờ. Kết quả public hiện có chưa chứng minh đã đạt mốc này.
