# SmartBin · Hệ thống phân loại rác AIoT

Mỗi lượt, người dùng đặt một vật lên khay. Hệ thống cần nhận diện vật, kiểm tra ngăn đích và điều khiển khay để phân loại vào một trong ba ngăn. Khi không có kết quả hợp lệ hoặc ngăn đã đầy, trạm từ chối lượt đó.

**Trạng thái ngày 13/12/2026.** Đã có mô hình chạy trên máy tính, API dự phòng và kết quả mô phỏng INT8. Việc chạy trên ESP32-S3 trong thùng thật vẫn cần kiểm chứng. Các thư mục `firmware/`, `backend/` và `web/` hiện chỉ có file giữ chỗ. Chưa có bản chạy toàn hệ thống bằng Docker Compose.

## Đọc theo thứ tự nào?

1. [Thuật ngữ](GLOSSARY.md) và [thiết kế trạm](docs/architecture/station-design.md) giải thích một lượt phân loại. [Slide checkpoint 1](docs/presentations/checkpoint-1/Group01_SmartBin_Design.pptx) lưu thiết kế giai đoạn đầu. Khi có khác biệt, đối chiếu các quyết định [nguồn điện](docs/adr/0001-mains-power-for-prototype.md) và [hai bo nối UART](docs/adr/0002-two-boards-linked-by-uart.md).
2. [Bàn giao AI, dữ liệu và kết quả](smartbin-ai/docs/edge/README.md) tổng hợp các thí nghiệm, giới hạn và công việc tiếp theo. [Hướng dẫn chạy](smartbin-ai/README.md) có các lệnh train, đánh giá và khởi động FastAPI.
3. [Kế hoạch lắp ráp](docs/hardware/build-plan.md), [sơ đồ chân](docs/hardware/wiring.md), [bản vẽ](docs/hardware/smartbin-v1-drawings-assembly.html) và [mô hình 3D](docs/hardware/smartbin-v1-assembly-3d.html) dành cho phần cứng. Mở file HTML cục bộ sau khi clone.
4. [Hợp đồng MQTT dự thảo](docs/contracts/mqtt.md) dành cho firmware và backend. Chốt riêng định dạng UART giữa hai bo trước khi ghép AI.

## Kiến trúc dự kiến

~~~text
Cảm biến phát hiện vật → DevKit ── yêu cầu qua UART ──→ ESP32-S3 + OV3660
                            ←── nhãn, điểm tin cậy ───
                          │
                          ├─ kiểm tra ngăn đầy → điều khiển servo hoặc từ chối
                          └─ MQTT → backend → lưu sự kiện và hiển thị trên web
~~~

DevKit quản lý lượt và truyền dữ liệu mạng. Theo thiết kế chính, S3 phân loại tại chỗ. Nếu cần dùng laptop, S3 sẽ phải gửi JPEG qua mạng đến FastAPI rồi chuyển kết quả về UART. Nhóm cần thống nhất thay đổi kiến trúc trước khi bật phương án dự phòng.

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
