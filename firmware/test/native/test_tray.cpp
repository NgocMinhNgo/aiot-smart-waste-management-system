#include "test.h"
#include "../../camera-espdl/main/tray.h"
#include <vector>

TEST(tray_roi_preserves_rows_and_uses_x55) {
  std::vector<uint8_t> frame(320 * 240 * 3), crop(240 * 240 * 3);
  std::vector<uint8_t> actual(224 * 224 * 3), expected(actual.size());
  for (size_t i = 0; i < frame.size(); ++i) frame[i] = (i * 17 + i / 37) % 251;
  for (int y = 0; y < 240; ++y)
    memcpy(&crop[y * 720], &frame[(y * 320 + 55) * 3], 720);
  CHECK(!trayPrepare(frame.data(), 319, 240, actual.data(), 224));
  CHECK(!trayPrepare(frame.data(), 320, 239, actual.data(), 224));
  CHECK(sb::letterboxRgb(crop.data(), 240, 240, expected.data(), 224));
  CHECK(trayPrepare(frame.data(), 320, 240, actual.data(), 224));
  CHECK(actual == expected);
}
