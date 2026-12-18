#!/usr/bin/env bash
# Reproducible WebRTC M159 build for Licode lab/webrtc-26.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAB="$(cd "$ROOT/../.." && pwd)"
DEPOT_TOOLS="${LAB}/toolchains/depot_tools"
CHECKOUT="${LICODE_WEBRTC_CHECKOUT:-$LAB/libwebrtc}"
PREFIX="${LICODE_WEBRTC_ROOT:-$LAB/libwebrtc-prefix}"
LOG_DIR="${LAB}/logs"
MANIFEST_SRC="$ROOT/erizo/src/third_party/webrtc-m159.manifest"
BRANCH_HEAD=8154
JOBS="${WEBRTC_NINJA_JOBS:-4}"

mkdir -p "$LOG_DIR" "$PREFIX"
export PATH="$DEPOT_TOOLS:$PATH"

if [[ ! -x "$DEPOT_TOOLS/fetch" ]]; then
  echo "depot_tools missing at $DEPOT_TOOLS" >&2
  exit 1
fi

if [[ ! -d "$CHECKOUT/src/.git" ]]; then
  mkdir -p "$CHECKOUT"
  (cd "$CHECKOUT" && fetch --nohooks --no-history webrtc)
fi

cd "$CHECKOUT/src"
git fetch --depth 1 origin "refs/branch-heads/${BRANCH_HEAD}"
git checkout --detach FETCH_HEAD
COMMIT="$(git rev-parse HEAD)"
EXPECTED="$(awk -F= '/^WEBRTC_COMMIT=/{print $2}' "$MANIFEST_SRC")"
if [[ -n "$EXPECTED" && "$COMMIT" != "$EXPECTED" ]]; then
  echo "Pinned commit mismatch: got $COMMIT expected $EXPECTED" >&2
  exit 1
fi
cd "$CHECKOUT"
gclient sync -D --no-history --with_branch_heads
cd "$CHECKOUT/src"

# Clang + GNU libstdc++ does not export ::nullptr_t from <stddef.h>.
# M159 ssl_stream_adapter.h uses the unqualified name; qualify it.
python3 - <<'PY'
from pathlib import Path
p = Path("rtc_base/ssl_stream_adapter.h")
text = p.read_text()
old = "      nullptr_t /*field_trials*/) {"
new = "      std::nullptr_t /*field_trials*/) {"
if old in text:
    p.write_text(text.replace(old, new, 1))
elif new not in text:
    raise SystemExit("expected nullptr_t site missing in rtc_base/ssl_stream_adapter.h")
PY

# Clang + libstdc++ 15 rejects optional::emplace() for RtpStreamConfig::Rtx
# because is_constructible_v is false even though default construction works.
python3 - <<'PY'
from pathlib import Path
p = Path("call/rtp_config.cc")
text = p.read_text()
old = """    auto& stream_config_rtx = stream_config.rtx.emplace();
    stream_config_rtx.ssrc = rtx.ssrcs[index];
    stream_config_rtx.payload_type = rtx.payload_type;
"""
new = """    RtpStreamConfig::Rtx stream_config_rtx;
    stream_config_rtx.ssrc = rtx.ssrcs[index];
    stream_config_rtx.payload_type = rtx.payload_type;
    stream_config.rtx = stream_config_rtx;
"""
if old in text:
    p.write_text(text.replace(old, new, 1))
elif new not in text:
    raise SystemExit("expected optional emplace site missing in call/rtp_config.cc")
PY


GN_ARGS=(
  is_debug=false
  is_component_build=false
  rtc_include_tests=false
  rtc_build_examples=false
  rtc_build_tools=false
  rtc_use_h264=false
  use_custom_libcxx=false
  use_rtti=true
  treat_warnings_as_errors=false
  is_clang=true
  use_lld=true
  symbol_level=1
  rtc_rust=false
  use_sysroot=false
)

gn gen out/Release --args="${GN_ARGS[*]}"
ninja -C out/Release -j "$JOBS" webrtc field_trials

# Collect the complete static archive and the Abseil archives produced by GN.
mkdir -p "$PREFIX/lib" "$PREFIX/include" "$PREFIX/gen"
if [[ -f out/Release/obj/libwebrtc.a ]]; then
  cp -f out/Release/obj/libwebrtc.a "$PREFIX/lib/libwebrtc.a"
elif [[ -f out/Release/libwebrtc.a ]]; then
  cp -f out/Release/libwebrtc.a "$PREFIX/lib/libwebrtc.a"
else
  echo "libwebrtc.a not found after ninja webrtc" >&2
  find out/Release -name 'libwebrtc*.a' | head
  exit 1
fi

# Headers: WebRTC sources, generated GN headers, and bundled Abseil.
# Keep Abseil nested under include/third_party/abseil-cpp so a second
# rsync cannot --delete the WebRTC headers already exported.
rsync -a --delete --exclude 'out/' --include '*/' --include '*.h' --include '*.inc' --exclude '*' ./ "$PREFIX/include/"
rsync -a --delete --include '*/' --include '*.h' --include '*.inc' --exclude '*' out/Release/gen/ "$PREFIX/gen/"
if [[ -d third_party/abseil-cpp ]]; then
  mkdir -p "$PREFIX/include/third_party/abseil-cpp"
  rsync -a --delete --include '*/' --include '*.h' --include '*.inc' --exclude '*' third_party/abseil-cpp/ "$PREFIX/include/third_party/abseil-cpp/"
fi

# FieldTrials is a public M159 API used by the adapter, but the complete
# webrtc archive does not absorb api:field_trials.
if [[ -f out/Release/obj/api/field_trials/field_trials.o ]]; then
  cp -f out/Release/obj/api/field_trials/field_trials.o "$PREFIX/lib/field_trials.o"
else
  echo "field_trials.o not found after ninja field_trials" >&2
  exit 1
fi
if [[ -f out/Release/obj/api/libfield_trials.a ]]; then
  cp -f out/Release/obj/api/libfield_trials.a "$PREFIX/lib/libfield_trials.a"
fi

# Abseil static libraries, if the complete webrtc archive did not absorb them.
find out/Release/obj/third_party/abseil-cpp -name '*.a' -exec cp -f {} "$PREFIX/lib/" \; || true

{
  echo "milestone=159"
  echo "branch_head=${BRANCH_HEAD}"
  echo "commit=${COMMIT}"
  echo "checkout=${CHECKOUT}/src"
  echo "prefix=${PREFIX}"
  echo "gn_args=${GN_ARGS[*]}"
  echo "local_patch=scripts/m159-libstdcxx-nullptr_t.patch,scripts/m159-libstdcxx-optional-emplace.patch"
  echo "library=${PREFIX}/lib/libwebrtc.a"
  echo "field_trials=${PREFIX}/lib/field_trials.o"
  echo "built_at=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "clang=$("$CHECKOUT/src/third_party/llvm-build/Release+Asserts/bin/clang++" --version | head -1)"
  ls -l "$PREFIX/lib" | sed 's/^/lib: /'
} | tee "$PREFIX/WEBRTC-BUILD-MANIFEST.txt" "$ROOT/WEBRTC-BUILD-MANIFEST.txt" "$LOG_DIR/webrtc-build-manifest.txt"

echo "WebRTC prefix ready at $PREFIX"
