// UART frames. The reference frames are the ones in docs/contracts/uart.md and in
// tools/uart/test_smartbin_uart.py: both implementations must agree byte for byte.
#include <string>

#include "sb_frame.h"
#include "test.h"

using namespace sb;

static bool parses(const std::string& line, Frame& frame) { return parseFrame(line.c_str(), line.size(), frame); }
static bool parses(const std::string& line) {
  Frame frame;
  return parses(line, frame);
}

// Builds a frame with a correct checksum around any body, valid or not.
static std::string wrap(const std::string& body) {
  static const char kHex[] = "0123456789ABCDEF";
  const uint8_t sum = frameChecksum(body.c_str(), body.size());
  return "$" + body + "*" + kHex[sum >> 4] + kHex[sum & 15];
}

TEST(encoders_produce_the_reference_frames) {
  char out[kFrameMax + 1];
  CHECK_EQ(encodeClassify(out, sizeof(out), "17-42"), 14);
  CHECK_STR(out, "$CLS,17-42*5D\n");
  CHECK_EQ(encodeResult(out, sizeof(out), "17-42", Label::Recyclable, 870, 412), 33);
  CHECK_STR(out, "$RES,17-42,recyclable,870,412*69\n");
  encodeResult(out, sizeof(out), "17-44", Label::NonRecyclable, 1000, 0);
  CHECK_STR(out, "$RES,17-44,non_recyclable,1000,0*66\n");
  encodeResult(out, sizeof(out), "17-45", Label::Organic, 0, 4294967295u);
  CHECK_STR(out, "$RES,17-45,organic,0,4294967295*2C\n");
  encodeError(out, sizeof(out), "17-42", "camera");
  CHECK_STR(out, "$ERR,17-42,camera*71\n");
  encodeError(out, sizeof(out), "17-43", "busy");
  CHECK_STR(out, "$ERR,17-43,busy*74\n");
  encodePing(out, sizeof(out));
  CHECK_STR(out, "$PNG*59\n");
  encodePong(out, sizeof(out), "baseline-v2-evalfix@da0fa2148eac");
  CHECK_STR(out, "$PON,1,baseline-v2-evalfix@da0fa2148eac*4C\n");
}

TEST(reference_frames_parse) {
  Frame frame;
  CHECK(parses("$CLS,17-42*5D", frame));
  CHECK_EQ(frame.type, FrameType::Classify);
  CHECK_STR(frame.eventId, "17-42");

  CHECK(parses("$RES,17-42,recyclable,870,412*69", frame));
  CHECK_EQ(frame.type, FrameType::Result);
  CHECK_STR(frame.eventId, "17-42");
  CHECK_EQ(frame.label, Label::Recyclable);
  CHECK_EQ(frame.confidencePermille, 870);
  CHECK_EQ(frame.elapsedMs, 412);

  CHECK(parses("$RES,17-45,organic,0,4294967295*2C", frame));
  CHECK_EQ(frame.label, Label::Organic);
  CHECK_EQ(frame.confidencePermille, 0);
  CHECK(frame.elapsedMs == 4294967295u);

  CHECK(parses("$RES,17-44,non_recyclable,1000,0*66", frame));
  CHECK_EQ(frame.label, Label::NonRecyclable);
  CHECK_EQ(frame.confidencePermille, 1000);

  CHECK(parses("$ERR,17-42,camera*71", frame));
  CHECK_EQ(frame.type, FrameType::Error);
  CHECK_STR(frame.eventId, "17-42");
  CHECK_STR(frame.text, "camera");

  CHECK(parses("$PNG*59", frame));
  CHECK_EQ(frame.type, FrameType::Ping);

  CHECK(parses("$PON,1,baseline-v2-evalfix@da0fa2148eac*4C", frame));
  CHECK_EQ(frame.type, FrameType::Pong);
  CHECK_EQ(frame.protocol, 1);
  CHECK_STR(frame.text, "baseline-v2-evalfix@da0fa2148eac");

  CHECK(parses("$CLS,17-42*5D\r", frame));  // a CR before the LF is tolerated
}

TEST(invalid_frames_are_dropped) {
  CHECK(!parses(""));
  CHECK(!parses("$"));
  CHECK(!parses("CLS,17-42*5D"));          // no '$'
  CHECK(!parses("$CLS,17-42*5E"));         // wrong checksum
  CHECK(!parses("$CLS,17-42*5d"));         // lowercase hex
  CHECK(!parses("$CLS,17-42"));            // no checksum
  CHECK(!parses("$CLS,17-42*5"));
  CHECK(!parses(wrap("CLS,")));            // empty eventId
  CHECK(!parses(wrap("CLS,17 42")));       // space
  CHECK(!parses(wrap("CLS,17-42,extra")));
  CHECK(!parses(wrap("CLS")));
  CHECK(!parses(wrap("XYZ,17-42")));       // unknown type
  CHECK(!parses(wrap("CLSS,17-42")));
  CHECK(!parses(wrap("RES,17-42,plastic,870,412")));
  CHECK(!parses(wrap("RES,17-42,recyclable,1001,412")));
  CHECK(!parses(wrap("RES,17-42,recyclable,87.0,412")));
  CHECK(!parses(wrap("RES,17-42,recyclable,-1,412")));
  CHECK(!parses(wrap("RES,17-42,recyclable,870,4294967296")));
  CHECK(!parses(wrap("RES,17-42,recyclable,870,12345678901")));
  CHECK(!parses(wrap("RES,17-42,recyclable,870")));
  CHECK(!parses(wrap("RES,17-42,recyclable,870,412,9")));
  CHECK(!parses(wrap("RES,17-42,recyclable,,412")));
  CHECK(!parses(wrap("CLS," + std::string(24, 'A'))));
  CHECK(parses(wrap("CLS," + std::string(23, 'A'))));
  CHECK(!parses(wrap("ERR,17-42,bad code")));
  CHECK(!parses(wrap("ERR,17-42," + std::string(40, 'x'))));
  CHECK(!parses(wrap("PON,256,x")));
  CHECK(!parses(wrap("PNG,x")));
  CHECK(!parses(wrap("CLS,17-42,,,,,,")));
}

