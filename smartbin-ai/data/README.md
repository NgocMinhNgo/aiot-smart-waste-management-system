# Dữ liệu SmartBin AI v2

Train đọc `split.csv` với thư mục gốc `images/`. Thư mục ảnh có dạng `images/<tên bộ dữ liệu>/<nhãn>/*.jpg`. Mỗi nguồn có `SOURCE.md` ghi tác giả, bối cảnh chụp, liên kết và giấy phép hoặc tình trạng xác minh. Manifest giữ nhãn gốc, vật thể nếu có, tài sản gốc, ngăn SmartBin, lý do chọn, chất lượng nhãn, nhóm, split và SHA-256. Ảnh là JPEG RGB 320×320, giữ tỷ lệ và đệm xám. Các phiên bản cũ, archive gốc, ảnh bị loại và cache tải nằm trong thư mục làm việc nguồn.

- **Food Waste Dataset** gồm ảnh đĩa còn thức ăn sau bữa ăn, do HPI thu trong thí nghiệm.
- **Fruits-360** gồm rau, quả và hạt nguyên trên nền trắng, chụp nhiều góc. Giữ 150 ảnh để nguồn này có vai trò bổ sung.
- **IURWDD** có ảnh rác trong nhà và ngoài môi trường ở Tây Bengal. Các crop được dùng gồm xốp, vải, cao su, vỉ thuốc và túi nhựa.
- **PackWISE** có bao bì đã sử dụng trên băng chuyền nhà máy. Các crop gồm màng, túi, xốp, khăn, vỉ, tuýp và lưới bao gói.
- **RealWaste** có rác thu từ khu tiếp nhận, gồm thực phẩm, cây lá, đồ biến dạng/bẩn và rác hỗn hợp.
- **TACO** có vật ngoài đường, bãi biển và cây cỏ, đôi khi vò hoặc che khuất. Giữ URL và cờ giấy phép từng ảnh từ nguồn.
- **TrashNet** thường chụp một vật trên nền bảng trắng, có bao bì đã dùng và đồ bị vò.
- **Waste Classification Data v2** tổng hợp ảnh O/R trên nhiều nền. Chỉ dùng phần O/R đã rà theo dải. N gốc có nhiều chai nhựa, kể cả chai bóp dẹp, nên giữ ngoài bộ train.

Nhãn `weak_source` là nhãn suy từ chú thích nguồn và chính sách pilot. `pilot_policy` là ảnh đã rà hoặc thuộc nhóm cụ thể theo quy tắc pilot. Hãy báo riêng hai nhóm khi diễn giải kết quả. Tập công khai có thể còn nhãn nhiễu và nền khác camera của SmartBin. Gói này dùng nội bộ, cần đối chiếu quyền từng ảnh và đủ attribution trước khi công bố dữ liệu nguồn có giấy phép chưa xác minh.

## Chia tập

Mục tiêu cho mỗi nguồn là 70/15/15. Bộ v2 giữ split của các nguồn khác từ ready-v4 và chia lại PackWISE theo mã mẫu `Probe`. Giữ toàn bộ crop một cảnh và mọi lần xuất hiện của cùng mã ở cùng tập, áp dụng cả khi mã trùng giữa các luồng. Loại các cảnh cắt qua ranh giới, chừa khoảng đệm và rà lại các cặp ảnh gần trùng bằng dHash và thumbnail RGB. Kết quả là chia theo các dải của băng chuyền. Có thể còn vật giống nhau mà tên file và kiểm gần trùng chưa nhận ra.

`summary.json` liệt kê số ảnh theo nguồn, tập, nhãn cùng SHA-256 manifest.

### Thống kê bản phát hành

| Nhãn | Train | Validation | Test | Tổng |
|---|---:|---:|---:|---:|
| organic | 8236 | 1764 | 1759 | 11759 |
| recyclable | 6120 | 1312 | 1310 | 8742 |
| non_recyclable | 2750 | 563 | 582 | 3895 |

| Nguồn | Train | Validation | Test | Tổng |
|---|---:|---:|---:|---:|
| Food Waste Dataset | 66 | 18 | 12 | 96 |
| Fruits-360 | 110 | 20 | 20 | 150 |
| Indian Urban and Rural Waste Detection Dataset | 599 | 124 | 126 | 849 |
| PackWISE | 1677 | 337 | 355 | 2369 |
| RealWaste | 2741 | 587 | 587 | 3915 |
| TACO | 108 | 23 | 23 | 154 |
| TrashNet | 1750 | 375 | 374 | 2499 |
| Waste Classification Data v2 | 10055 | 2155 | 2154 | 14364 |

Tổng 24.396 ảnh. Nhóm tồn dư đạt 70,6% / 14,5% / 14,9%. PackWISE giữ 2.369 crop và bỏ 222 crop ở 32 cảnh. Số lượng của nguồn nhỏ có thể lệch tỷ lệ khi giữ nguyên nhóm chụp.

## Bổ sung và kiểm thử ảnh khay thật

