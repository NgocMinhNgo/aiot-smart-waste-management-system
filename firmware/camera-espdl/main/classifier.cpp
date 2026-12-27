#include "sb_frame.h"
#include "driver/uart.h"
// On-chip classification with ESP-DL:
//   photo (JPEG) -> RGB888 -> letterbox -> int8 tensor -> MobileNetV2 INT8 -> softmax
// The preprocessing is firmware/lib/smartbin_core/sb_preprocess, tested byte for byte
// against the training code. Everything here is glue around it.
#include "classifier.h"
#ifdef SB_TRAY_ROI
#include "tray.h"
#endif

#include <inttypes.h>
#include <math.h>

#include "board.h"
#include "dl_image_jpeg.hpp"
#include "dl_model_base.hpp"
#include "esp_camera.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sb_preprocess.h"
#include "selftest_jpeg.h"

// The .espdl file linked into the image (EMBED_FILES in CMakeLists.txt).
#if defined(SB_TRAY_ROI)
extern const uint8_t kModel[] asm("_binary_model_espdl_start");
#elif SB_MODEL_INPUT == 160
extern const uint8_t kModel[] asm("_binary_mobilenet_v2_160_espdl_start");
#else
extern const uint8_t kModel[] asm("_binary_mobilenet_v2_224_espdl_start");
#endif

namespace {

const char* TAG = "classify";
const int kSize = SB_MODEL_INPUT;

dl::Model* model = nullptr;
dl::TensorBase* input = nullptr;
uint8_t* canvas = nullptr;  // kSize x kSize RGB888, in PSRAM
sb::QuantTable table;
int outputExponent = 0;
bool modelReady = false;
bool cameraReady = false;

int64_t nowMs() { return esp_timer_get_time() / 1000; }

Classification failed(const char* code) {
  Classification result = {Classification::kError, sb::Label::Organic, 0, code};
  return result;
}

bool startModel() {
  model = new dl::Model(reinterpret_cast<const char*>(kModel), fbs::MODEL_LOCATION_IN_FLASH_RODATA);
  if (!model->is_built()) {
    ESP_LOGE(TAG, "the model did not load");
    return false;
  }
  // The exporter stored one input and its expected outputs in the file. If this
  // fails, the runtime does not compute what the PC simulation computed: stop here.
  if (model->test() != ESP_OK) {
    ESP_LOGE(TAG, "the model's built-in test values do not match on this chip");
    return false;
  }

  input = model->get_input();
  dl::TensorBase* output = model->get_output();
  if (!input || !output) return false;
  const std::vector<int>& in = input->get_shape();
  if (input->get_dtype() != dl::DATA_TYPE_INT8 || in.size() != 4 || in[0] != 1 || in[1] != kSize || in[2] != kSize ||
      in[3] != 3) {
    ESP_LOGE(TAG, "expected an int8 input of 1 x %d x %d x 3 (NHWC)", kSize, kSize);
    return false;
  }
  if (output->get_dtype() != dl::DATA_TYPE_INT8 || output->get_size() != sb::kLabelCount) {
    ESP_LOGE(TAG, "expected %d int8 logits, got %d values", static_cast<int>(sb::kLabelCount), output->get_size());
    return false;
  }
  const int inputExponent = input->get_exponent();
  outputExponent = output->get_exponent();
  if (inputExponent != board::kInputExponent || outputExponent != board::kOutputExponent) {
    ESP_LOGW(TAG, "exponents are %d / %d, manifest.json says %d / %d: using the model's own", inputExponent,
             outputExponent, board::kInputExponent, board::kOutputExponent);
  }
  sb::buildQuantTable(table, inputExponent);

  canvas = static_cast<uint8_t*>(heap_caps_malloc(static_cast<size_t>(kSize) * kSize * 3, MALLOC_CAP_SPIRAM));
  if (!canvas) {
    ESP_LOGE(TAG, "no memory for the %d x %d canvas", kSize, kSize);
    return false;
  }
  ESP_LOGI(TAG, "model %s ready: input 2^%d, logits 2^%d", SB_MODEL_VERSION, inputExponent, outputExponent);
  return true;
}

// A swapped red and blue channel still classifies, only worse: check it once, on a known colour.
bool jpegDecoderGivesRgb() {
  dl::image::jpeg_img_t jpeg = {const_cast<uint8_t*>(kSelfTestJpeg), sizeof(kSelfTestJpeg)};
  dl::image::img_t picture = dl::image::sw_decode_jpeg(jpeg, dl::image::DL_IMAGE_PIX_TYPE_RGB888);
  if (!picture.data) {
    ESP_LOGE(TAG, "the JPEG decoder failed on the self-test image");
    return false;
  }
  const uint8_t* centre = static_cast<const uint8_t*>(picture.data) + (8 * picture.width + 8) * 3;
  const int red = centre[0];
  const int green = centre[1];
  const int blue = centre[2];
  const bool ok = picture.width == 16 && picture.height == 16 && red > 190 && green < 80 && blue < 80;
  heap_caps_free(picture.data);
  if (ok) ESP_LOGI(TAG, "JPEG decoder: RGB order confirmed (%d, %d, %d)", red, green, blue);
  else ESP_LOGE(TAG, "JPEG decoder: expected about (220, 40, 30), got (%d, %d, %d)", red, green, blue);
  return ok;
}

bool startCamera() {
  camera_config_t config = {};
  config.pin_pwdn = board::kCamPwdn;
  config.pin_reset = board::kCamReset;
  config.pin_xclk = board::kCamXclk;
  config.pin_sccb_sda = board::kCamSiod;
  config.pin_sccb_scl = board::kCamSioc;
  config.pin_d7 = board::kCamD7;
  config.pin_d6 = board::kCamD6;
  config.pin_d5 = board::kCamD5;
  config.pin_d4 = board::kCamD4;
  config.pin_d3 = board::kCamD3;
  config.pin_d2 = board::kCamD2;
  config.pin_d1 = board::kCamD1;
  config.pin_d0 = board::kCamD0;
  config.pin_vsync = board::kCamVsync;
  config.pin_href = board::kCamHref;
  config.pin_pclk = board::kCamPclk;
  config.xclk_freq_hz = 20000000;
  config.ledc_timer = LEDC_TIMER_0;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = board::kFrameSize;
  config.jpeg_quality = board::kJpegQuality;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  const esp_err_t error = esp_camera_init(&config);
  if (error != ESP_OK) {
    ESP_LOGE(TAG, "camera init failed: %s", esp_err_to_name(error));
    return false;
  }
  sensor_t* sensor = esp_camera_sensor_get();
  ESP_LOGI(TAG, "camera sensor PID 0x%04x%s", static_cast<unsigned>(sensor->id.PID),
           sensor->id.PID == OV3660_PID ? " (OV3660)" : "");
  sensor->set_vflip(sensor, board::kVflip);
  sensor->set_hmirror(sensor, board::kHmirror);
  return true;
}

// The driver holds one finished frame, possibly from before the Item was placed:
// drop it and wait for the next.
camera_fb_t* freshFrame() {
  camera_fb_t* stale = esp_camera_fb_get();
  if (stale) esp_camera_fb_return(stale);
  return esp_camera_fb_get();
}

}  // namespace


