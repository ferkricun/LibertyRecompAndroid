/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <new>
#include <string>

#include <rex/assert.h>
#include <rex/audio/conversion.h>
#include <rex/audio/flags.h>
#include <rex/audio/sdl/sdl_audio_driver.h>
#include <rex/cvar.h>
#include <rex/dbg.h>
#include <rex/logging.h>
#include <rex/perf/counter.h>
#include <SDL3/SDL.h>

REXCVAR_DEFINE_BOOL(audio_mute, false, "Audio", "Mute audio output");
REXCVAR_DEFINE_BOOL(audio_report_health, false, "Audio",
                    "Report audio queue health every ten seconds, including zero underruns");
REXCVAR_DEFINE_BOOL(audio_report_queue_timing, false, "Audio",
                    "Report SDL request bursts, producer gaps and queue/credit counts; diagnostic only")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(audio_low_latency, false, "Audio",
                    "Android: open AAudio in low-latency (MMAP) mode. Its buffer is a couple of "
                    "2 ms bursts, so any scheduling hiccup becomes a gap; the normal mode buffers "
                    "tens of milliseconds")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace rex::audio::sdl {

namespace {

uint64_t QueueTimestampUs(std::chrono::steady_clock::time_point now) {
  return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
      now.time_since_epoch()).count());
}

struct SDLSubsystemResult {
  bool success = false;
  std::string error;
};

void SDLCALL InitializeAudioSubsystem(void* userdata) {
  auto* result = static_cast<SDLSubsystemResult*>(userdata);
  result->success = SDL_InitSubSystem(SDL_INIT_AUDIO);
  if (!result->success) {
    result->error = SDL_GetError();
  }
}

void SDLCALL ShutdownAudioSubsystem(void*) {
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

}  // namespace

SDLAudioDriver::SDLAudioDriver(memory::Memory* memory, rex::thread::Semaphore* semaphore)
    : AudioDriver(memory), semaphore_(semaphore) {}

SDLAudioDriver::~SDLAudioDriver() {
  assert_true(frames_queued_.empty());
  assert_true(frames_unused_.empty());
}

