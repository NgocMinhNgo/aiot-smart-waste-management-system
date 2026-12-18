// On-chip preprocessing against the training code. The reference data in
// fixtures/preprocess.bin is written by ../make_preprocess_fixtures.py from
// smartbin.models.prepare and tensor_from_canvas: every byte must match.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <string>
#include <vector>

#include "sb_preprocess.h"
#include "test.h"

using namespace sb;

namespace {

struct Case {
  int width, height, size;
  std::vector<uint8_t> input;
  std::vector<uint8_t> canvas;
};

struct Fixtures {
  bool loaded;
  std::vector<Case> cases;
  int exponent;
  QuantTable table;
  std::vector<int8_t> tensor;  // case 0, letterboxed and quantised, NHWC
};

int readU16(FILE* file) {
  const int low = fgetc(file);
  const int high = fgetc(file);
  return low | (high << 8);
}

// The tests run from firmware/test (see run-native-tests.sh); SB_FIXTURES overrides the path.
const Fixtures& fixtures() {
  static Fixtures data;
  static bool tried = false;
  if (tried) return data;
  tried = true;
  data.loaded = false;
  const char* override = getenv("SB_FIXTURES");
  const std::string path = override ? override : "native/fixtures/preprocess.bin";
  FILE* file = fopen(path.c_str(), "rb");
  if (!file) {
    printf("    cannot open %s\n", path.c_str());
    return data;
  }
  char magic[6];
  bool ok = fread(magic, 1, 6, file) == 6 && std::string(magic, 6) == "SBPF1\n";
  const int count = ok ? readU16(file) : 0;
  for (int i = 0; ok && i < count; ++i) {
    Case item;
    item.width = readU16(file);
    item.height = readU16(file);
    item.size = readU16(file);
    item.input.resize(static_cast<size_t>(item.width) * item.height * 3);
    item.canvas.resize(static_cast<size_t>(item.size) * item.size * 3);
    ok = fread(item.input.data(), 1, item.input.size(), file) == item.input.size() &&
         fread(item.canvas.data(), 1, item.canvas.size(), file) == item.canvas.size();
    data.cases.push_back(item);
  }
  if (ok) {
    data.exponent = static_cast<int8_t>(fgetc(file));
    ok = fread(data.table.value, 1, sizeof(data.table.value), file) == sizeof(data.table.value);
  }
  if (ok) {
    data.tensor.resize(data.cases[0].canvas.size());
    ok = fread(data.tensor.data(), 1, data.tensor.size(), file) == data.tensor.size() && fgetc(file) == EOF;
  }
  fclose(file);
  data.loaded = ok;
  return data;
}

}  // namespace

TEST(letterbox_geometry_uses_the_shared_integer_rounding) {
  // The same cases as smartbin-ai/tests/test_preprocess.py.
  const int cases[][7] = {
      // width, height, size -> scaled width, scaled height, left, top
      {320, 240, 224, 224, 168, 0, 28}, {240, 320, 224, 168, 224, 28, 0}, {1600, 1200, 160, 160, 120, 0, 20},
      {333, 500, 224, 149, 224, 37, 0}, {500, 333, 224, 224, 149, 0, 37}, {640, 427, 160, 160, 107, 0, 26},
      {96, 96, 96, 96, 96, 0, 0},       {1000, 1, 224, 224, 1, 0, 111},
  };
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
    Letterbox box;
    CHECK(letterboxGeometry(cases[i][0], cases[i][1], cases[i][2], box));
    CHECK_EQ(box.width, cases[i][3]);
    CHECK_EQ(box.height, cases[i][4]);
    CHECK_EQ(box.left, cases[i][5]);
    CHECK_EQ(box.top, cases[i][6]);
  }
  Letterbox box;
  CHECK(!letterboxGeometry(0, 10, 224, box));
  CHECK(!letterboxGeometry(10, 10, 0, box));
}

TEST(letterbox_matches_the_training_code_byte_for_byte) {
  const Fixtures& data = fixtures();
  CHECK(data.loaded);
  if (!data.loaded) return;
  CHECK(data.cases.size() >= 10);
  for (size_t i = 0; i < data.cases.size(); ++i) {
    const Case& item = data.cases[i];
    std::vector<uint8_t> canvas(item.canvas.size(), 0);
    CHECK(letterboxRgb(item.input.data(), item.width, item.height, canvas.data(), item.size));
    size_t different = 0;
    int worst = 0;
    for (size_t b = 0; b < canvas.size(); ++b) {
      const int delta = abs(static_cast<int>(canvas[b]) - static_cast<int>(item.canvas[b]));
      if (delta) ++different;
      if (delta > worst) worst = delta;
    }
    if (different) {
      printf("    case %d (%dx%d -> %d): %d of %d bytes differ, worst by %d\n", static_cast<int>(i), item.width,
             item.height, item.size, static_cast<int>(different), static_cast<int>(canvas.size()), worst);
    }
    CHECK_EQ(different, 0);
  }
}

