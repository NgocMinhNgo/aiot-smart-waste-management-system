#include "sb_preprocess.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace sb {

namespace {

// ---- Pillow's resampling (src/libImaging/Resample.c), 8 bits per channel.
// The arithmetic below follows that file statement by statement: same doubles in the
// same order for the coefficients, same fixed-point rounding, horizontal pass first.
// Changing "equivalent" expressions here breaks the byte-for-byte match.

const int kPrecisionBits = 32 - 8 - 2;

inline double bilinearFilter(double x) {
  if (x < 0.0) x = -x;
  return x < 1.0 ? 1.0 - x : 0.0;
}

inline uint8_t clip8(int value) {
  value >>= kPrecisionBits;
  return static_cast<uint8_t>(value < 0 ? 0 : (value > 255 ? 255 : value));
}

struct Coefficients {
  int taps;        // coefficients per output sample
  int* bounds;     // per output sample: first input sample, number of input samples
  int32_t* weight; // per output sample: `taps` fixed-point weights

  Coefficients() : taps(0), bounds(NULL), weight(NULL) {}
  ~Coefficients() {
    free(bounds);
    free(weight);
  }
};

bool precompute(int inSize, int outSize, Coefficients& out) {
  const double scale = static_cast<double>(inSize) / outSize;
  double filterScale = scale;
  if (filterScale < 1.0) filterScale = 1.0;  // enlarging: plain interpolation
  const double support = 1.0 * filterScale;  // shrinking: the filter widens with the ratio
  const int taps = static_cast<int>(ceil(support)) * 2 + 1;

  out.taps = taps;
  out.bounds = static_cast<int*>(malloc(sizeof(int) * 2 * static_cast<size_t>(outSize)));
  out.weight = static_cast<int32_t*>(malloc(sizeof(int32_t) * static_cast<size_t>(taps) * static_cast<size_t>(outSize)));
  double* k = static_cast<double*>(malloc(sizeof(double) * static_cast<size_t>(taps)));
  if (!out.bounds || !out.weight || !k) {
    free(k);
    return false;
  }

  for (int xx = 0; xx < outSize; ++xx) {
    const double center = 0.0 + (xx + 0.5) * scale;
    double ww = 0.0;
    const double ss = 1.0 / filterScale;
    int xmin = static_cast<int>(center - support + 0.5);
    if (xmin < 0) xmin = 0;
    int xmax = static_cast<int>(center + support + 0.5);
    if (xmax > inSize) xmax = inSize;
    xmax -= xmin;
    for (int x = 0; x < xmax; ++x) {
      const double w = bilinearFilter((x + xmin - center + 0.5) * ss);
      k[x] = w;
      ww += w;
    }
    for (int x = 0; x < xmax; ++x) {
      if (ww != 0.0) k[x] /= ww;
    }
    int32_t* weight = out.weight + static_cast<size_t>(xx) * taps;
    for (int x = 0; x < taps; ++x) {
      const double value = x < xmax ? k[x] : 0.0;
      weight[x] = value < 0 ? static_cast<int32_t>(-0.5 + value * (1 << kPrecisionBits))
                            : static_cast<int32_t>(0.5 + value * (1 << kPrecisionBits));
    }
    out.bounds[xx * 2] = xmin;
    out.bounds[xx * 2 + 1] = xmax;
  }
  free(k);
  return true;
}

// Rows [firstRow, firstRow + rows) of `source` -> `out` (outWidth wide, `rows` high).
void resampleHorizontal(const uint8_t* source, int sourceStride, int firstRow, int rows, const Coefficients& c,
                        uint8_t* out, int outWidth) {
  for (int yy = 0; yy < rows; ++yy) {
    const uint8_t* line = source + static_cast<size_t>(yy + firstRow) * sourceStride;
    uint8_t* target = out + static_cast<size_t>(yy) * outWidth * 3;
    for (int xx = 0; xx < outWidth; ++xx) {
      const int xmin = c.bounds[xx * 2];
      const int xmax = c.bounds[xx * 2 + 1];
      const int32_t* k = c.weight + static_cast<size_t>(xx) * c.taps;
      int ss0 = 1 << (kPrecisionBits - 1);
      int ss1 = ss0;
      int ss2 = ss0;
      for (int x = 0; x < xmax; ++x) {
        const uint8_t* pixel = line + (x + xmin) * 3;
        ss0 += pixel[0] * k[x];
        ss1 += pixel[1] * k[x];
        ss2 += pixel[2] * k[x];
      }
      target[xx * 3] = clip8(ss0);
      target[xx * 3 + 1] = clip8(ss1);
      target[xx * 3 + 2] = clip8(ss2);
    }
  }
}

// `source` is `width` wide; bounds index its rows, already shifted by `rowShift`.
void resampleVertical(const uint8_t* source, int width, int rowShift, const Coefficients& c, uint8_t* out,
                      int outStride, int outHeight) {
  const size_t sourceStride = static_cast<size_t>(width) * 3;
  for (int yy = 0; yy < outHeight; ++yy) {
    const int ymin = c.bounds[yy * 2] - rowShift;
    const int ymax = c.bounds[yy * 2 + 1];
    const int32_t* k = c.weight + static_cast<size_t>(yy) * c.taps;
    uint8_t* target = out + static_cast<size_t>(yy) * outStride;
    for (int xx = 0; xx < width; ++xx) {
      int ss0 = 1 << (kPrecisionBits - 1);
      int ss1 = ss0;
      int ss2 = ss0;
      for (int y = 0; y < ymax; ++y) {
        const uint8_t* pixel = source + static_cast<size_t>(y + ymin) * sourceStride + xx * 3;
        ss0 += pixel[0] * k[y];
        ss1 += pixel[1] * k[y];
        ss2 += pixel[2] * k[y];
      }
      target[xx * 3] = clip8(ss0);
      target[xx * 3 + 1] = clip8(ss1);
      target[xx * 3 + 2] = clip8(ss2);
    }
  }
}

// Writes outWidth x outHeight pixels into `out`, whose rows are `outStride` bytes apart.
bool resizeInto(const uint8_t* source, int width, int height, uint8_t* out, int outStride, int outWidth,
                int outHeight) {
  if (!source || !out || width < 1 || height < 1 || outWidth < 1 || outHeight < 1) return false;
  const bool horizontal = outWidth != width;
  const bool vertical = outHeight != height;
  if (!horizontal && !vertical) {
    for (int y = 0; y < height; ++y) {
      memcpy(out + static_cast<size_t>(y) * outStride, source + static_cast<size_t>(y) * width * 3,
             static_cast<size_t>(width) * 3);
    }
    return true;
  }

  Coefficients across;
  Coefficients down;
  if (!precompute(width, outWidth, across) || !precompute(height, outHeight, down)) return false;

  if (!horizontal) {
    resampleVertical(source, width, 0, down, out, outStride, outHeight);
    return true;
  }
  // Only the source rows the vertical pass will read are resampled horizontally.
  const int firstRow = down.bounds[0];
  const int lastRow = down.bounds[outHeight * 2 - 2] + down.bounds[outHeight * 2 - 1];
  const int rows = lastRow - firstRow;
  if (!vertical) {
    for (int y = 0; y < height; ++y) {
      resampleHorizontal(source, width * 3, y, 1, across, out + static_cast<size_t>(y) * outStride, outWidth);
    }
    return true;
  }
  uint8_t* middle = static_cast<uint8_t*>(malloc(static_cast<size_t>(outWidth) * 3 * static_cast<size_t>(rows)));
  if (!middle) return false;
  resampleHorizontal(source, width * 3, firstRow, rows, across, middle, outWidth);
  resampleVertical(middle, outWidth, firstRow, down, out, outStride, outHeight);
  free(middle);
  return true;
}

}  // namespace

