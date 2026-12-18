# SmartBin AI

[Bàn giao, dữ liệu và kết quả INT8](docs/edge/README.md) · [Hệ thống](../README.md)

Phân loại ảnh RGB thành `organic`, `recyclable` hoặc `non_recyclable`. Baseline hiện tại dùng MobileNetV2, ảnh đầu vào 224×224 và checkpoint tốt nhất ở epoch 9. Trên 3.651 ảnh test, accuracy đạt **97,45%**, macro-F1 **97,29%**. Có 9 trong 582 ảnh tồn dư bị phân sang tái chế. [Kết quả, cấu hình và dự đoán từng ảnh](docs/baselines/baseline-v2-evalfix/metrics.json)

## Dữ liệu và checkpoint

- Đặt bộ ảnh baseline tại `data/images/`, giữ cấu trúc thư mục theo nguồn và nhãn. `data/split.csv` là manifest dùng cho checkpoint hiện tại.
- Thu ảnh khay bằng camera của trạm với `python -m smartbin.collect`, hoặc chép ảnh tự chụp vào `data/tray/images/`. Đặt tên thư mục theo phiên và vật, ví dụ `data/tray/images/day01/b001/01.jpg`. [Gán nhãn và đánh giá ảnh khay](data/README.md#bổ-sung-và-kiểm-thử-ảnh-khay-thật)
- [models/best.pt](models/README.md) đã có sẵn. Chạy API bằng CPU không cần ảnh train hoặc tải trọng số ImageNet.

## Cài và chạy

Mở PowerShell trong thư mục `smartbin-ai/`. Dùng Python 3.12 x64. Dòng cài PyTorch bên dưới dùng cho PC RTX 3060. Trên laptop chạy API, dùng index `https://download.pytorch.org/whl/cpu`.

~~~powershell
py -3.12 -m venv .venvs/smartbin
$py = ".\.venvs\smartbin\Scripts\python.exe"
& $py -m pip install torch==2.10.0 torchvision==0.25.0 --index-url https://download.pytorch.org/whl/cu128
& $py -m pip install -r requirements.txt
& $py -m unittest discover -s tests -v
~~~

### Train và test trên GPU

Chọn một thư mục `--out` mới nếu thư mục trong ví dụ đã có.

~~~powershell
$env:TORCH_HOME = Join-Path $PWD ".cache\torch"
& $py -m smartbin.train --config configs/baseline.json --root data/images --manifest data/split.csv --out runs/baseline-v2-evalfix --device cuda
& $py -m smartbin.evaluate --checkpoint runs/baseline-v2-evalfix/best.pt --root data/images --manifest data/split.csv --split test --out runs/baseline-v2-evalfix-test --device cuda
~~~

### Chạy API trên laptop

~~~powershell
$env:SMARTBIN_CHECKPOINT = (Resolve-Path "models/best.pt").Path
& $py -m smartbin.check_bundle
& $py -m uvicorn smartbin.service:app_from_env --factory --host 127.0.0.1 --port 8000
~~~

API chỉ nghe trên máy này. Để bo camera gửi ảnh qua Wi-Fi (phương án B), thêm `--host 0.0.0.0`, hoặc chạy `start-api.ps1 -BindHost 0.0.0.0`, và mở cổng trên tường lửa.

Gửi JPEG thô đến `POST /predict?eventId=evt-001` với `Content-Type: image/jpeg`. API trả `label`, `confidence`, `eventId` và `modelVersion`. [Hướng dẫn thử nghiệm export cho ESP32-S3](EDGE.md)