TEST(a_flipped_bit_never_yields_a_valid_frame) {
  const std::string good = "$RES,17-42,recyclable,870,412*69";
  int accepted = 0;
  for (size_t index = 0; index < good.size(); ++index) {
    for (int bit = 0; bit < 8; ++bit) {
      std::string damaged = good;
      damaged[index] = static_cast<char>(damaged[index] ^ (1 << bit));
      if (parses(damaged)) ++accepted;
    }
  }
  CHECK_EQ(accepted, 0);
}

TEST(encoders_refuse_invalid_fields_and_small_buffers) {
  char out[kFrameMax + 1];
  CHECK_EQ(encodeClassify(out, sizeof(out), ""), 0);
  CHECK_EQ(encodeClassify(out, sizeof(out), "a,b"), 0);
  CHECK_EQ(encodeClassify(out, sizeof(out), std::string(24, 'A').c_str()), 0);
  CHECK_EQ(encodeResult(out, sizeof(out), "1-1", Label::Organic, 1001, 1), 0);
  CHECK_EQ(encodeResult(out, sizeof(out), "1-1", static_cast<Label>(3), 500, 1), 0);
  CHECK_EQ(encodeError(out, sizeof(out), "1-1", "no good"), 0);
  CHECK_EQ(encodePong(out, sizeof(out), std::string(40, 'x').c_str()), 0);
  char tiny[14];  // "$CLS,17-42*5D\n" needs 14 bytes plus the NUL
  CHECK_EQ(encodeClassify(tiny, sizeof(tiny), "17-42"), 0);
  char exact[15];
  CHECK_EQ(encodeClassify(exact, sizeof(exact), "17-42"), 14);
  // The longest legal frame fits in kFrameMax.
  CHECK(encodeResult(out, sizeof(out), std::string(23, 'A').c_str(), Label::NonRecyclable, 1000, 4294967295u) <= kFrameMax);
  CHECK(encodeResult(out, sizeof(out), std::string(23, 'A').c_str(), Label::NonRecyclable, 1000, 4294967295u) > 0);
}

TEST(every_encoded_frame_parses_back) {
  char out[kFrameMax + 1];
  Frame frame;
  for (uint8_t label = 0; label < kLabelCount; ++label) {
    for (uint32_t confidence = 0; confidence <= 1000; confidence += 125) {
      const size_t length = encodeResult(out, sizeof(out), "65535-123456", labelAt(label),
                                         static_cast<uint16_t>(confidence), confidence * 7);
      CHECK(length > 0 && out[length - 1] == '\n');
      CHECK(parseFrame(out, length - 1, frame));
      CHECK_EQ(frame.label, labelAt(label));
      CHECK_EQ(frame.confidencePermille, confidence);
      CHECK_EQ(frame.elapsedMs, confidence * 7);
      CHECK_STR(frame.eventId, "65535-123456");
    }
  }
}

TEST(line_reader_reassembles_and_resyncs) {
  const std::string stream = std::string("noise\r\n") + "$CLS,17-4" + "$CLS,17-42*5D\r\n" + "junk$PNG*59\n" + "$" +
                             std::string(200, 'x') + "\n$PNG*59\n";
  LineReader reader;
  std::string seen;
  for (size_t i = 0; i < stream.size(); ++i) {
    if (!reader.feed(stream[i])) continue;
    Frame frame;
    if (parseFrame(reader.line(), reader.length(), frame)) {
      seen += frame.type == FrameType::Classify ? "C" : frame.type == FrameType::Ping ? "P" : "?";
    } else {
      seen += "x";
    }
  }
  CHECK_STR(seen, "CPP");  // the cut-off frame and the 200-byte run never surface as lines
}

TEST(line_reader_accepts_the_longest_frame) {
  char out[kFrameMax + 1];
  const size_t length = encodeResult(out, sizeof(out), std::string(23, 'Z').c_str(), Label::NonRecyclable, 1000, 4294967295u);
  LineReader reader;
  bool complete = false;
  for (size_t i = 0; i < length; ++i) complete = reader.feed(out[i]);
  CHECK(complete);
  Frame frame;
  CHECK(parseFrame(reader.line(), reader.length(), frame));
}