Chụp mỗi lượt một vật, vài góc và ít nhất hai điều kiện sáng. Ưu tiên vật khác nhau và các cặp dễ nhầm. Chép ảnh vào `data/tray/images/` và chia thư mục theo phiên và vật, ví dụ `data/tray/images/day01/b001/01.jpg`. Chép [mẫu duyệt](templates/review-template.csv) ra `data/tray/review.csv`, điền đường dẫn tính từ `data/tray` (ví dụ `images/day01/b001/01.jpg`), `source=tray`, ID vật, ID phiên, quyết định và lý do. Dùng bucket `dev`, `real_validation` hoặc `real_test`, giữ cùng vật ở một bucket. Với vật ngoài phạm vi hoặc nhiều vật, giữ một tập kiểm reject riêng.

~~~powershell
$py = ".\.venvs\smartbin\Scripts\python.exe"
& $py -m smartbin.data --root data/tray near data/tray/review.csv --out data/tray/near.csv
# Duyệt từng cặp gần trùng trong near.csv, ghi decision theo mẫu.
& $py -m smartbin.data --root data/tray split data/tray/review.csv --near-review data/tray/near.csv --seed 42 --out data/tray/split.csv
& $py -m smartbin.evaluate --checkpoint models/best.pt --root data/tray --manifest data/tray/split.csv --training-manifest data/split.csv --split real_validation --sweep --out runs/tray-validation
# Thay 0.80 bằng ngưỡng đã chốt từ real_validation.
& $py -m smartbin.evaluate --checkpoint models/best.pt --root data/tray --manifest data/tray/split.csv --training-manifest data/split.csv --split real_test --threshold 0.80 --out runs/tray-test
~~~

### Thu ảnh bằng chính camera của trạm

Nạp bản `capture` vào bo camera ([hướng dẫn](../../firmware/README.md#bo-camera-thu-ảnh-khay-bản-capture-trong-camera)), đọc địa chỉ của bo trong log, đặt một vật lên khay rồi chạy:

~~~powershell
$py = ".\.venvs\smartbin\Scripts\python.exe"
& $py -m smartbin.collect --board http://192.168.1.50 --session day01 --object b001 --suggest recyclable --bucket dev --item-type PET_bottle
~~~

Mỗi lần nhấn Enter là một ảnh; xoay vật hoặc đổi đèn giữa các lần. Lệnh lưu ảnh vào `data/tray/images/<phiên>/<vật>/NN.jpg` và thêm một dòng vào `data/tray/review.csv` với nhãn gợi ý. Người duyệt vẫn phải tự điền `decision`, `label`, `reason`; lệnh `split` từ chối sổ còn dòng chưa duyệt. Lệnh dừng ngay nếu cùng một vật hoặc cùng một phiên bị đưa sang bucket khác, hoặc một vật đổi nhãn gợi ý. Nếu bo có token thì lệnh đọc `CAPTURE_TOKEN` từ `.env` ở gốc repo.

### Tập reject

Khay trống, nhiều vật, bàn tay và vật ngoài phạm vi đi vào tập reject, không vào sổ ba nhãn:

~~~powershell
& $py -m smartbin.collect --board http://192.168.1.50 --session val01 --bucket real_validation --reject empty --note "khay trống, đèn bật"
~~~

Ảnh nằm ở `data/tray/reject/<phiên>/<loại>/`, danh sách ở `data/tray/reject.csv` ([mẫu](templates/reject-template.csv)); `--reject` nhận `empty`, `multiple`, `hand`, `unknown`. Ảnh reject cũng cần `--bucket`, và một phiên chỉ thuộc một bucket ở cả hai sổ.

Model không có lớp nào cho các ảnh này. Trạm chỉ từ chối được chúng nhờ ngưỡng tin cậy: câu trả lời dưới ngưỡng thành `no_label`. Lệnh dưới đây cho biết ở mỗi ngưỡng có bao nhiêu ảnh reject bị từ chối, và những ảnh lọt qua sẽ rơi vào ngăn nào:

~~~powershell
& $py -m smartbin.reject --checkpoint models/best.pt --root data/tray --sheet data/tray/reject.csv --training-manifest data/split.csv --split real_validation --sweep --out runs/tray-reject-validation
# Thay 0.80 bằng ngưỡng đã chốt từ real_validation.
& $py -m smartbin.reject --checkpoint models/best.pt --root data/tray --sheet data/tray/reject.csv --training-manifest data/split.csv --split real_test --threshold 0.80 --out runs/tray-reject-test
~~~

Đọc kết quả cạnh bảng `threshold_sweep` của `smartbin.evaluate` trên cùng bucket: ngưỡng cao hơn từ chối nhiều ảnh reject hơn, nhưng cũng từ chối nhiều vật thật hơn. Chọn ngưỡng trên `real_validation`; `--sweep` không chạy trên `real_test`. Lệnh từ chối ảnh đã có trong manifest huấn luyện và phiên đã dùng để huấn luyện. Kết quả là của model trên PC; bản INT8 trên chip cho độ tin cậy hơi khác, nên ngưỡng cần thử lại trên bo.

Bucket dev nếu có cần đủ ba nhãn. Manifest huấn luyện ghi trong checkpoint được dùng để phát hiện ảnh trùng SHA-256 và ID vật/phiên trùng tên nguồn khi đánh giá bằng manifest độc lập. Chỉ mở kết quả real_test sau khi chốt cấu hình model và ngưỡng theo real_validation.
