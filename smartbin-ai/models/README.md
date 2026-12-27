# Chạy thử và tích hợp SmartBin AI

**Trạm Ready2** dùng [V12.1.5 ROI INT8](tray-12.1.5-roi/README.md) trong thư mục con, kèm kết quả riêng. Chọn `-e s3-tray` khi nạp S3.

Các file cấp gốc trong bảng dưới thuộc baseline-v2-evalfix, epoch 9. Mô hình đã học trên V2. File manifest.json ghi SHA-256, thứ tự nhãn, tiền xử lý và thông số tensor cho từng bản. Giữ thông tin nguồn ở [data](../data/README.md).

| File | Dùng ở đâu |
|---|---|
| best.pt | API Python CPU, đánh giá và xuất lại model |
| mobilenet-v2-224.onnx, mobilenet-v2-160.onnx | ONNX Runtime FP32, tensor pixels NCHW, đầu ra logits |
| mobilenet-v2-224.espdl, mobilenet-v2-160.espdl | ESP-DL, target esp32s3 W8A8, thử 224 trước rồi đo 160 nếu thiếu RAM hoặc thời gian |

## API cho backend

Mở PowerShell trong smartbin-ai. Lần đầu cần mạng để tải thư viện. Chạy script trong tiến trình riêng. Có thể thêm -CheckOnly để thoát sau khi kiểm tra.

~~~powershell
powershell.exe -NoProfile -File .\start-api.ps1
~~~

Ở cửa sổ PowerShell thứ hai, thay đường dẫn bằng JPEG trên máy. API chỉ nghe localhost theo mặc định. Backend trên máy khác hoặc trong container cần cấu hình địa chỉ kết nối phù hợp.

~~~powershell
Invoke-RestMethod http://127.0.0.1:8000/health
Invoke-RestMethod -Method Post -Uri 'http://127.0.0.1:8000/predict?eventId=17-42' -ContentType 'image/jpeg' -InFile '.\item.jpg'
~~~

Body là byte JPEG thô, tối đa 2 MiB và 2 triệu pixel. Phản hồi gồm eventId, label, confidence (0–1) và modelVersion. Kiểm tra ID trước khi dùng kết quả. 413 quá giới hạn, 415 sai kiểu, 422 sai ảnh hoặc ID, 429 đang bận. API luôn chọn một trong ba lớp khi dự đoán thành công. Chưa hiệu chuẩn ngưỡng từ chối trên thùng. Không tự động điều khiển servo bằng kết quả kiểm thử.

Nếu cài thủ công, dùng [README AI](../README.md). Lệnh python -m smartbin.check_bundle kiểm SHA-256 và gọi API trong tiến trình bằng JPEG tổng hợp. Thêm --onnx sau khi cài requirements-export.txt để so logits hai bản ONNX với PyTorch. Đây là kiểm tra kết nối và tính nhất quán, không đo accuracy.

## Bàn giao cho người viết firmware

Bản firmware viết theo các bước dưới đây nằm ở [firmware/camera-espdl](../../firmware/README.md#bo-camera-nhận-diện-trên-chip-camera-espdl). Nó mới được biên dịch, chưa chạy trên bo; phần tiền xử lý đã được so từng byte với `prepare` trên PC.

1. Dùng ESP-IDF và ESP-DL cho ESP32-S3, nạp một file .espdl. File này là mô hình, chưa phải firmware có thể flash độc lập. Chạy [test và profile](https://docs.espressif.com/projects/esp-dl/en/latest/tutorials/how_to_load_test_profile_model.html) với test vector nhúng trước khi kết nối camera.
2. Cố định chiều camera. RGB, resize bilinear giữ tỷ lệ, làm tròn theo [prepare](../smartbin/models.py), pad xám 114 ở giữa. Chuẩn hóa (pixel / 255 - mean) / std. Kiểm layout và exponent runtime theo manifest. Tensor ESP-DL INT8 NHWC dùng scale 2^exponent, làm tròn theo ESP32-S3 rồi chặn [-128,127]. Giải lượng tử logits trước softmax. Không dùng chung exponent đầu ra của hai bản.
3. So sánh với Python trên cùng JPEG và đo trên bo. ONNX trong Git là file sau simplification của PPQ. Hash trước simplification nằm ở pre_simplification_sha256. Xem [báo cáo](../docs/edge/README.md) và [cách xuất lại](../EDGE.md). Không cần calibration.npy để inference.
4. Theo [kiến trúc](../../docs/adr/0002-two-boards-linked-by-uart.md), DevKit quản lý sự kiện, S3 trả nhận diện qua UART. Cần chốt giao thức với nhóm, viết firmware, backend và web. API laptop là đường thử tích hợp và dự phòng.
