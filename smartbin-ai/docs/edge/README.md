# Bàn giao AI và tích hợp · 13/12/2026

[Quay lại hệ thống](../../../README.md) · [Chạy baseline](../../README.md) · [Xuất model](../../EDGE.md) · [Quy tắc gán nhãn](../../data/POLICY.md)

## Đã làm được gì?

- PC RTX 3060 đã fine-tune MobileNetV2 pretrained 224×224, đầu ra theo thứ tự organic, recyclable, non_recyclable. Đã sửa lỗi BatchNorm khi validation bằng model.eval() và thêm regression test. Bản baseline-v2-evalfix chọn epoch 9 theo validation. [Test V2](../baselines/baseline-v2-evalfix/metrics.json) đúng 3.558/3.651 ảnh, accuracy 97,45%, macro-F1 97,29%. Trong 93 ảnh sai có 28 ảnh confidence ≥95%. Cần chọn ngưỡng trên validation thực và báo cả tỷ lệ chấp nhận.
- Thử PTQ W8A8 bằng ESP-PPQ 1.3.15, target esp32s3, cùng checkpoint, cùng 3.639 ảnh **validation V2**, calibration 192 ảnh train ban đầu. [Môi trường chạy](versions.txt). Bảng dưới là kết quả mô phỏng trên PC. Dung lượng là số byte của file xuất.

| Input | Accuracy FP32 → INT8 | Macro-F1 FP32 → INT8 | Recall non_recyclable FP32 → INT8 | Model ESP-DL |
|---|---|---|---|---|
| [224](comparison-224.json) | 97,61 → 90,19% | 97,32 → 88,38% | 95,38 → 73,18% | [2.511.840](ptq-224.json) |
| [160](comparison-160.json) | 96,48 → 87,50% | 96,17 → 84,66% | 96,27 → 66,61% | [2.438.080](ptq-160.json) |

Bản 224 mất 298 dự đoán đúng và sửa được 28 lỗi cũ. Nhầm non_recyclable sang recyclable tăng từ 18 lên 119. PackWISE chiếm 66 trong 119 trường hợp, trong khi calibration cũ chỉ có một ảnh nguồn này. Xem thống kê theo nguồn [224](sources-224.csv) và [160](sources-160.csv). Thử thay calibration trên cùng validation trước khi kết luận nguyên nhân. Ưu tiên 224, thử 160 nếu thiếu bộ nhớ hoặc quá chậm.

## Dữ liệu nào dùng vào việc gì?

| Bộ | Train / validation / test | Mục đích |
|---|---|---|
| V2 | 17.106 / 3.639 / 3.651 | [Manifest cố định](../../data/split.csv) của baseline và PTQ trên |
| V3 | 16.981 / 3.614 / 3.575 | Tách 58 ảnh đề xuất bỏ và 168 ảnh cần duyệt. Đã kiểm file toàn bộ, chưa xác nhận ngữ nghĩa toàn bộ |
| Tray V5 | 486 / 109 / 95 | 690 ảnh công khai chọn qua thumbnail, gồm 319 từ V4. Tập con của V3, không phải ảnh camera thật |
| Calibration V3 | 192 / 0 / 0 | 64 ảnh mỗi nhãn, gồm 10 ảnh PackWISE. Chưa có kết quả PTQ với bộ này |

V5, B02 (441) và B03 (1.388) có bảng chờ người duyệt bên ngoài Git. Các cột quyết định còn trống lúc lập báo cáo. Không cộng các đợt này vào số mẫu huấn luyện. Duyệt từng vật, tình trạng bẩn, ảnh quảng cáo, crop quá hẹp, vật trùng và quyền sử dụng trước khi hợp nhất. Giữ nguồn và lý do. [Tài liệu nguồn](../../data/README.md).

Chạy từ smartbin-ai với thư mục output mới để dựng các CSV từ SHA-256. Các ảnh đã có ở data/images dùng chung cho cả ba manifest.

~~~powershell
py -3.12 -m smartbin.manifests --out runs/manifests
~~~

Script tạo split-v3.csv, split-tray-v5.csv và calibration-v3.csv. Với thí nghiệm train riêng, thay --manifest và --out trong [lệnh baseline](../../README.md). Giữ split.csv gốc cho checkpoint V2. Đã xem lỗi test khi lọc ảnh nên không dùng V3/V5 để chứng minh khả năng tổng quát của V2. Sau khi hoàn thành audit, train lại từ ImageNet rồi đánh giá độc lập bằng vật mới.

## Model có sẵn và dữ liệu cần lấy riêng

- Xem báo cáo và dựng manifest chỉ cần Git. API dùng [models/best.pt](../../models/README.md) có sẵn, SHA-256 `da0fa2148eac86e5f489dba62dd17e382be9e0017eedf1ae9bf662f04ae31d98`. Kiểm bằng Get-FileHash.
- Để train hoặc đánh giá, lấy bộ JPEG chuẩn hóa V2 đúng cấu trúc data/images/<nguồn>/<nhãn> từ nhóm theo quyền sử dụng. Manifest chứa đường dẫn và hash. Tải lại ảnh thô từ từng nguồn chưa đủ tái tạo các crop.
- Để thử bo dùng hai file .espdl của lần chạy 20261213-024608 cùng manifest.json trong models/, kiểm hash theo ptq-224.json hoặc ptq-160.json. Hoặc tự xuất lại theo EDGE.md. Model cũ chỉ dùng kiểm chứng kỹ thuật.

## Việc tiếp theo theo thứ tự

1. **Hardware và AI** xác nhận sensor OV3660, chân UART và hướng ảnh trên bo thật. [Wiring](../../../docs/hardware/wiring.md) ghi S3 TX21/RX47 và DevKit RX16/TX17. Chốt định dạng, ID, thời hạn, xử lý lỗi và tương thích phiên bản. Đề xuất một yêu cầu mỗi lượt, retry cùng eventId, bỏ phản hồi cũ, chỉ điều khiển một lần. Kiểm thử ba nhãn, ngăn đầy, mất phản hồi, trùng ID. DevKit chờ 2 giây rồi thử lại một lần theo thiết kế, phân biệt timeout với mục tiêu phản hồi AI 1 giây.
2. **AI** thử calibration V3 trên 224, đo macro-F1 và recall từng lớp. Nếu vẫn hụt, kiểm clipping, equalization và lỗi theo layer trước khi QAT. Chỉ train student nếu số đo tài nguyên cho thấy cần thiết.
3. **Firmware** chạy test vector ESP-DL, profile RAM và từng lớp, so cùng JPEG giữa Python và S3. Đo từ lúc DevKit gửi yêu cầu tới nhận đủ phản hồi, gồm chờ frame, giải mã, xử lý ảnh, inference và UART. [Mẫu đo](../../data/templates/board-events.csv).
4. **Nhóm tích hợp** thu ảnh cùng khay cho mọi lớp, giữ nguyên ID vật và phiên. Tách khay trống, nhiều vật và vật lạ để đo từ chối. Dùng [mẫu CSV](../../data/templates/real-template.csv). Khóa model và ngưỡng trước 30 vật nghiệm thu mới, đề xuất 10 mỗi lớp. Báo số đúng trên toàn bộ lượt, gồm cả lượt bị từ chối. Kiểm tra cả thao tác servo.
5. **Backend và web** chốt [MQTT](../../../docs/contracts/mqtt.md), chống ghi trùng theo stationId và eventId, hiển thị trạng thái online, mức đầy và kết quả. Kiểm tra phân loại cục bộ khi mạng gián đoạn.
