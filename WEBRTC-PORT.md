# lab/webrtc-26 WebRTC port notes

## Inventory of WebRTC usage in this fork

Erizo owns ICE, DTLS, SDP, forwarding, and selected-candidate handling. The vendored 2022 WebRTC subset was used only for:

- Receive-side REMB: `RemoteBitrateEstimatorAbsSendTime`, `RemoteBitrateEstimatorSingleStream`, `RemoteBitrateObserver`, `Clock`
- RTP header parsing: `RtpHeaderExtensionMap`, `RtpPacketReceived`, abs-send-time / transport-cc extensions
- Send-side GoogCC pieces: `SendSideBandwidthEstimation`, `AcknowledgedBitrateEstimatorInterface`, `TransportFeedbackAdapter`, `rtcp::TransportFeedback`
- Field trials: `test::ExplicitKeyValueConfig`
- ULPFEC receive: `UlpfecReceiver`, `RecoveredPacketReceiver` in `FecReceiverHandler` and recorder `ExternalOutput`
- Logging shim: `rtc::LogMessage`

## Pin

- Milestone: M159
- Ref: `refs/branch-heads/8154`
- Commit: `e4a7ca72d35873b589b3b5cb85bb016c60b2534d`
- Build: `scripts/build-libwebrtc.sh` (depot_tools, GN/Ninja targets `webrtc` and `field_trials`, `use_custom_libcxx=false`, `use_rtti=true`, `rtc_rust=false`, `use_sysroot=false`)
- Prefix: `~/.local/share/licode-node26-lab/libwebrtc-prefix`
- Compiler recorded in the manifest: Chromium clang 24

## Adapter boundary

`erizo/src/third_party/webrtc-compat/` keeps the 2022 include paths and signatures used by Erizo, including recorder FEC in `ExternalOutput`. `erizo/src/erizo/webrtc_adapter/` implements those types against M159 through an opaque `licode_m159` bridge.

Erizo translation units include only the compat headers and Abseil. M159 headers stay inside `m159_impl.cpp`. CMake builds `liblicode_m159.so` with Chromium LLD, hides `libwebrtc.a` symbols, and exports only the bridge. That keeps the 2022 `webrtc::` names from colliding with M159 at link time.

ULPFEC: Erizo still checks `AddReceivedRedPacket(...) == 0`. The adapter maps M159 `true` (accepted) to `false` so that check continues to call `ProcessReceivedFec()`. The ffmpeg checkout still has those 2022 ULPFEC lines.

## Host 188

- C++20 is required by M159 headers (`std::span`).
- Boost 1.90: `io_context`, `executor_work_guard`, `boost::asio::dispatch`, resolver `resolve(...).begin()->endpoint()`.
- Abseil headers come from the pinned WebRTC prefix. Ubuntu 26.04 on this host has no `/usr/include` libabsl-dev.
- Shared `erizo/src/CMakeLists.txt` still has the original Libav discovery block so `lab/ffmpeg-26` can keep `find_package(FFmpeg REQUIRED)` at integration.
- Chromium objects in `libwebrtc.a` are LLVM bitcode. Link the adapter library with Chromium LLD.

## First errors and fixes

- Adapter `RbeHolder` default-constructed `webrtc::Environment`, whose default constructor is deleted. `RbeCreate` now builds the environment with `EnvironmentFactory` first.
- `Worker.cpp`: Boost 1.90 removed `io_context::dispatch`. Replaced with `boost::asio::dispatch(service_, ...)`.
- First `ninja webrtc` failed in `third_party/rust/chromium_crates_io/vendor/cxx-v1/src/cxx.cc` because `use_custom_libcxx=false` compiled against the Bullseye sysroot libstdc++ 10. Rebuild with `rtc_rust=false` so the pinned archive stays on the GNU libstdc++ ABI used by Erizo.
- Retry with `rtc_rust=false` failed in `rtc_base/copy_on_write_buffer.cc`: Bullseye libstdc++ 10 has no `std::make_unique_for_overwrite`. Probe with `use_sysroot=false` compiled that TU against host libstdc++ 15. The reproducible GN args now include `use_sysroot=false`.
- Rebuild with `use_sysroot=false` compiled `copy_on_write_buffer.cc`, then failed in `rtc_base/ssl_stream_adapter.h`: Clang's `<stddef.h>` plus GNU libstdc++ 15 does not export global `nullptr_t`. The build script qualifies that one M159 use as `std::nullptr_t` (`scripts/m159-libstdcxx-nullptr_t.patch`).
- Next rebuild compiled the SSL adapter, then failed in `call/rtp_config.cc`: Clang + libstdc++ 15 reports `RtpStreamConfig::Rtx` as not `is_constructible_v`, so `optional::emplace()` does not match. Direct default construction of `Rtx` succeeds. The build script assigns a constructed `Rtx` instead (`scripts/m159-libstdcxx-optional-emplace.patch`). Chromium libc++ compiles the original sources, but Erizo links Boost.Thread built for libstdc++, so the pinned archive stays on GNU libstdc++.
- Adapter smoke compile succeeded, then GNU `ld.bfd` failed to read Chromium bitcode objects (`unknown architecture of input file`). The adapter library is now linked with Chromium LLD.
- Linking adapter objects directly against `libwebrtc.a` produced multiple-definition errors for `RtpHeaderExtensionMap`, `RtpPacketReceived`, receive-side estimators, `SendSideBandwidthEstimation`, and `TransportFeedbackAdapter`. Compat headers are now self-contained 2022 declarations, and M159 symbols stay hidden inside `liblicode_m159.so`.
- The complete `webrtc` archive does not absorb `api:field_trials`. The build script now also ninja-builds `field_trials` and exports `field_trials.o`.
- M159 `SendSideBandwidthEstimation::SetSendBitrate` logs through `event_log_` and crashes if that pointer is null under `NDEBUG`. The adapter now passes `RtcEventLogNull`.

## Standalone proof

- WebRTC-facing Erizo sources compiled against the compat headers: `BandwidthEstimationHandler.cpp`, `SenderBandwidthEstimantionHandler.cpp`, `FecReceiverHandler.cpp`, `RtpExtensionProcessor.cpp`, `WebRtcConnection.cpp`, `Worker.cpp`, `RtpSource.cpp`, `RtpSink.cpp`.
- `ExternalOutput.h` FEC probe compiled with the Erizo Boost future flags.
- Adapter smoke linked against `liblicode_m159.so` and ran: field-trial lookup, ULPFEC create, RTP parse, abs-send-time estimator, send-side `SetBitrates` (`target_bps=300000`), TWCC `AddPacket`. Logs: `logs/webrtc-prefix-compile.log`, `logs/webrtc-prefix-link.log`, `logs/webrtc-m159-bridge.log`.

## Remaining limits

- Full Erizo native configure still needs generated `conan_paths.cmake`.
- `ExternalOutput.cpp` in this checkout still uses FFmpeg 8-incompatible Libav APIs. That media port belongs to `lab/ffmpeg-26`. Combined native acceptance is reserved for integration.
- Recorder FEC signatures stay on the 2022 adapter so the ffmpeg-owned `ExternalOutput` lines can merge unchanged.