// USB viewer. Only app_main touches the camera. UART1 takes priority.
namespace {
uint8_t *copyBuf = nullptr;
size_t used = 0, pos = 0;
int64_t lease = 0;
bool watching = false;
int64_t nextShot = 0;
char imageId[sb::kEventIdMax+1] = {};
unsigned seq = 0;
void remember(camera_fb_t *fb, const char *id) {
  used = pos = 0;
  if (!copyBuf || esp_timer_get_time() >= lease || !fb || !fb->len ||
      fb->format != PIXFORMAT_JPEG || fb->len > 65536) return;
  memcpy(copyBuf, fb->buf, fb->len);
  used = fb->len;
  snprintf(imageId, sizeof imageId, "%s", id);
  ++seq;
}
}
static bool manualShot=false;
void viewerStart(){
  if (uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0) == ESP_OK)
    copyBuf = (uint8_t*)heap_caps_malloc(65536, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  printf("SBVIEW1 %s\n",copyBuf?"ready":"disabled");
}
bool viewerBusy(){return used>0;}
void viewerIdle(){
  if (!copyBuf) return;
  uint8_t cmds[32];
  int count=uart_read_bytes(UART_NUM_0,cmds,sizeof cmds,0);
  const auto now=esp_timer_get_time();
  for(int i=0;i<count;i++){
    if(cmds[i]=='?')printf("SBMAN READY %s %d\n",classifierVersion(),modelReady && cameraReady);
    if(cmds[i]=='C'){
      watching=false; used=pos=0; lease=now+15000000;
      manualShot=true;
      const auto answer=classify("~shot");
      manualShot=false;
      if(answer.status!=Classification::kOk || !used){
        used=0;
        printf("SBMAN ERROR %s\n",answer.errorCode?answer.errorCode:"jpeg");
      }
      break;
    }
    if(cmds[i]=='V'||cmds[i]=='S'||cmds[i]=='X'){
      watching=cmds[i]=='V';
      lease=cmds[i]=='X'?0:now+6000000;
      if(!watching && imageId[0]=='~') used=0;
      printf("SBVIEW1 %c\n",cmds[i]);
    }
  }
  if(now>=lease){used=0;return;}
  if(!used && watching && cameraReady && now>=nextShot){
    nextShot=now+300000;
    camera_fb_t *fb=freshFrame();
    remember(fb,"~");
    if(fb) esp_camera_fb_return(fb);
  }
  if(!used) return;
  char hex[513];
  static const char digits[]="0123456789abcdef";
  size_t n=used-pos;
  if(n>256)n=256;
  for(size_t i=0;i<n;i++){
    unsigned v=copyBuf[pos+i];
    hex[i*2]=digits[v>>4];hex[i*2+1]=digits[v&15];
  }
  hex[2*n]=0;
  printf("SBJ %u %s %u %u %s\n",seq,imageId,(unsigned)used,(unsigned)pos,hex);
  pos+=n;
  if(pos==used)used=0;
}

