# Web SmartBin

[Hệ thống](../README.md) · [Backend và API](../backend/README.md)

Bảng theo dõi trạm viết bằng React (Vite): trạng thái trực tuyến, mức đầy ba ngăn, số lượt và các lượt gần đây. Trang tự cập nhật qua `/api/stream`.

Mỗi ngăn là một chiếc thùng có khuôn mặt (vẽ bằng SVG, không dùng ảnh hay emoji). Nước trong thùng là mức đầy; khuôn mặt đổi theo mức: vui dưới 50 %, bình thường tới 75 %, lo lắng tới ngưỡng đầy, và phồng má kèm bong bóng "Đầy" khi ngăn đầy. Thùng ngủ khi trạm mất kết nối hoặc cảm biến chưa có số đo. Chỉ trạng thái "Đầy" là có nghĩa nghiệp vụ, lấy đúng ngưỡng của trạm; các biểu cảm còn lại chỉ để trang trí.

## Chạy khi phát triển

Cần Node.js 20.19 trở lên và backend đang chạy ở cổng 3000.

~~~powershell
Set-Location web
npm install
npm run dev
~~~

Mở http://localhost:5173. Vite chuyển tiếp `/api` sang backend; đổi địa chỉ bằng biến `BACKEND_URL`.

## Build và test

~~~powershell
npm test         # 22 test, chạy trang với backend giả
npm run build    # ra thư mục dist/
~~~

Sau khi build, backend chạy ngoài Docker sẽ tự phục vụ `web/dist` tại http://localhost:3000. Docker Compose build trang trong image `web` và phục vụ bằng nginx (`nginx.conf`), kèm Content-Security-Policy chỉ cho phép tài nguyên cùng origin.

## Mã nguồn

| File | Việc |
|---|---|
| `src/App.jsx` | Tải dữ liệu, nghe luồng trực tiếp, bố cục trang |
| `src/Bins.jsx`, `src/BinBuddy.jsx` | Ba chiếc thùng: mức đầy, biểu cảm, phụ kiện trên nắp (mầm cây, mũi tên vòng, nút túi) để phân biệt không chỉ bằng màu |
| `src/Summary.jsx`, `src/Events.jsx` | Số lượt theo khoảng thời gian, danh sách lượt |
| `src/FillChart.jsx`, `src/chart.js` | Biểu đồ lịch sử mức đầy: đường bậc thang cho từng ngăn, vạch ngưỡng đầy, rê chuột hoặc dùng phím mũi tên để đọc số, nút "Bảng" để xem dạng bảng |
| `src/Login.jsx` | Màn hình mật khẩu, chỉ hiện khi backend đặt `DASHBOARD_PASSWORD` |
| `src/api.js`, `src/lib.js` | Gọi API, tên nhãn và định dạng |
| `src/styles.css` | Toàn bộ giao diện và chuyển động; luôn dùng tông sáng, và tắt chuyển động khi người dùng yêu cầu |

Ba nút khoảng thời gian (24 giờ, 7 ngày, 30 ngày) áp dụng cho cả số lượt và biểu đồ. Biểu đồ vẽ bậc thang vì trạm chỉ báo mức đầy khi nó đổi đủ nhiều: giữa hai lần báo, mức được coi là giữ nguyên.

Danh sách lượt hiện 50 dòng mới nhất. Nút "Xem thêm" chỉ hiện khi còn lượt cũ hơn; mỗi lần bấm thêm 50 dòng, tối đa 1000, và lượt mới vẫn tự chèn lên đầu. Đổi bộ lọc hoặc đổi trạm thì danh sách quay về 50 dòng.

Di chuột lên một dòng để xem mã lượt (`eventId`). Dấu `~` sau giờ nghĩa là giờ backend nhận, dùng khi đồng hồ trạm chưa đồng bộ.

Phông chữ Nunito được đóng gói cùng trang (`@fontsource-variable/nunito`), không tải từ mạng ngoài.

## Logo

Linh vật là một chiếc thùng trắng có mầm cây, trên nền xanh bạc hà. File gốc là SVG trong `public/`:

| File | Dùng ở đâu |
|---|---|
| `public/logo.svg` | Đầu trang, và mọi chỗ cần logo cỡ lớn |
| `public/favicon.svg` | Biểu tượng tab trình duyệt; bản lược nét để còn đọc được ở 16 px |
| `public/favicon-32.png`, `public/apple-touch-icon.png` | Dự phòng cho trình duyệt không nhận SVG và cho màn hình chính của điện thoại |
| `public/icon-512.png` | Bản PNG 512 px để chèn vào slide, tài liệu |

Ba file PNG được xuất từ hai file SVG bằng `@resvg/resvg-js`. Khi sửa SVG, xuất lại PNG cho khớp.
