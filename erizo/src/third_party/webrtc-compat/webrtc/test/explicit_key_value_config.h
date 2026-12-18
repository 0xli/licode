#pragma once

#include <memory>
#include <string>

#include "absl/strings/string_view.h"

namespace webrtc {

class FieldTrialsView;

namespace test {

class ExplicitKeyValueConfig {
 public:
  explicit ExplicitKeyValueConfig(const std::string& s);
  ~ExplicitKeyValueConfig();
  std::string Lookup(absl::string_view key) const;
  const FieldTrialsView* field_trials() const;
  const std::string& trials() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace test
}  // namespace webrtc
