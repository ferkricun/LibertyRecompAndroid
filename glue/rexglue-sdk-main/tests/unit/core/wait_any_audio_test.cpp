#include <catch2/catch_test_macros.hpp>
#include <rex/thread.h>
#include <chrono>
#include <thread>

using namespace std::chrono_literals;
using namespace rex::thread;

TEST_CASE("WaitAny consumes one ready credit in index order", "[thread][audio]") {
  auto first = Semaphore::Create(2, 4);
  auto second = Semaphore::Create(1, 4);
  REQUIRE(first);
  REQUIRE(second);
  WaitHandle* handles[] = {first.get(), second.get()};
  for (size_t expected : {size_t(0), size_t(0), size_t(1)}) {
    const auto result = WaitAny(handles, 2, false, 0ms);
    REQUIRE(result.first == WaitResult::kSuccess);
    REQUIRE(result.second == expected);
  }
  REQUIRE(WaitAny(handles, 2, false, 0ms).first == WaitResult::kTimeout);
}

TEST_CASE("WaitAny observes racing releases without losing credits", "[thread][audio]") {
  auto first = Semaphore::Create(0, 4);
  auto second = Semaphore::Create(0, 4);
  REQUIRE(first);
  REQUIRE(second);
  WaitHandle* handles[] = {first.get(), second.get()};
  for (int iteration = 0; iteration < 32; ++iteration) {
    bool released = false;
    std::thread producer([&] {
      if (iteration % 2) std::this_thread::yield();
      released = second->Release(2, nullptr);
    });
    const auto result = WaitAny(handles, 2, false, 1000ms);
    producer.join();
    REQUIRE(released);
    REQUIRE(result.first == WaitResult::kSuccess);
    REQUIRE(result.second == 1);
    REQUIRE(Wait(second.get(), false, 0ms) == WaitResult::kSuccess);
    REQUIRE(Wait(second.get(), false, 0ms) == WaitResult::kTimeout);
  }
}

TEST_CASE("WaitAll does not consume partial readiness", "[thread][audio]") {
  auto first = Semaphore::Create(1, 4);
  auto second = Semaphore::Create(0, 4);
  REQUIRE(first);
  REQUIRE(second);
  WaitHandle* handles[] = {first.get(), second.get()};
  REQUIRE(WaitAll(handles, 2, false, 0ms) == WaitResult::kTimeout);
  REQUIRE(second->Release(1, nullptr));
  REQUIRE(WaitAll(handles, 2, false, 100ms) == WaitResult::kSuccess);
  REQUIRE(WaitAny(handles, 2, false, 0ms).first == WaitResult::kTimeout);
}
