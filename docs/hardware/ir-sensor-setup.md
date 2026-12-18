# Hướng dẫn lắp đặt & cấu hình cảm biến hồng ngoại (IR) với ESP32

Tài liệu này ghi lại quy trình lắp đặt, hiệu chỉnh và xử lý sự cố cho module **cảm biến vật cản hồng ngoại (IR)** dùng để phát hiện đồ vật đặt vào trong hệ thống thùng rác thông minh AIoT.

## 1. Phần cứng sử dụng

* **Vi điều khiển:** ESP32 DevKit V1 (module ESP32-WROOM-32, ISM 2.4G 802.11/b/g/n).
* **Cảm biến:** Module cảm biến vật cản hồng ngoại IR 3 chân (`VCC`, `GND`, `OUT`), sử dụng IC so sánh LM393.
* **Linh kiện chia áp (khi chạy nguồn 5V):**
  * **3 điện trở $10\,\text{k}\Omega$**: dùng 1 con làm **$R_1$ ($10\,\text{k}\Omega$)**, và **mắc nối tiếp 2 con còn lại** (nối đầu con này vào đuôi con kia) để tạo thành **$R_2$ ($20\,\text{k}\Omega$)**.
  * *Phương án thay thế:* 1 con Diode `1N4148` hoặc `1N4007`.
* **Phụ kiện:** Breadboard, dây cắm jumper, cáp USB, tua-vít nhỏ chỉnh biến trở, đồng hồ vạn năng DT-830B.

## 2. Sơ đồ đấu dây (Nguồn 5V + Cầu chia áp an toàn 3.3V)

> **Tại sao dùng 5V thay vì 3.3V?**
> Khi cấp `3.3V`, mắt phát hồng ngoại sáng yếu khiến tầm phát hiện tối đa chỉ đạt khoảng **6 cm**. Cấp nguồn `5V` (`VIN`) giúp tăng khoảng cách nhận diện lên **15–25 cm**, nhưng **bắt buộc** phải có cầu chia áp trên chân `OUT` để hạ mức logic từ 5V xuống khoảng `3.3V`, tránh làm hỏng chân GPIO của ESP32.

### Bảng nối dây chi tiết

| Vị trí đấu | Nối với | Ghi chú |
| :--- | :--- | :--- |
| **`VCC`** (Cảm biến IR) | **`VIN`** (5V) trên ESP32 | Cấp nguồn 5V để tăng tầm bắt |
| **`GND`** (Cảm biến IR) | **`GND`** trên ESP32 | Nối mass chung |
| **`OUT`** (Cảm biến IR) | 1 đầu của **$R_1$ ($10\,\text{k}\Omega$)** | **Không** cắm trực tiếp vào ESP32 |
| **Điểm giữa** (đầu còn lại của $R_1$) | Nối chung với 1 đầu của cụm **$R_2$** (2 con $10\,\text{k}\Omega$ nối tiếp) và chân **`D32`** trên ESP32 | Điện áp tín hiệu an toàn `~3.3V` |
| **Điểm nối tiếp của $R_2$** | Chân thứ 2 của con $10\,\text{k}\Omega$ thứ hai nối với chân thứ 1 của con $10\,\text{k}\Omega$ thứ ba | Cắm chung vào 1 hàng lỗ trống trên breadboard |
| **Đầu cuối cùng của $R_2$** | **`GND`** trên ESP32 | Chân còn lại của con $10\,\text{k}\Omega$ thứ ba nối về `GND` |

### Lưu ý về chân GPIO đã chọn (`D32`)

* **Chân đang dùng:** **`D32` (GPIO 32)** — đây là chân an toàn trên ESP32, hỗ trợ điện trở kéo lên nội bộ (`INPUT_PULLUP`) và thuộc bộ `ADC1` nên vẫn đọc tốt tín hiệu Analog khi bật Wi-Fi nếu sau này cần nâng cấp.
* **Các chân nên tránh:** `D0`, `D2`, `D12`, `D15` (chân strapping ảnh hưởng lúc boot/nạp code) và `D6`–`D11` (chân bộ nhớ Flash).

## 3. Hiệu chỉnh phần cứng & Test trực tiếp

