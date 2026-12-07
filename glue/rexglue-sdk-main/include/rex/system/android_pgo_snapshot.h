#pragma once
// One cumulative profile snapshot per library and PID. Publish by rename so
// adb never reads a partially rewritten .profraw. Recording build only.
#if defined(LIBERTY_PGO_GENERATE)
#include <android/log.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <thread>

extern "C" int __llvm_profile_write_file(void);
extern "C" void __llvm_profile_set_filename(const char*);

namespace rex::pgo {
static inline void RunSnapshotLoop(const char* library) {
  constexpr const char* directory = "/data/data/com.libertyrecomp/files/pgo";
  if (mkdir(directory, 0700) != 0 && errno != EEXIST) {
    __android_log_print(ANDROID_LOG_ERROR, "LibertyRecomp", "pgo: mkdir failed (%d)", errno);
    return;
  }
  char final_path[256], temp_path[256];
  const int n = std::snprintf(final_path, sizeof(final_path), "%s/%s-%d.profraw",
                              directory, library, int(getpid()));
  if (n < 0 || size_t(n) >= sizeof(final_path)) return;
  const int m = std::snprintf(temp_path, sizeof(temp_path), "%s.tmp", final_path);
  if (m < 0 || size_t(m) >= sizeof(temp_path)) return;
  __llvm_profile_set_filename(temp_path);
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(60));
    // Do not merge the cumulative counters into a prior dump.
    unlink(temp_path);
    const int result = __llvm_profile_write_file();
    const int publish = result == 0 ? std::rename(temp_path, final_path) : -1;
    __android_log_print(result == 0 && publish == 0 ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
                        "LibertyRecomp", "pgo: %s snapshot write=%d publish=%d",
                        library, result, publish);
  }
}
}
#endif
