// Recording build only. Counters are cumulative; publish a complete snapshot.
#include <rex/system/android_pgo_snapshot.h>
#if defined(LIBERTY_PGO_GENERATE)
namespace {
struct PgoDumper {
  PgoDumper() {
    std::thread([] { rex::pgo::RunSnapshotLoop("libmain"); }).detach();
  }
};
PgoDumper pgo_dumper;
}
#endif
