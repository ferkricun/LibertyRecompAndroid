#include "native_owned_commands.h"

#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>

using namespace rex::graphics::gta4_native;

struct Command {
  uint32_t id;
  std::vector<uint32_t>* retired;
  Command(uint32_t id, std::vector<uint32_t>* retired) : id(id), retired(retired) {}
  ~Command() { retired->push_back(id); }
};

int main() {
  std::vector<uint32_t> retired;
  uint32_t count = 0;
  NativeCommandPool<Command> pool;
  {
    NativeCommandRetirer<Command> retirer(pool);
    NativeOwnedCommands<Command> commands;
    for (unsigned round = 0; round < 500; ++round) {
      for (unsigned j = 0; j < 1 + (round * 73) % 700; ++j)
        commands.push_back(pool.Make(count++, &retired));
      retirer.Retire(commands);
      assert(commands.empty());
      if (round % 7 == 0) std::this_thread::yield();
    }
    retirer.Retire(commands);
  }
  assert(retired.size() == count);
  for (uint32_t i = 0; i < count; ++i) assert(retired[i] == i);
}
