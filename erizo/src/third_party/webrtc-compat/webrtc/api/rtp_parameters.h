#pragma once

#include <string>

namespace webrtc {

struct RtpExtension {
  RtpExtension() : id(0), encrypt(false) {}
  std::string uri;
  int id;
  bool encrypt;
};

}  // namespace webrtc
