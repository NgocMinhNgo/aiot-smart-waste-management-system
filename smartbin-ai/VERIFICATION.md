# Kiểm thử bản SmartBin AI v2

Ngày kiểm 01/12/2026, trên Windows với Python 3.14, PyTorch 2.14.1 CPU, torchvision 0.29.1 CPU, Pillow 12.3.0, FastAPI 0.135.2, ONNX 1.20.1 và ONNX Runtime 1.24.3. Hướng dẫn PC dùng bộ wheel CUDA cho Python 3.12. Chưa chạy trên PC RTX 3060.

| Kiểm thử | Kết quả |
|---|---|
| Toàn bộ dữ liệu phát hành | 24.396 JPEG giải mã được ở RGB 320×320. SHA-256 khớp manifest, đường dẫn khớp nguồn và nhãn. Không có bản sao SHA-256 trong tập. |
| Split | Cả ba lớp có mặt trong mỗi tập. Cảnh và mã Probe PackWISE không qua ranh giới. Đã rà dHash và thumbnail RGB cho các cặp qua split trước khi phát hành. |
| Unit test | 4 bài đạt, gồm hợp đồng API, kiểm nhóm vật và hai ca đánh giá holdout. |
| MobileNetV2 và TinyDS | Mỗi kiến trúc chạy một epoch CPU trên tập kiểm đường ống 72 ảnh lấy từ dữ liệu phát hành, 24 ảnh mỗi split. MobileNetV2 chạy ở 224×224 và TinyDS ở 96×96. Hai run có checkpoint. MobileNetV2 ghi được metrics và dự đoán test. |
| Manifest độc lập | CLI chấp nhận ảnh giữ riêng và từ chối ảnh lặp SHA-256 với manifest của checkpoint. Báo cáo lưu dấu vết của cả hai manifest. |
| FastAPI | Nạp checkpoint smoke thành công, kiểm `/health`, `/predict`, JPEG lỗi và các trường hợp đồng. Uvicorn chạy và trả kết quả qua HTTP loopback. |
| ONNX | TinyDS xuất graph batch 1, 96×96. Đối chiếu 12 input với sai số logit tuyệt đối lớn nhất khoảng 3×10⁻⁸. Gói thử có 12 input calibration lấy từ train. |

Checkpoint và số liệu smoke chỉ dùng để kiểm đường ống. Kết quả đánh giá model thực tế cần run đầy đủ trên PC và tập khay thật. Bước tạo .espdl, firmware OV2640, pin map và phép đo trên bo cần môi trường ESP-IDF và bo ESP32-S3.