bool letterboxGeometry(int width, int height, int size, Letterbox& out) {
  if (width < 1 || height < 1 || size < 1) return false;
  const long longSide = width > height ? width : height;
  // Same integer rounding as prepare(): (side * size + long // 2) // long, at least 1.
  long w = (static_cast<long>(width) * size + longSide / 2) / longSide;
  long h = (static_cast<long>(height) * size + longSide / 2) / longSide;
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  out.width = static_cast<int>(w);
  out.height = static_cast<int>(h);
  out.left = (size - out.width) / 2;
  out.top = (size - out.height) / 2;
  return true;
}

bool resizeBilinearRgb(const uint8_t* source, int width, int height, uint8_t* out, int outWidth, int outHeight) {
  return resizeInto(source, width, height, out, outWidth * 3, outWidth, outHeight);
}

bool letterboxRgb(const uint8_t* source, int width, int height, uint8_t* canvas, int size) {
  Letterbox box;
  if (!source || !canvas || !letterboxGeometry(width, height, size, box)) return false;
  memset(canvas, kPadValue, static_cast<size_t>(size) * size * 3);
  uint8_t* corner = canvas + (static_cast<size_t>(box.top) * size + box.left) * 3;
  return resizeInto(source, width, height, corner, size * 3, box.width, box.height);
}

void buildQuantTable(QuantTable& table, int exponent) {
  // numpy does this in float32: pixels / 255, minus mean, divided by std. Then ESP-DL
  // divides by its scale 2^exponent and rounds half up (floor(x + 0.5)) on the ESP32-S3.
  const float inverseScale = ldexpf(1.0f, -exponent);
  for (int channel = 0; channel < 3; ++channel) {
    for (int pixel = 0; pixel < 256; ++pixel) {
      const float unit = static_cast<float>(pixel) / 255.0f;
      const float normal = (unit - kMean[channel]) / kStd[channel];
      float quantum = floorf(normal * inverseScale + 0.5f);
      if (quantum < -128.0f) quantum = -128.0f;
      if (quantum > 127.0f) quantum = 127.0f;
      table.value[channel][pixel] = static_cast<int8_t>(quantum);
    }
  }
}

void quantizeRgb(const uint8_t* canvas, size_t pixels, const QuantTable& table, int8_t* out) {
  for (size_t i = 0; i < pixels; ++i) {
    out[i * 3] = table.value[0][canvas[i * 3]];
    out[i * 3 + 1] = table.value[1][canvas[i * 3 + 1]];
    out[i * 3 + 2] = table.value[2][canvas[i * 3 + 2]];
  }
}

int softmaxInt8(const int8_t* logits, int count, int exponent, float* probabilities) {
  if (count < 1) return -1;
  int best = 0;
  for (int i = 1; i < count; ++i) {
    if (logits[i] > logits[best]) best = i;
  }
  const float scale = ldexpf(1.0f, exponent);
  float sum = 0.0f;
  for (int i = 0; i < count; ++i) {
    // Subtract the largest logit first: exp() then never overflows.
    probabilities[i] = expf(static_cast<float>(logits[i] - logits[best]) * scale);
    sum += probabilities[i];
  }
  for (int i = 0; i < count; ++i) probabilities[i] /= sum;
  return best;
}

}  // namespace sb
