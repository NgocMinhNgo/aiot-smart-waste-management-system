# Thử nghiệm ESP32-S3

[Kết quả và kế hoạch](docs/edge/README.md). Chạy từ smartbin-ai bằng Python 3.12 x64. Cần ảnh V2 và checkpoint đúng hash. Dùng môi trường riêng vì ESP-PPQ yêu cầu ONNX dưới 1.20. Không cài requirements-export.txt vào môi trường này.

~~~powershell
py -3.12 -m venv .venvs/smartbin-edge
$edge = "./.venvs/smartbin-edge/Scripts/python.exe"
& $edge -m pip install -r requirements-edge.txt
& $edge -m pip check
& $edge -m smartbin.export --checkpoint runs/baseline-v2-evalfix/best.pt --manifest data/split.csv --root data/images --size 224 --calibration-count 192 --out runs/onnx224
& $edge -m smartbin.espdl_ptq --bundle runs/onnx224 --out runs/int8-224 --count -1
~~~

Dùng --count 300 để thử nhanh trên 100 ảnh mỗi lớp, -1 để đánh giá toàn bộ validation, mặc định 0 chỉ xuất model. Đọc comparison.json và predictions.csv nếu có đánh giá. PPQ dùng working.onnx để tránh ghi đè model.onnx. Với bản 160, thay --size 160 và dùng đường dẫn mới ở cả hai lệnh.

Đối chứng tiếp theo thay --calibration-count 192 bằng --calibration-v3, đổi thư mục xuất và vẫn giữ data/split.csv. Kết quả đã công bố dùng calibration cũ. Chưa đo lại sau khi tích hợp mã vào repo.

## Quy trình kiểm tra chung

1. Từ đầu chọn input vuông tĩnh batch 1 và mạng đơn giản. Ưu tiên MobileNetV2 224, sau đó 160. TinyDS 96 là phương án dự phòng. Đối chiếu op, group/stride/padding và layout trong graph với danh sách runtime. Có thể dùng baseline laptop làm teacher sau khi kiểm trên real_validation.
2. Tạo ONNX tĩnh trên PC bằng lệnh ở cuối trang. Giữ metadata.json và golden gồm ảnh gốc, NCHW float và logits. Dùng representative train trải đủ lớp, vật, phiên, ánh sáng và camera. Khoảng 128–256 ảnh là điểm xuất phát có thể điều chỉnh. Xem calibration.json để kiểm tỷ lệ ảnh khay thật.
3. Tạo môi trường Python 3.12 riêng cho ESP-PPQ. esp-ppq 1.3.15 khai báo Python 3.11–3.12. Script dùng ESP-PPQ CPU, target esp32s3, w8a8. Ghi phiên bản thực của ESP-IDF, ESP-DL, ESP-PPQ và artifact digest. Kiểm tương thích firmware theo release trước khi flash. Đây là nhánh thử nghiệm chưa chạy trên chip.

~~~powershell
py -3.12 -m venv .venv-edge
$edge = ".\.venv-edge\Scripts\python.exe"
$env:PIP_CACHE_DIR = Join-Path $PWD ".cache\pip"
& $edge -m pip install -r requirements-edge.txt
& $edge -m smartbin.espdl_ptq --bundle runs/student-tiny-onnx --out runs/student-tiny-espdl
& $edge -m pip freeze | Set-Content runs/student-tiny-espdl/requirements-resolved.txt
~~~

4. Dùng [ví dụ inference chính thức của Espressif](https://docs.espressif.com/projects/esp-dl/en/latest/tutorials/how_to_run_model.html) trên ESP-IDF cho S3 để load .espdl và chạy embedded test values. Dùng pin map của bo camera thật và xác nhận OV3660. Đọc dtype/shape/exponent/runtime layout của tensor. Decode JPEG, xoay theo orientation đã cam kết, resize bilinear với tỷ lệ giữ nguyên, pad RGB=114, chuyển float theo metadata rồi quantize theo exponent/rounding. Với ảnh firmware, phải so tensor float đầu vào, tensor INT8 và logits đã dequantize với cùng ảnh host. Pillow bilinear khi thu nhỏ dùng lọc chống alias, vì vậy firmware có thể phải mô phỏng thuật toán hoặc thống nhất lại một phép resize rồi train/export lại. Không thay đổi channel/ROI âm thầm.
5. Trên board thử lần lượt model-only rồi camera + inference + UART, chỉ thử Wi-Fi khi dùng fallback. Lấy min free và largest free block ở MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT và MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT. Ghi cả kích thước arena/scratch, partition sử dụng, p50/p95/p99, cold start, số frame lỗi. Chạy 100+ lượt và ghi phiên board/firmware/CPU frequency/PSRAM mode, JPEG size, framebuffer count. Đo capture, decode, resize, Invoke, xử lý nhãn, toàn vòng riêng. Giữ test trên camera thật cho đến khi các ngưỡng và variant đã khóa.
6. Chốt cổng go/no-go với integration. Mẫu cần điền trước khi mở test: min macro-F1 ___, min recall từng lớp ___, max sai vào recyclable ___, max false accept ảnh ngoài phạm vi ___, max sụt INT8 so FP32 ___ điểm, max p95 capture→prediction ___ ms, SRAM/PSRAM/flash dự phòng ___ byte. Nếu không đạt, giữ laptop. Thử input nhỏ hơn, graph ít channel hoặc MCU-native theo nguyên nhân. PTQ tụt điểm thì kiểm parity/calibration trước khi cân nhắc QAT. Lưu benchmark board bằng CSV trong runs/, dựa vào [mẫu ghi số đo](data/templates/edge-benchmark-template.csv).
7. Đường thay thế TFLite Micro: thử LiteRT Torch trong môi trường converter riêng hoặc dựng lại graph Keras kiểm parity FP32. Kiểm full-int8 input/output, liệt kê toàn bộ op và phiên bản, kiểm không fallback Flex, đăng ký trong MicroMutableOpResolver. Build esp-tflite-micro với ESP-NN, đo arena và peak heap thực tế. Phép chuẩn hóa từ metadata phải tương ứng hợp đồng quantize của TFLite, vốn không dùng chung scale/rounding của ESP-DL.

[ESP-DL runtime](https://github.com/espressif/esp-dl), [ESP-PPQ tutorial](https://docs.espressif.com/projects/esp-dl/en/latest/tutorials/how_to_quantize_model.html), [ESP-IDF heap](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/system/mem_alloc.html), [TFLite Micro cho ESP](https://github.com/espressif/esp-tflite-micro), [ESP-NN](https://github.com/espressif/esp-nn).


## Train student và xuất ONNX trên PC

~~~powershell
$py = ".\.venvs\smartbin\Scripts\python.exe"
& $py -m smartbin.train --config configs/student-tiny.json --root data/images --manifest data/split.csv --out runs/student-tiny-v2 --device cuda
& $py -m pip install -r requirements-export.txt
& $py -m smartbin.export --checkpoint runs/student-tiny-v2/best.pt --root data/images --manifest data/split.csv --calibration-count 192 --out runs/student-tiny-onnx
~~~

Để thử distillation, dùng một run mới và thêm `--teacher runs/baseline-v2-evalfix/best.pt --alpha 0.5 --temperature 3` vào lệnh train student. Cả hai checkpoint dùng chung manifest công khai trong thí nghiệm này. Bắt đầu bằng thử student không teacher để có kết quả đối chiếu.
