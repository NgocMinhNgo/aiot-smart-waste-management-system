// Image preprocessing for on-chip inference. It must give the model the same numbers it
// was trained on, so every step copies smartbin-ai/smartbin/models.py
// (PREPROCESS_VERSION "rgb-letterbox-bilinear-v1") and is tested byte for byte against it:
//
//   letterbox  resize keeping the aspect ratio with Pillow's BILINEAR (which low-pass
//              filters when it shrinks), then paste centred on a size x size canvas of RGB 114
//   normalise  (pixel / 255 - mean) / std
//   quantise   round half up of value / 2^exponent, clamped to int8 (ESP-DL on the ESP32-S3)
//
// Regenerate the reference data with firmware/test/make_preprocess_fixtures.py.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {

static const uint8_t kPadValue = 114;
static const float kMean[3] = {0.485f, 0.456f, 0.406f};
static const float kStd[3] = {0.229f, 0.224f, 0.225f};

// Where the resized image lands on the square canvas.
struct Letterbox {
  int width;
  int height;
  int left;
  int top;
};

// The integer rounding of prepare(). Returns false when a size is below 1.
bool letterboxGeometry(int width, int height, int size, Letterbox& out);

// Image.resize((outWidth, outHeight), BILINEAR) of Pillow, for interleaved RGB888.
// Takes scratch memory from malloc (at most outWidth * height * 3 bytes) and returns
// false when that fails or a size is invalid.
bool resizeBilinearRgb(const uint8_t* source, int width, int height, uint8_t* out, int outWidth, int outHeight);

// source: RGB888, width x height. canvas: RGB888, size x size, so size * size * 3 bytes.
bool letterboxRgb(const uint8_t* source, int width, int height, uint8_t* canvas, int size);

// Normalise and quantise in one table lookup per byte: value[channel][pixel].
struct QuantTable {
  int8_t value[3][256];
};
void buildQuantTable(QuantTable& table, int exponent);

// RGB888 -> int8 in the same interleaved order, which is the NHWC layout ESP-DL expects.
void quantizeRgb(const uint8_t* canvas, size_t pixels, const QuantTable& table, int8_t* out);

// Dequantises `count` int8 logits (value * 2^exponent) and writes their softmax.
// Returns the index of the largest.
int softmaxInt8(const int8_t* logits, int count, int exponent, float* probabilities);

}  // namespace sb
