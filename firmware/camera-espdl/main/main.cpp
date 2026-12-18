// SmartBin camera board, on-chip inference: answers classify requests from the DevKit over
// UART. The contract is docs/contracts/uart.md; the frames come from firmware/lib/smartbin_core.
// This board knows nothing about servos, Compartments or the network (ADR-0002).
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "classifier.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sb_frame.h"

void viewerStart();
bool viewerBusy();
void viewerIdle();
namespace {

const char* TAG = "uart";
const uart_port_t kPort = UART_NUM_1;

// Rule 5 of the contract: a repeated request gets the stored answer, not a new photo.
char lastEventId[sb::kEventIdMax + 1] = "";
char lastAnswer[sb::kFrameMax + 1] = "";
size_t lastAnswerLength = 0;

void send(const char* frame, size_t length) {
  if (length > 0) uart_write_bytes(kPort, frame, length);
}

void startLink() {
  uart_config_t config = {};
  config.baud_rate = static_cast<int>(sb::kUartBaud);
  config.data_bits = UART_DATA_8_BITS;
  config.parity = UART_PARITY_DISABLE;
  config.stop_bits = UART_STOP_BITS_1;
  config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  config.source_clk = UART_SCLK_DEFAULT;
  ESP_ERROR_CHECK(uart_driver_install(kPort, 512, 0, 0, nullptr, 0));
  ESP_ERROR_CHECK(uart_param_config(kPort, &config));
  ESP_ERROR_CHECK(uart_set_pin(kPort, board::kLinkTx, board::kLinkRx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

void handleClassify(const char* eventId) {
  if (lastAnswerLength > 0 && strcmp(eventId, lastEventId) == 0) {
    ESP_LOGI(TAG, "%s: repeated request, same answer", eventId);
    send(lastAnswer, lastAnswerLength);
    return;
  }
  const int64_t started = esp_timer_get_time();
  const Classification result = classify(eventId);
  const uint32_t elapsed = static_cast<uint32_t>((esp_timer_get_time() - started) / 1000);
  char frame[sb::kFrameMax + 1];

  if (result.status == Classification::kError) {
    // Errors are not remembered: a retry takes a new photo.
    ESP_LOGW(TAG, "%s: ERR %s after %u ms", eventId, result.errorCode, static_cast<unsigned>(elapsed));
    send(frame, sb::encodeError(frame, sizeof(frame), eventId, result.errorCode));
    return;
  }
  const size_t length =
      sb::encodeResult(frame, sizeof(frame), eventId, result.label, result.confidencePermille, elapsed);
  send(frame, length);
  snprintf(lastEventId, sizeof(lastEventId), "%s", eventId);
  memcpy(lastAnswer, frame, length + 1);
  lastAnswerLength = length;
  ESP_LOGI(TAG, "%s: %s %u/1000 in %u ms", eventId, sb::labelName(result.label),
           static_cast<unsigned>(result.confidencePermille), static_cast<unsigned>(elapsed));
}

}  // namespace

extern "C" void app_main(void) {
  ESP_LOGI(TAG, "%s, UART protocol %u, model input %d", SB_FIRMWARE_VERSION,
           static_cast<unsigned>(sb::kProtocolVersion), SB_MODEL_INPUT);
  startLink();
  if (!classifierBegin()) {
    // Keep answering: an ERR lets the DevKit reject the Item at once instead of waiting 4 s.
    ESP_LOGE(TAG, "classifier not ready: every request will be answered with ERR");
  }

  viewerStart();
  sb::LineReader reader;
  uint8_t bytes[64];
  for (;;) {
    const int count = uart_read_bytes(kPort, bytes, sizeof(bytes), viewerBusy()?0:pdMS_TO_TICKS(20));
    if(count==0) viewerIdle();
    for (int i = 0; i < count; ++i) {
      if (!reader.feed(static_cast<char>(bytes[i]))) continue;
      sb::Frame frame;
      if (!sb::parseFrame(reader.line(), reader.length(), frame)) continue;  // dropped, never answered
      if (frame.type == sb::FrameType::Ping) {
        char pong[sb::kFrameMax + 1];
        send(pong, sb::encodePong(pong, sizeof(pong), classifierVersion()));
      } else if (frame.type == sb::FrameType::Classify) {
        handleClassify(frame.eventId);
      }
      // RES, ERR and PON are answers: a camera board never acts on them.
    }
  }
}