bool SDLAudioDriver::Initialize() {
  // Prevent SDL from interfering with timer resolution (causes FPS drops)
  SDL_SetHintWithPriority(SDL_HINT_TIMER_RESOLUTION, "0", SDL_HINT_OVERRIDE);

  // Set audio category for proper OS audio handling
  SDL_SetHint(SDL_HINT_AUDIO_CATEGORY, "playback");
  SDL_SetHint(SDL_HINT_ANDROID_LOW_LATENCY_AUDIO, REXCVAR_GET(audio_low_latency) ? "1" : "0");

  // Set app name for audio device identification
  SDL_SetAppMetadataProperty(SDL_PROP_APP_METADATA_NAME_STRING, "rexglue");

  SDLSubsystemResult subsystem_result;
  if (SDL_IsMainThread()) {
    InitializeAudioSubsystem(&subsystem_result);
  } else if (!SDL_RunOnMainThread(InitializeAudioSubsystem, &subsystem_result, true)) {
    REXAPU_ERROR(
        "SDL_RunOnMainThread() for audio initialization failed: {}; using paced silent "
        "fallback",
        SDL_GetError());
    silent_fallback_ = true;
    return true;
  }
  if (!subsystem_result.success) {
    REXAPU_ERROR("SDL_InitSubSystem(SDL_INIT_AUDIO) failed: {}; using paced silent fallback",
                 subsystem_result.error);
    silent_fallback_ = true;
    return true;
  }
  sdl_initialized_ = true;

  SDL_AudioSpec desired_spec = {};
  SDL_AudioSpec obtained_spec = {};
  SDL_AudioSpec preferred_spec = {};
  desired_spec.freq = frame_frequency_;
  desired_spec.format = SDL_AUDIO_F32LE;
  if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &preferred_spec, nullptr)) {
    REXAPU_INFO("Default playback device '{}' prefers {} Hz, {} channels, format {}",
                SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK), preferred_spec.freq,
                preferred_spec.channels, uint32_t(preferred_spec.format));
  } else {
    REXAPU_WARN("SDL_GetAudioDeviceFormat() before open failed: {}", SDL_GetError());
  }

  // The callback can provide either the guest's six channels or its existing
  // stereo downmix. Select stereo before opening stereo-only devices so
  // CoreAudio never has to start an unsupported six-channel queue merely to
  // discover the physical layout.
  const bool prefer_stereo = preferred_spec.channels > 0 && preferred_spec.channels < 6;
  desired_spec.channels = prefer_stereo ? 2 : frame_channels_;
  sdl_device_channels_ = desired_spec.channels;
  sdl_stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &desired_spec,
                                          SDLCallback, this);
  if (!sdl_stream_) {
    if (desired_spec.channels != 2) {
      REXAPU_WARN("SDL_OpenAudioDeviceStream() for {} channels failed: {}; retrying stereo",
                  desired_spec.channels, SDL_GetError());
      desired_spec.channels = 2;
      sdl_device_channels_ = 2;
      sdl_stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &desired_spec,
                                              SDLCallback, this);
    }
    if (!sdl_stream_) {
      REXAPU_ERROR(
          "SDL_OpenAudioDeviceStream() stereo fallback failed: {}; using paced silent "
          "fallback",
          SDL_GetError());
      silent_fallback_ = true;
      return true;
    }
  }

  SDL_AudioDeviceID sdl_device = SDL_GetAudioStreamDevice(sdl_stream_);
  if (!sdl_device) {
    REXAPU_ERROR("SDL_GetAudioStreamDevice() failed: {}; using paced silent fallback",
                 SDL_GetError());
    SDL_DestroyAudioStream(sdl_stream_);
    sdl_stream_ = nullptr;
    silent_fallback_ = true;
    return true;
  }

  if (!SDL_GetAudioDeviceFormat(sdl_device, &obtained_spec, NULL)) {
    REXAPU_WARN("SDL_GetAudioDeviceFormat() failed: {}", SDL_GetError());
    obtained_spec = desired_spec;
  }

  REXAPU_INFO(
      "Opened playback stream with {} input channels; device is {} Hz, {} channels, "
      "format {}",
      desired_spec.channels, obtained_spec.freq, obtained_spec.channels,
      uint32_t(obtained_spec.format));

  // Allocate the normal credit-backed pool before starting playback. The
  // FIFO and free list need no allocator calls for normal steady-state use.
  frames_unused_.reserve(kFramePoolCapacity);
  const int reserve_frames = std::clamp(REXCVAR_GET(audio_maxqframes), 1, int(kFramePoolCapacity));
  for (int i = 0; i < reserve_frames; ++i) {
    auto* frame = new (std::nothrow) float[frame_samples_];
    if (!frame) break;  // Existing on-demand allocation remains the fallback.
    frames_unused_.push_back(frame);
  }

  if (!SDL_ResumeAudioStreamDevice(sdl_stream_)) {
    REXAPU_ERROR("SDL_ResumeAudioStreamDevice() failed: {}; using paced silent fallback",
                 SDL_GetError());
    SDL_DestroyAudioStream(sdl_stream_);
    sdl_stream_ = nullptr;
    silent_fallback_ = true;
    return true;
  }

  return true;
}

void SDLAudioDriver::SubmitFrame(uint32_t frame_ptr) {
  if (silent_fallback_) {
    rex::thread::Sleep(std::chrono::microseconds(silent_frame_duration_microseconds_));
    const bool released = semaphore_->Release(1, nullptr);
    assert_true(released);
    return;
  }

  const auto input_frame = memory_->TranslateVirtual<float*>(frame_ptr);
  float* output_frame = nullptr;
  {
    std::unique_lock<std::mutex> guard(frames_mutex_);
    if (!frames_unused_.empty()) {
      output_frame = frames_unused_.back();
      frames_unused_.pop_back();
    }
  }
  // Allocate only when the pool is empty, without blocking the output callback.
  if (!output_frame) {
    output_frame = new float[frame_samples_];
  }
  std::memcpy(output_frame, input_frame, frame_samples_ * sizeof(float));

  size_t depth;
  {
    std::unique_lock<std::mutex> guard(frames_mutex_);
    frames_queued_.push(output_frame);
    depth = frames_queued_.size();
    if (REXCVAR_GET(audio_report_queue_timing))
      queue_timing_.Submit(QueueTimestampUs(std::chrono::steady_clock::now()), depth);
  }
  PROFILE_BUFFER_QUEUE_DEPTH(static_cast<int64_t>(depth));
  (void)depth;
}