TEST(resize_alone_matches_too_and_copies_when_sizes_are_equal) {
  const Fixtures& data = fixtures();
  if (!data.loaded) return;
  // Case 0 is 160x120 -> 112: the content is 112x84 at row 14 of the canvas.
  const Case& item = data.cases[0];
  Letterbox box;
  letterboxGeometry(item.width, item.height, item.size, box);
  std::vector<uint8_t> out(static_cast<size_t>(box.width) * box.height * 3);
  CHECK(resizeBilinearRgb(item.input.data(), item.width, item.height, out.data(), box.width, box.height));
  bool same = true;
  for (int y = 0; y < box.height && same; ++y) {
    for (int x = 0; x < box.width * 3 && same; ++x) {
      same = out[static_cast<size_t>(y) * box.width * 3 + x] ==
             item.canvas[(static_cast<size_t>(y + box.top) * item.size + box.left) * 3 + x];
    }
  }
  CHECK(same);

  std::vector<uint8_t> copy(item.input.size());
  CHECK(resizeBilinearRgb(item.input.data(), item.width, item.height, copy.data(), item.width, item.height));
  CHECK(copy == item.input);
  CHECK(!resizeBilinearRgb(item.input.data(), item.width, item.height, copy.data(), 0, 10));
  CHECK(!resizeBilinearRgb(NULL, item.width, item.height, copy.data(), 10, 10));
}

TEST(padding_is_grey_114_and_content_stays_inside_its_box) {
  std::vector<uint8_t> red(64 * 48 * 3);
  for (size_t i = 0; i < red.size(); i += 3) {
    red[i] = 200;
    red[i + 1] = 30;
    red[i + 2] = 30;
  }
  std::vector<uint8_t> canvas(32 * 32 * 3);
  CHECK(letterboxRgb(red.data(), 64, 48, canvas.data(), 32));  // content: 32x24 from row 4
  CHECK_EQ(canvas[0], kPadValue);
  CHECK_EQ(canvas[(3 * 32 + 31) * 3 + 2], kPadValue);
  CHECK_EQ(canvas[(4 * 32) * 3], 200);
  CHECK_EQ(canvas[(27 * 32 + 31) * 3 + 1], 30);
  CHECK_EQ(canvas[(28 * 32) * 3], kPadValue);
}

TEST(quantisation_table_matches_numpy_for_every_pixel_value) {
  const Fixtures& data = fixtures();
  if (!data.loaded) return;
  CHECK_EQ(data.exponent, -6);
  QuantTable table;
  buildQuantTable(table, data.exponent);
  int different = 0;
  for (int channel = 0; channel < 3; ++channel) {
    for (int pixel = 0; pixel < 256; ++pixel) {
      if (table.value[channel][pixel] != data.table.value[channel][pixel]) ++different;
    }
  }
  CHECK_EQ(different, 0);
  // Spot values worked out by hand: (0/255 - 0.485) / 0.229 * 64 = -135.5 -> clamped to -128.
  CHECK_EQ(table.value[0][0], -128);
  // (114/255 - 0.456) / 0.224 * 64 = -2.55 -> -3 : the padding in the green channel.
  CHECK_EQ(table.value[1][114], -3);
  // (255/255 - 0.406) / 0.225 * 64 = 168.96 -> clamped to 127.
  CHECK_EQ(table.value[2][255], 127);
}

TEST(a_whole_image_becomes_the_same_int8_tensor) {
  const Fixtures& data = fixtures();
  if (!data.loaded) return;
  const Case& item = data.cases[0];
  std::vector<uint8_t> canvas(item.canvas.size());
  CHECK(letterboxRgb(item.input.data(), item.width, item.height, canvas.data(), item.size));
  QuantTable table;
  buildQuantTable(table, data.exponent);
  std::vector<int8_t> tensor(canvas.size());
  quantizeRgb(canvas.data(), canvas.size() / 3, table, tensor.data());
  CHECK(tensor == data.tensor);
}

TEST(softmax_of_int8_logits) {
  // Logits 2.0, 1.0, -1.0 at exponent -3 (the 224 model): 16, 8, -8.
  const int8_t logits[3] = {16, 8, -8};
  float p[3];
  CHECK_EQ(softmaxInt8(logits, 3, -3, p), 0);
  const double sum = exp(2.0) + exp(1.0) + exp(-1.0);
  CHECK(fabs(p[0] - exp(2.0) / sum) < 1e-6);
  CHECK(fabs(p[1] - exp(1.0) / sum) < 1e-6);
  CHECK(fabs(p[2] - exp(-1.0) / sum) < 1e-6);
  CHECK(fabs(p[0] + p[1] + p[2] - 1.0f) < 1e-6);

  // The same integers mean other logits at exponent -2 (the 160 model): the exponent matters.
  float q[3];
  softmaxInt8(logits, 3, -2, q);
  CHECK(q[0] > p[0]);

  // Extremes neither overflow nor divide by zero.
  const int8_t wide[3] = {127, -128, -128};
  CHECK_EQ(softmaxInt8(wide, 3, 0, p), 0);
  CHECK(p[0] == 1.0f && p[1] == 0.0f);
  const int8_t tie[3] = {5, 5, 5};
  CHECK_EQ(softmaxInt8(tie, 3, -3, p), 0);
  CHECK(fabs(p[0] - 1.0f / 3) < 1e-6);
  CHECK_EQ(softmaxInt8(tie, 0, -3, p), -1);
}