bool classifierBegin() {
  modelReady = startModel() && jpegDecoderGivesRgb();
  cameraReady = startCamera();
  return modelReady && cameraReady;
}

Classification classify(const char* eventId) {
  if (!modelReady) return failed("model");
  if (!cameraReady) return failed("camera");

  const int64_t started = nowMs();
  camera_fb_t* frame = freshFrame();
  if (!frame || frame->len == 0 || frame->format != PIXFORMAT_JPEG) {
    if (frame) esp_camera_fb_return(frame);
    return failed("camera");
  }
  const int64_t captured = nowMs();

  dl::image::jpeg_img_t jpeg = {frame->buf, frame->len};
  const size_t jpegBytes = frame->len;
  remember(frame,eventId);
  dl::image::img_t picture = dl::image::sw_decode_jpeg(jpeg, dl::image::DL_IMAGE_PIX_TYPE_RGB888);
  esp_camera_fb_return(frame);
  if (!picture.data) return failed("model");
  const int64_t decoded = nowMs();

  const bool prepared =
#ifdef SB_TRAY_ROI
      trayPrepare(static_cast<uint8_t*>(picture.data), picture.width, picture.height, canvas, kSize);
#else
      sb::letterboxRgb(static_cast<const uint8_t*>(picture.data), picture.width, picture.height, canvas, kSize);
#endif
  heap_caps_free(picture.data);
  if (!prepared) return failed("model");
  // Refill the input every time: ESP-DL may reuse that memory for later layers.
  sb::quantizeRgb(canvas, static_cast<size_t>(kSize) * kSize, table, static_cast<int8_t*>(input->data));
  const int64_t preprocessed = nowMs();

  model->run();
  const int64_t inferred = nowMs();

  float probability[sb::kLabelCount];
  const int best = sb::softmaxInt8(static_cast<const int8_t*>(model->get_output()->data), sb::kLabelCount,
                                   outputExponent, probability);
  if (best < 0 || !isfinite(probability[best])) return failed("model");

  Classification result = {Classification::kOk, sb::labelAt(static_cast<uint8_t>(best)),
                           static_cast<uint16_t>(probability[best] * 1000.0f + 0.5f), nullptr};

  if(manualShot && used){
    printf("SBMAN RESULT %u %d %.7f %.7f %.7f %lld %lld %lld %lld\n",seq,best,
           probability[0],probability[1],probability[2],
           (long long)(captured-started),(long long)(decoded-captured),
           (long long)(preprocessed-decoded),(long long)(inferred-preprocessed));
  }
  // One line per request, in the column order of smartbin-ai/data/templates/board-events.csv:
  // copy these from the serial log when filling in a benchmark.
  ESP_LOGI(TAG,
           "bench event=%s label=%s confidence=%u jpeg_bytes=%u capture_ms=%" PRId64 " decode_ms=%" PRId64
           " preprocess_ms=%" PRId64 " model_ms=%" PRId64 " internal_min_free=%u internal_largest=%u psram_min_free=%u"
           " psram_largest=%u",
           eventId, sb::labelName(result.label), static_cast<unsigned>(result.confidencePermille),
           static_cast<unsigned>(jpegBytes), captured - started, decoded - captured, preprocessed - decoded,
           inferred - preprocessed, static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM)),
           static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)));
  return result;
}

const char* classifierVersion() { return SB_MODEL_VERSION; }