void SDLAudioDriver::Pause() {
  if (!sdl_stream_) {
    FlushQueuedFrames();
    return;
  }
  if (!SDL_PauseAudioStreamDevice(sdl_stream_)) {
    REXAPU_WARN("SDL_PauseAudioStreamDevice() failed: {}", SDL_GetError());
  }
  Flush();
}

void SDLAudioDriver::Resume() {
  if (sdl_stream_ && !SDL_ResumeAudioStreamDevice(sdl_stream_)) {
    REXAPU_WARN("SDL_ResumeAudioStreamDevice() failed: {}", SDL_GetError());
  }
}

void SDLAudioDriver::Flush() {
  if (!sdl_stream_) {
    FlushQueuedFrames();
    return;
  }
  if (!SDL_LockAudioStream(sdl_stream_)) {
    REXAPU_WARN("SDL_LockAudioStream() failed while flushing: {}", SDL_GetError());
    return;
  }
  FlushQueuedFrames();
  if (!SDL_ClearAudioStream(sdl_stream_)) {
    REXAPU_WARN("SDL_ClearAudioStream() failed: {}", SDL_GetError());
  }
  SDL_UnlockAudioStream(sdl_stream_);
}

void SDLAudioDriver::FlushQueuedFrames() {
  std::unique_lock<std::mutex> guard(frames_mutex_);
  queue_timing_.Reset();
  while (!frames_queued_.empty()) {
    frames_unused_.push_back(frames_queued_.front());
    frames_queued_.pop();
  }
}

void SDLAudioDriver::Shutdown() {
  silent_fallback_ = false;
  if (sdl_stream_) {
    SDL_DestroyAudioStream(sdl_stream_);
    sdl_stream_ = nullptr;
  }
  if (sdl_initialized_) {
    if (SDL_IsMainThread()) {
      ShutdownAudioSubsystem(nullptr);
    } else if (!SDL_RunOnMainThread(ShutdownAudioSubsystem, nullptr, true)) {
      REXAPU_ERROR("SDL_RunOnMainThread() for audio shutdown failed: {}", SDL_GetError());
    }
    sdl_initialized_ = false;
  }
  std::unique_lock<std::mutex> guard(frames_mutex_);
  while (!frames_unused_.empty()) {
    delete[] frames_unused_.back();
    frames_unused_.pop_back();
  }
  while (!frames_queued_.empty()) {
    delete[] frames_queued_.front();
    frames_queued_.pop();
  }
}

