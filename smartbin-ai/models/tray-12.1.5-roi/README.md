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
