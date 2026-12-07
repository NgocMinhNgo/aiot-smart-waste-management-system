# Quy tắc gán nhãn tại điểm đặt

Đội triển khai xác nhận với người phụ trách thu gom trước khi chốt taxonomy. Ghi phiên bản, ngày, địa điểm, người duyệt và các mục được nhận. Các ví dụ dưới đây minh họa một chính sách thử nghiệm.

| item_type | tình trạng | label gợi ý | xác nhận trước khi dùng |
|---|---|---|---|
| banana | vỏ hoặc phần ăn còn thừa | organic | điểm đặt nhận rác thức ăn |
| PET_bottle | rỗng và sạch | recyclable | điểm đặt nhận PET |
| plastic_takeaway_box | sạch | recyclable | đúng loại nhựa được nhận |
| plastic_takeaway_box | còn nhiều dầu/mỡ/thức ăn | non_recyclable | điểm đặt từ chối hộp bẩn |
| coated_paper_cup | lớp phủ nhựa khó tách | non_recyclable | điểm đặt không nhận ly phủ nhựa |
| tissue | đã dùng | non_recyclable | khảo sát điểm đặt |
| leaf | lá khô | organic | điểm đặt nhận rác vườn |
| glass_unknown | mảnh vỡ hoặc không rõ vật | loại khỏi pipeline thường | xử lý theo quy định an toàn địa điểm |

Dùng source_label để giữ nhãn/cụm vật liệu gốc, item_type để mô tả vật nếu biết, label cho một trong ba đích, reason ghi tình trạng và lý do. Tên vật có thể để trống nếu chỉ nhận ra vật liệu. Nhãn được gán theo vật và ngữ cảnh. Chụp lại cùng vật vẫn giữ cùng object_id. Các khay trống, nhiều vật, tay và vật không xác định dùng làm tập thử reject ngoài manifest ba lớp. Nếu cần hiển thị tên vật sau này, dùng danh mục có giới hạn và đo riêng độ đúng của item_type lẫn route; có thể thêm head phụ với mask cho ảnh thiếu nhãn tên vật. Nếu cần nhận biết vật bất kỳ, phải giải một bài toán rộng hơn và có tập kiểm cho vật chưa từng gặp.
