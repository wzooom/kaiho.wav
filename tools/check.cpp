// Runs the shared checks on one plugin, then the plugin's own. Usage: check-<Name> [demo folder]
#include "check.h"
#include "dsp.h"
#include "guard.h"
#include "tests.h"
#include "general_checks.h"
#include "ear_safety_checks.h"
#include <cstdlib>
#include <new>

bool gNoAlloc = false;
long gAllocs = 0;

static void countAllocation() {
  if (gNoAlloc) {
    ++gAllocs;
  }
}

void* operator new(std::size_t bytes) {
  countAllocation();
  void* memory = std::malloc(bytes ? bytes : 1);
  if (!memory) {
    throw std::bad_alloc();
  }
  return memory;
}

void operator delete(void* memory) noexcept {
  countAllocation();
  std::free(memory);
}

void* operator new[](std::size_t bytes) {
  return operator new(bytes);
}
void operator delete[](void* memory) noexcept {
  operator delete(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
  operator delete(memory);
}
void operator delete[](void* memory, std::size_t) noexcept {
  operator delete(memory);
}

int main(int argc, char** argv) {
  Bench bench;
  if (argc > 1) {
    bench.demoDir = argv[1];
  }
  checks::RandomSettings random;

  puts("Shared checks");
  checks::generalChecks(bench, random);

  puts("Ear safety");
  checks::earSafetyChecks(bench, random);

  puts("Its own checks");
  pluginTests(bench);
  bench.expect(gAllocs == 0, "still never allocated memory while playing");

  if (!bench.demoDir.empty()) {
    puts("Demos");
    pluginDemos(bench);
  }
  printf("%d passed, %d failed\n", bench.passed, bench.failed);
  return bench.failed ? 1 : 0;
}