1. **Căn chỉnh mắt LED:** Nắn nhẹ 2 bóng LED hồng ngoại (1 trắng trong, 1 đen) hướng thẳng song song về phía vùng đặt đồ. Có thể quấn băng dính đen quanh thân bóng đen để chắn nhiễu sáng từ môi trường.
2. **Kiểm tra đèn báo:**
   * Đèn **`PWR`** (đỏ): Sáng liên tục khi có nguồn.
   * Đèn **`OUT`** (xanh lá): Sáng khi có vật cản, tắt hẳn khi không có vật.
3. **Chỉnh biến trở màu xanh:**
   * Khi phía trước trống, xoay biến trở cùng chiều kim đồng hồ cho đến khi đèn `OUT` tự bật sáng.
   * Xoay ngược lại thật chậm cho đến khi đèn `OUT` **vừa tắt hẳn** thì dừng lại. Đây là điểm có khoảng cách bắt xa nhất mà không bị báo ảo.
4. **Cấu hình logic đầu vào:** Cảm biến hoạt động ở chế độ **Active LOW** (có đồ = mức `0`/`LOW`, không có đồ = mức `1`/`HIGH`). Khi cấu hình chân `D32` trên ESP32, cần bật điện trở kéo lên nội bộ (`INPUT_PULLUP`).

## 4. Khắc phục sự cố đã gặp

| Hiện tượng | Nguyên nhân | Cách khắc phục |
| :--- | :--- | :--- |
| **Tầm bắt chỉ được tối đa ~6 cm** | Cấp nguồn `3.3V` làm mắt phát hồng ngoại yếu. | Chuyển `VCC` sang `VIN` (5V) và lắp cầu chia áp $10\,\text{k}\Omega + 20\,\text{k}\Omega$ (2 con $10\,\text{k}\Omega$ nối tiếp) cho chân `OUT`. |
| **Đèn `OUT` sáng mờ, báo có vật liên tục** | Dùng cầu chia áp giá trị quá nhỏ ($1\,\text{k}\Omega + 2\,\text{k}\Omega$) kéo tụt áp qua điện trở nội của cảm biến. | Đổi sang cặp điện trở lớn hơn ($10\,\text{k}\Omega + 20\,\text{k}\Omega$) và bật kéo lên nội bộ (`INPUT_PULLUP`) cho chân `D32`. |
| **Serial Monitor không hiện thông báo** | Sai tốc độ baud hoặc ESP32 chưa reset sau khi mở monitor. | Chỉnh Serial Monitor về **`115200 baud`** và nhấn nút **`EN`/`RST`** trên mạch. |
| **Đứng ở dòng `Connecting...` khi nạp** | ESP32 chưa tự vào chế độ nạp (Flash mode). | Nhấn giữ nút **`BOOT`** trên mạch khoảng 2 giây rồi thả ra. |

## 5. Mẹo kiểm tra bằng đồng hồ DT-830B

### Đo kiểm điện trở
1. Ngắt hoàn toàn điện trước khi đo. Cắm **que đen** vào lỗ `COM`, **que đỏ** vào lỗ `VΩmA`.
2. Xoay núm vặn về thang **`20K`** (hoặc `200K`) trong vùng **$\Omega$**.
3. Chạm 2 que đo vào 2 chân điện trở (không chạm tay vào cả 2 chân cùng lúc):
   * Ở thang `200K`: hiển thị **`09.8`** (hoặc `098` có dấu chấm nhỏ) $\rightarrow$ điện trở **$10\,\text{k}\Omega$** (sai số $\pm 5\%$).
   * Ở thang `20K`: hiển thị khoảng **`9.80`** đến **`10.20`** $\rightarrow$ chắc chắn là **$10\,\text{k}\Omega$**.
4. Vặn núm về **`OFF`** sau khi đo xong.

### Đo kiểm điện áp đầu ra tại `D32`
1. Vặn núm đồng hồ sang thang **`20` phía `DCV`**.
2. Đặt que đen vào **`GND`**, que đỏ chạm vào chân **`D32`**:
   * Khi **không có vật**: điện áp khoảng `2.6V – 3.3V` (mức `HIGH`).
   * Khi **có vật**: đèn `OUT` sáng rõ và điện áp tụt xuống dưới `0.8V` (mức `LOW`).