void SDLAudioDriver::SDLCallback(void* userdata, SDL_AudioStream* stream, int additional_amount,
                                 [[maybe_unused]] int total_amount) {
  SCOPE_profile_cpu_f("apu");
  if (!userdata || !stream) {
    REXAPU_ERROR("SDLAudioDriver::SDLCallback called with nullptr.");
    return;
  }
  const auto driver = static_cast<SDLAudioDriver*>(userdata);
  const int sample_count =
      static_cast<int>(channel_samples_ * std::max<uint8_t>(driver->sdl_device_channels_, 1));
  const int len = static_cast<int>(sizeof(float) * sample_count);
  // A small batch amortizes stream insertion, queue locking and producer
  // notifications when the device requests several blocks at once. Never
  // batch missing blocks: give a late producer another chance after each one.
  constexpr int kBatchBlocks = 4;
  float* data = SDL_stack_alloc(float, sample_count * kBatchBlocks);
  if (!data) {
    REXAPU_ERROR("SDLAudioDriver::SDLCallback failed to allocate {} samples", sample_count);
    return;
  }
  // SDL serializes callbacks for a stream. Never keep the producer's queue
  // mutex across conversion, SDL calls, logging or semaphore notification.
  const auto now = std::chrono::steady_clock::now();
  const bool timing = REXCVAR_GET(audio_report_queue_timing);
  if (now >= driver->next_report_) {
    size_t depth;
    AudioQueueWindow window;
    {
      std::unique_lock<std::mutex> guard(driver->frames_mutex_);
      depth = driver->frames_queued_.size();
      if (timing) window = driver->queue_timing_.TakeWindow();
    }
    if (timing) {
      REXAPU_WARN("audio-queue: submissions={} callbacks={} requested_blocks={} max_requested={} "
                  "empty_at_entry={} starved_callbacks={} real_dequeued={} silence_blocks={} "
                  "released_credits={} max_submit_gap_us={} max_callback_gap_us={} "
                  "max_entry_depth={} max_submit_depth={} depth={}",
                  window.submissions, window.callbacks, window.requested_blocks,
                  window.max_requested, window.empty_at_entry, window.starved_callbacks,
                  window.real_dequeued, window.silence_blocks, window.released_credits,
                  window.max_submit_gap_us, window.max_callback_gap_us, window.max_entry_depth,
                  window.max_submit_depth, depth);
    }
    if (driver->silent_fills_ || REXCVAR_GET(audio_report_health)) {
      REXAPU_WARN("audio: {} of {} blocks were silence (no guest frame ready), {} queued",
                  driver->silent_fills_, driver->silent_fills_ + driver->filled_, depth);
    }
    driver->silent_fills_ = driver->filled_ = 0;
    driver->next_report_ = now + std::chrono::seconds(10);
  }
  const uint64_t requested_blocks = timing && additional_amount > 0
      ? uint64_t(1 + (additional_amount - 1) / len) : 0;
  uint64_t entry_depth = 0, total_ready = 0, total_silence = 0, total_released = 0;
  bool first_batch = true;
  while (additional_amount > 0) {
    std::array<float*, kBatchBlocks> buffers{};
    // Ceiling division without overflow. The original callback also rounds
    // the device request up to a whole guest block.
    const int requested = std::min(kBatchBlocks, 1 + (additional_amount - 1) / len);
    int ready = 0;
    {
      std::unique_lock<std::mutex> guard(driver->frames_mutex_);
      if (timing && first_batch) {
        entry_depth = driver->frames_queued_.size();
        first_batch = false;
      }
      while (ready < requested && !driver->frames_queued_.empty()) {
        buffers[ready++] = driver->frames_queued_.front();
        driver->frames_queued_.pop();
      }
    }
    const int blocks = std::max(1, ready);
    if (timing) {
      total_ready += ready;
      total_silence += !ready;
    }
    if (!ready) {
      ++driver->silent_fills_;
      std::memset(data, 0, len);
    } else {
      driver->filled_ += ready;
      for (int i = 0; i < ready; ++i) {
        float* destination = data + i * sample_count;
        if (REXCVAR_GET(audio_mute)) {
          std::memset(destination, 0, len);
        } else {
          switch (driver->sdl_device_channels_) {
            case 2:
              conversion::sequential_6_BE_to_interleaved_2_LE(
                  destination, buffers[i], channel_samples_);
              break;
            case 6:
              conversion::sequential_6_BE_to_interleaved_6_LE(
                  destination, buffers[i], channel_samples_);
              break;
            default:
              assert_unhandled_case(driver->sdl_device_channels_);
              std::memset(destination, 0, len);
              break;
          }
        }
      }
    }
    // The converted PCM now lives in the callback's private scratch. Return
    // guest credits before entering SDL so production can overlap its work.
    if (ready) {
      {
        std::unique_lock<std::mutex> guard(driver->frames_mutex_);
        for (int i = 0; i < ready; ++i) {
          driver->frames_unused_.push_back(buffers[i]);
        }
      }
      // Return exactly the credits for real dequeued blocks. Silence never
      // creates credits; a failed SDL submission still consumed these blocks.
      const bool released = driver->semaphore_->Release(ready, nullptr);
      assert_true(released);
      if (timing && released) total_released += ready;
    }
    const bool submitted = SDL_PutAudioStreamData(stream, data, blocks * len);
    if (!submitted) {
      REXAPU_ERROR("SDL_PutAudioStreamData() failed: {}", SDL_GetError());
      break;
    }
    additional_amount -= blocks * len;
  }
  if (requested_blocks) {
    std::unique_lock<std::mutex> guard(driver->frames_mutex_);
    driver->queue_timing_.Callback(QueueTimestampUs(now), requested_blocks, entry_depth,
                                   total_ready, total_silence, total_released);
  }
  SDL_stack_free(data);
}

}  // namespace rex::audio::sdl
