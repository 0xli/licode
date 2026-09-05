# Licode Build and Setup Guide for Ubuntu 22.04 LTS

This document details the modifications and setup required to compile, build, and run Licode (specifically Erizo and its services) on **Ubuntu 22.04 LTS (Jammy Jellyfish)**.

---

## 1. Summary of Issues & Root Causes

Ubuntu 22.04 ships with updated compiler toolchains, newer system libraries, and OpenSSL 3.0, which introduce several breaking changes for Licode's native components:

1. **Missing System Dependencies & Stale CMake Cache**
   - The build previously failed with `srtp2/srtp.h: No such file or directory`.
   - Stale CMake cache in `erizo/build/debug/CMakeCache.txt` was pointing to a non-existent static library path (`build/libdeps/build/lib/libsrtp2.a`), preventing CMake from finding installed headers and libraries.
   - Required system development libraries were missing: `libsrtp2-dev`, `libnice-dev`, `libavutil-dev`, `libavcodec-dev`, `libavformat-dev`, `libswresample-dev`, `libswscale-dev`, `libopus-dev`, and `libvpx-dev`.

2. **`libnice` 0.1.18 API Breaking Change**
   - In `libnice` 0.1.18+ on Ubuntu 22.04, the internal `turn` struct pointer was removed from `NiceCandidate`.
   - In `erizo/src/erizo/LibNiceConnection.cpp`, code accessing `cand->turn->server` failed to compile. The destination variable `turnAddres` was unused dead code.

3. **FFmpeg 4.4+ Modernization**
   - `rc_buffer_aggressivity` was removed from `AVCodecContext` in modern `libavcodec` (>= 57).
   - Legacy constants `PIX_FMT_YUV420P` and `CODEC_FLAG_GLOBAL_HEADER` were deprecated/removed in favor of `AV_PIX_FMT_YUV420P` and `AV_CODEC_FLAG_GLOBAL_HEADER`.
   - C++ standard macro `-D__STDC_CONSTANT_MACROS` is required when including FFmpeg headers from C++.

4. **OpenSSL 3.0 / Node.js Compatibility**
   - Node 17+ enforces OpenSSL 3.0 cryptographic restrictions. Webpack in `erizo_controller` fails with `ERR_OSSL_EVP_UNSUPPORTED` unless `NODE_OPTIONS=--openssl-legacy-provider` is exported.

5. **CMake Thread Linking and Build Targets**
   - Modern CMake requires explicitly finding and linking `Threads::Threads` when compiling multi-threaded targets like tests.
   - Building the entire project (`make -jN`) attempts to build `tests` before test frameworks (gtest/gmock) are generated. The `installErizo.sh` script needed to target the `erizo` library explicitly (`./buildProject.sh erizo`).

6. **Node Version Management (NVM) in Nuve**
   - `nuve/initNuve.sh` lacked `nvm use`, which caused `nuve.js` to execute under the system-wide Node version rather than the Node version specified in `.nvmrc` (v20.18.1).

7. **Port 3000 Collision**
   - Licode Nuve defaults to port 3000. If other services (such as Next.js or other PM2 applications) are already using port 3000, Nuve fails with `EADDRINUSE`.
   - Reconfiguring `config.nuve.port = 3002` and `config.basicExample.nuveUrl = 'http://localhost:3002/'` cleanly circumvents the conflict without disturbing existing host applications.

---

## 2. File Changes Made

### 1. `erizo/src/CMakeLists.txt`
- Updated `cmake_minimum_required` to `3.12`.
- Added `find_package(Threads REQUIRED)`.
- Added `-DPIX_FMT_YUV420P=AV_PIX_FMT_YUV420P -DCODEC_FLAG_GLOBAL_HEADER=AV_CODEC_FLAG_GLOBAL_HEADER -D__STDC_CONSTANT_MACROS` to `ERIZO_CMAKE_CXX_FLAGS`.

### 2. `erizo/src/erizo/LibNiceConnection.cpp`
- Removed obsolete reading of `cand->turn->server` for `NICE_CANDIDATE_TYPE_RELAYED`, matching `libnice` 0.1.18+ API.

### 3. `erizo/src/erizo/media/codecs/VideoCodec.cpp`
- Wrapped `coder_context_->rc_buffer_aggressivity` and `next_coder_context_->rc_buffer_aggressivity` with `#if LIBAVCODEC_VERSION_MAJOR < 57` to maintain compatibility with modern FFmpeg while preserving backward compatibility.

### 4. `erizo/src/test/CMakeLists.txt`
- Added `find_package(Threads REQUIRED)`.
- Linked `Threads::Threads` to the test executable: `target_link_libraries(tests PRIVATE Threads::Threads)`.

### 5. `scripts/installErizo.sh`
- Exported `NODE_OPTIONS=--openssl-legacy-provider` at the top of the script.
- Specified the `erizo` target when calling `./buildProject.sh erizo $FAST_MAKE` in both `install_erizo` and `install_erizo_release`.

### 6. `scripts/installUbuntuDeps.sh`
- Updated default GCC version detection to GCC 12 for Ubuntu 22.04.

### 7. `nuve/initNuve.sh`
- Added `nvm use` before launching `node nuve.js &`, matching `initErizo_controller.sh` and `initErizo_agent.sh`.

### 8. `.gitignore`
- Added `erizo/Find*.cmake` so Conan-generated find scripts are not tracked in git.

### 9. `licode_config.js`
- Set `config.nuve.port = 3002;` (changed from 3000).
- Set `config.basicExample.nuveUrl = 'http://localhost:3002/';` (changed from `http://localhost:3000/`).

---

## 3. How to Build & Run on Ubuntu 22.04

### Step 1: Install System Dependencies
```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential gcc-12 g++-12 cmake pkg-config \
  libsrtp2-dev libnice-dev \
  libavutil-dev libavcodec-dev libavformat-dev libswresample-dev libswscale-dev \
  libopus-dev libvpx-dev libssl-dev libglib2.0-dev libboost-all-dev
```

### Step 2: Clean Stale CMake Cache (if previously attempted)
```bash
rm -rf erizo/build/debug/CMakeCache.txt erizo/build/debug/CMakeFiles
rm -rf erizo/build/release/CMakeCache.txt erizo/build/release/CMakeFiles
```

### Step 3: Compile Erizo
```bash
./scripts/installErizo.sh
```

### Step 4: Configure Port (if port 3000 is occupied)
In `licode_config.js`:
```javascript
config.nuve.port = 3002;
config.basicExample.nuveUrl = 'http://localhost:3002/';
```

### Step 5: Start Licode
Ensure MongoDB and RabbitMQ are running:
```bash
sudo systemctl start mongod
sudo systemctl start rabbitmq-server
```

Then initialize Licode services:
```bash
./scripts/initLicode.sh
```

And run the basic example:
```bash
./scripts/initBasicExample.sh
```
