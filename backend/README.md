# Backend SmartBin

[Hệ thống](../README.md) · [Hợp đồng MQTT](../docs/contracts/mqtt.md) · [Web](../web/README.md)

Dịch vụ Node.js (Express) nghe ba topic MQTT của trạm, lưu vào MongoDB và cung cấp REST API cùng luồng cập nhật trực tiếp cho web. Backend chỉ đọc từ trạm, không gửi lệnh xuống trạm.

## Chạy

Cách nhanh nhất là Docker Compose ở gốc repo (xem [README gốc](../README.md)). Chạy riêng để phát triển, cần Node.js 20.19 trở lên:

~~~powershell
Set-Location backend
npm install
npm test
$env:STORE = "memory"; npm start      # không cần MongoDB, mất dữ liệu khi tắt
npm run simulate -- --station sb-01   # một trạm giả gửi dữ liệu, ở cửa sổ khác
~~~

Mở http://localhost:3000. Khi chạy ngoài Docker, backend tự phục vụ bản build của web ở `../web/dist` (chạy `npm run build` trong `web/` trước).

| Biến môi trường | Mặc định | Ý nghĩa |
|---|---|---|
| `BACKEND_PORT` | 3000 | Cổng HTTP |
| `STORE` | `mongo` | `memory` để chạy thử không cần cơ sở dữ liệu |
| `MONGODB_URI`, `MONGODB_DB` | `mongodb://127.0.0.1:27017`, `smartbin` | Kết nối MongoDB |
| `MQTT_URL` | `mqtt://127.0.0.1:1883` | Broker |
| `MQTT_USERNAME`, `MQTT_PASSWORD` | trống | Tài khoản broker nếu có |
| `MQTT_CLIENT_ID` | `smartbin-backend` | Giữ cố định: broker dựa vào đó để giữ hàng đợi khi backend tắt |
| `WEB_ROOT` | `../web/dist` | Thư mục web đã build; để trống nếu nginx phục vụ |
| `CORS_ORIGIN` | trống | Chỉ cần khi web chạy ở origin khác |
| `DASHBOARD_PASSWORD` | trống | Mật khẩu của bảng theo dõi. Để trống thì API mở cho mọi người vào được cổng web |
| `SESSION_SECRET` | ngẫu nhiên mỗi lần chạy | Đặt cố định nếu muốn giữ phiên đăng nhập qua các lần khởi động lại |
| `MONGODB_USER`, `MONGODB_PASSWORD` | trống | Tài khoản MongoDB, đặt cả hai hoặc không đặt |
| `RETENTION_DAYS` | trống (giữ mãi) | Số ngày giữ lượt phân loại và lịch sử mức đầy, từ 30 trở lên. Xem [Xóa dữ liệu cũ](#xóa-dữ-liệu-cũ) |

## Xử lý theo hợp đồng

- **Chống ghi trùng.** `events` có chỉ mục duy nhất trên (`stationId`, `eventId`). Bản tin lặp do QoS 1 hoặc do trạm gửi lại bộ đệm bị bỏ qua và được đếm trong `/api/health`.
- **Thời gian.** Có `ts` hợp lý thì dùng giờ của trạm, ghi `tsSource: "station"`. Thiếu `ts`, hoặc `ts` trước năm 2024 hay vượt quá hiện tại một ngày, thì dùng giờ nhận và ghi `tsSource: "backend"`.
- **Xác nhận sau khi lưu.** Backend chỉ gửi PUBACK khi đã ghi xong. Nếu ghi lỗi nó thử lại 5 lần rồi ngắt kết nối để broker gửi lại.
- **Backend tắt.** Phiên MQTT là phiên bền (`clean: false`), nên broker giữ các bản tin QoS 1 và giao lại khi backend chạy lại.
- **Bản tin sai định dạng** bị bỏ, được ghi log và đếm, không làm dừng các bản tin sau.
- **Ngăn đầy** từ 90 %, cùng ngưỡng với trạm.

## API

Tất cả là `GET`, trả JSON.

| Đường dẫn | Trả về |
|---|---|
| `/api/health` | Trạng thái cơ sở dữ liệu, MQTT và các bộ đếm |
| `/api/stations` | Mọi trạm: `online`, `fill`, `full`, `lastSeenAt` |
| `/api/stations/{id}` | Một trạm |
| `/api/stations/{id}/events` | Các lượt, mới nhất trước. `limit` 1–1000 (mặc định 50), `before` (ISO 8601), `outcome`, `label` |
| `/api/stations/{id}/stats` | Số lượt theo kết quả, nhãn, lý do trong `days` ngày (1–90, mặc định 7) |
| `/api/stations/{id}/fill` | Lịch sử mức đầy trong `hours` giờ (mặc định 24, tối đa 720), cũ trước. Dòng đầu có thể là số đo ngay trước khoảng đó, để biểu đồ biết mức ở mép trái |
| `/api/events` | Các lượt của mọi trạm, cùng bộ lọc |
| `/api/stream` | Server-sent events: `event` khi có lượt mới, `station` khi trạng thái hoặc mức đầy đổi |

Tham số sai trả 400, trạm chưa từng thấy trả 404.

## Xóa dữ liệu cũ

Mặc định backend giữ mọi lượt phân loại và mọi số đo mức đầy. Đặt `RETENTION_DAYS` (từ 30 đến 3650) thì mỗi bản ghi bị xóa sau chừng đó ngày kể từ lúc backend nhận nó. Tính theo giờ backend nhận, không theo đồng hồ của trạm, nên một lượt gửi trễ hoặc một trạm sai giờ không bị xóa sớm.

- **Xóa là xóa hẳn.** Lần đầu đặt biến này, MongoDB bắt đầu xóa mọi bản ghi cũ hơn số ngày đó trong khoảng một phút. Sao lưu trước nếu còn cần.
- **Trạm và mức đầy mới nhất của nó luôn được giữ**, kể cả khi mọi lượt của trạm đã hết hạn.
- **Tối thiểu 30 ngày**, vì khoảng dài nhất trên bảng theo dõi là 30 ngày. `stats?days=` nhận tới 90: nếu giữ ít hơn 90 ngày thì số liệu chỉ tính trên phần còn lưu.
- **Đổi hoặc bỏ biến này rồi khởi động lại là đủ.** Backend tự cập nhật hoặc gỡ chỉ mục TTL tên `retention` trên hai collection `events` và `fills`. Giá trị đang dùng có trong `/api/health` (`retentionDays`, 0 là giữ mãi).
- Với `STORE=memory`, quy tắc giống hệt, áp dụng mỗi khi có tin mới tới.

## Đăng nhập

Mặc định API mở. Đặt `DASHBOARD_PASSWORD` thì mọi đường dẫn `/api/...` cần phiên đăng nhập, trừ ba đường dẫn dưới đây và `/api/health` (chỉ trả `status` cho người chưa đăng nhập, để Docker kiểm tra được).

| Đường dẫn | Việc |
|---|---|
| `GET /api/session` | `{ required, authenticated }`: có cần mật khẩu không, đã đăng nhập chưa |
| `POST /api/login` | Thân JSON `{ "password": "..." }`. Đúng: 204 kèm cookie. Sai: 401. Sai 8 lần trong 5 phút từ một địa chỉ: 429 |
| `POST /api/logout` | Xóa cookie |

Phiên nằm trong cookie `HttpOnly`, `SameSite=Strict`, có chữ ký HMAC và hết hạn sau 7 ngày; backend không lưu gì. Mật khẩu được so bằng phép so thời gian không đổi.

## Giới hạn hiện tại

Chỉ có một mật khẩu dùng chung, không có tài khoản riêng từng người. Cookie không đặt cờ `Secure` khi chạy qua HTTP, nên mật khẩu và cookie đi trên mạng LAN ở dạng không mã hóa: đủ cho bản mẫu trong mạng tin cậy, còn muốn đưa ra Internet thì phải đặt sau HTTPS.

## Test

`npm test` chạy 48 test: kiểm tra payload, cấu hình, hai kho lưu trữ, xóa dữ liệu cũ, REST API, đăng nhập, luồng trực tiếp và MQTT thật qua một broker chạy trong tiến trình test. 10 test của kho MongoDB chỉ chạy khi có `MONGODB_URI_TEST`. Thêm `RETENTION_WAIT=1` để chạy cả test chờ MongoDB xóa thật một bản ghi hết hạn (mất tới 2 phút):

~~~powershell
docker run -d --rm --name smartbin-test-mongo -p 127.0.0.1:27018:27017 mongo:7
$env:MONGODB_URI_TEST = "mongodb://127.0.0.1:27018"; npm test
docker stop smartbin-test-mongo
~~~
