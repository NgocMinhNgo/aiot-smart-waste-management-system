# SmartBin trên khay · V12.1.5 ROI INT8

Bản triển khai MobileNetV2 cho ESP32-S3 N16R8 CAM của nhóm. Model được nhúng lúc biên dịch. S3 trả kết quả qua UART cho DevKit, không cần API, thẻ SD hay Wi-Fi để phân loại. Hai cấu hình baseline và API dùng checkpoint cũ vẫn được giữ riêng.

## Nạp từ thư mục gốc repo

Đóng các chương trình đang dùng cổng, ngắt nguồn servo và để khay trống. Chọn cổng USB-UART thực tế thay cho COM12. Xem [đấu dây, nguồn và DevKit Ready2](../../../docs/hardware/ready2.md). Không cần nạp lại DevKit nếu đã chạy Ready2.

~~~powershell
pio run -d firmware/camera-espdl -e s3-tray
python firmware/camera-espdl/tools/check_tray.py
pio run -d firmware/camera-espdl -e s3-tray -t upload --upload-port COM12
~~~

Ở 115200 baud, kiểm tra log khởi động có `model tray-12.1.5-roi ready` và `SBVIEW1 ready`. Đóng Serial Monitor trước khi dùng Chrome hoặc Edge.

- **Thử riêng camera** — Mở [XemCam.html](../../../tools/tram-live/XemCam.html), kết nối S3, bật khung ROI để căn khay. Bấm **Chụp & phân loại** để chạy AI một lần. Ảnh nhỏ đi cùng kết quả, ảnh lớn tiếp tục xem trực tiếp. Có thể lưu JPEG và tìm nhãn tham khảo. Lệnh USB không điều khiển servo. DevKit vẫn có thể kích cơ cấu qua IR nên giữ servo ngắt điện khi thử tay.
- **Chạy cả trạm** — Ngắt XemCam rồi mở [TramLive.html](../../../tools/tram-live/TramLive.html). Thử một vật trên khay. Kiểm tra cùng mã sự kiện trên hai bo. Khi đã kiểm tra nguồn và hành trình, thử cơ cấu với tay ở ngoài vùng chuyển động.

## Đầu vào và đầu ra

Ảnh JPEG 320 × 240 giải mã thành RGB. Cắt hình vuông cố định x = 55…294, y = 0…239 rồi resize về 224 × 224. Đây là vùng cố định theo vị trí camera. Căn lại khay nếu thay đổi vị trí lắp. Tensor đầu vào INT8 có số mũ −6, logits có số mũ −4. Thứ tự đầu ra là hữu cơ, tái chế, không tái chế.

## Kết quả và giới hạn

[score.json](score.json) lưu báo cáo xuất model QAT, CLE và hiệu chỉnh bias. Các tệp trung gian được liệt kê trong báo cáo chỉ để đối chiếu nguồn gốc. Gói này gồm model triển khai và báo cáo, không kèm bộ ảnh hoặc checkpoint huấn luyện.

| Tập đánh giá | Ảnh | Accuracy | Macro F1 |
| --- | ---: | ---: | ---: |
| Test ảnh khay tạo | 1.099 | 94,27% | 94,20% |
| Holdout camera thật | 64 | 84,38% (54/64) | Không đủ 3 lớp |

Tập camera thật có 12 ảnh tái chế và 52 ảnh không tái chế. Chưa đo độ chính xác hữu cơ trên tập đó. Ngưỡng 0,87 trong báo cáo là ngưỡng đánh giá, XemCam chỉ cảnh báo. Với ngưỡng này 40/108 ảnh ngoài danh mục vẫn được chấp nhận. DevKit có cấu hình ngưỡng riêng. Các số này chưa đo tỷ lệ đưa rác vào đúng ngăn của hệ thống cơ khí.

SHA-256 của `model.espdl` (2.511.808 byte)

~~~text
152b465369fcc8d519f5060179853c026ca4b7af03ca12ad0e8739490a9dae75
~~~

## Vì sao chọn V12.1.5 cho Ready2?

Trên khay thật, nhóm ưu tiên nhận đúng cả hai nhóm vật đã đo được. Vì có 52 ảnh không tái chế (N) và chỉ 12 ảnh tái chế (R), accuracy tổng nghiêng về N. Balanced accuracy (BA) cho hai nhóm trọng số bằng nhau, tính bằng trung bình của số R đúng chia 12 và số N đúng chia 52.

Bảng so sánh tám bản INT8 trước khi áp ngưỡng từ chối. Hai cột cuối đo trên ảnh khay tạo đủ ba lớp. Các điểm số tính theo %.

| Bản | Cấu hình | R đúng /12 | N đúng /52 | Accuracy camera | BA camera | Macro F1 validation | Accuracy test |
|---|---|---:|---:|---:|---:|---:|---:|
| 12.1.0 | `adapt-roi__plain256` | 8 | 45 | 82,81 | 76,60 | 88,93 | 89,44 |
| 12.1.1 | `adapt-roi__clebias256` | 9 | 47 | 87,50 | 82,69 | 90,17 | 91,36 |
| 12.1.2 | `adapt-roi__plain512` | 9 | 45 | 84,38 | 80,77 | 88,48 | 89,99 |
| 12.1.3 | `adapt-roi__plain1024` | 9 | 44 | 82,81 | 79,81 | 87,76 | 89,81 |
| 12.1.4 | `qat-roi__plain256` | 9 | 42 | 79,69 | 77,88 | 94,03 | 95,18 |
| 12.1.5 | `qat-roi__clebias256` | 11 | 43 | 84,38 | 87,18 | 93,88 | 94,27 |
| 12.1.6 | `adapt-mixed__plain256` | 8 | 36 | 68,75 | 67,95 | 87,45 | 88,35 |
| 12.1.7 | `qat-mixed__plain256` | 12 | 32 | 68,75 | 80,77 | 90,46 | 91,08 |

V12.1.5 nhận đúng thêm 2 ảnh R nhưng ít hơn 4 ảnh N so với V12.1.1. V12.1.1 dẫn đầu về accuracy camera, còn V12.1.5 dẫn đầu về BA camera. V12.1.4 có macro F1 validation cao nhất. So với bản này, V12.1.5 giữ cùng QAT và ROI, thêm CLE và hiệu chỉnh bias khi xuất INT8, nhận đúng thêm 3 ảnh camera.

Đây là lựa chọn cho bản demo. Do đã dùng 64 ảnh để so sánh và chọn model, cần đánh giá lại trên bộ ảnh camera độc lập gồm cả ba lớp, với vật và buổi chụp mới. Giữ nguyên model, ROI và ngưỡng trong lần đánh giá đó. Ghi riêng các lần từ chối và các lần cơ cấu đổ sai ngăn.
