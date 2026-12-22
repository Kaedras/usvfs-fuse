#include "../../src/utils.h"
#include "benchmark_utils.h"
#include "constants.h"

#include "usvfs-fuse/usvfsmanager.h"
#include <benchmark/benchmark.h>
#include <cmath>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace std;
namespace fs = std::filesystem;

namespace
{
void DoSetup_usvfs(const benchmark::State&)
{
  fs::create_directories(paths::mnt);
  fs::create_directories(paths::src / "0");

  char buffer[bufferSize];
  memset(buffer, 'A', sizeof(buffer));

  ofstream ofs(paths::file);
  ofs.write(buffer, sizeof(buffer));
  ofs.close();

  const auto usvfs = UsvfsManager::instance();
  usvfs->setLogFile("/tmp/usvfs.log");
  usvfs->setLogLevel(LogLevel::Warning);
  usvfs->virtualLinkDirectoryStatic((paths::src / "0").string(), paths::mnt.string(),
                                    0);
  if (!usvfs->mount()) {
    throw runtime_error("[setup] usvfs mount error");
  }
  this_thread::sleep_for(10ms);
}

void DoSetup(const benchmark::State&)
{
  fs::create_directories(paths::file.parent_path());

  char buffer[bufferSize];
  memset(buffer, 'A', sizeof(buffer));

  ofstream ofs(paths::file);
  ofs.write(buffer, sizeof(buffer));
  ofs.close();
}

void DoTeardown_usvfs(const benchmark::State&)
{
  const auto usvfs = UsvfsManager::instance();
  if (!usvfs->unmount()) {
    throw runtime_error("[setup] usvfs unmount error");
  }
  this_thread::sleep_for(10ms);
  fs::remove_all(paths::base);
}

void DoTeardown(const benchmark::State&)
{
  fs::remove_all(paths::base);
}

template <class... Args>
void Stat(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  struct stat st{};
  for (auto _ : state) {
    if (stat(get<0>(argsTuple).c_str(), &st) == -1) {
      state.SkipWithError("stat() failed: "s + strerror(errno));
    }
  }
}

template <class... Args>
void Open(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  for (auto _ : state) {
    const int fd = open(get<0>(argsTuple).c_str(), O_RDONLY);
    if (fd == -1) {
      state.SkipWithError("open() failed: "s + strerror(errno));
    }

    state.PauseTiming();
    if (close(fd) == -1) {
      state.SkipWithError("close() failed: "s + strerror(errno));
    }
    state.ResumeTiming();
  }
}

template <class... Args>
void Lseek(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  const int fd   = open(get<0>(argsTuple).c_str(), O_RDONLY);
  if (fd == -1) {
    state.SkipWithError("[setup] open() failed: "s + strerror(errno));
  }

  for (auto _ : state) {
    off_t result = lseek(fd, 0, SEEK_SET);
    if (result == -1) {
      state.SkipWithError("lseek() failed: "s + strerror(errno));
    }
    benchmark::DoNotOptimize(result);
  }

  if (close(fd) == -1) {
    state.SkipWithError("[teardown] close() failed: "s + strerror(errno));
  }
}

template <class... Args>
void Sync(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  const int fd   = open(get<0>(argsTuple).c_str(), O_RDONLY);
  if (fd == -1) {
    state.SkipWithError("[setup] open() failed: "s + strerror(errno));
  }

  for (auto _ : state) {
    int result = syncfs(fd);
    benchmark::DoNotOptimize(result);
    if (result == -1) {
      state.SkipWithError("lseek() failed: "s + strerror(errno));
    }
  }

  if (close(fd) == -1) {
    state.SkipWithError("[teardown] close() failed: "s + strerror(errno));
  }
}

template <class... Args>
void Close(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  for (auto _ : state) {
    state.PauseTiming();
    const int fd = open(get<0>(argsTuple).c_str(), O_RDONLY);
    if (fd == -1) {
      state.SkipWithError("open() failed: "s + strerror(errno));
    }
    state.ResumeTiming();

    if (close(fd) == -1) {
      state.SkipWithError("close() failed: "s + strerror(errno));
    }
  }
}

template <class... Args>
void Dup(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  const int fd   = open(get<0>(argsTuple).c_str(), O_RDONLY);
  if (fd == -1) {
    state.SkipWithError("open() failed: "s + strerror(errno));
  }
  for (auto _ : state) {
    const int newFd = dup(fd);
    if (newFd == -1) {
      state.SkipWithError("open() failed: "s + strerror(errno));
    }

    state.PauseTiming();
    if (close(newFd) == -1) {
      state.SkipWithError("close() failed: "s + strerror(errno));
    }
    state.ResumeTiming();
  }

  if (close(fd) == -1) {
    state.SkipWithError("close() failed: "s + strerror(errno));
  }
}

template <class... Args>
void Read(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  char buffer[bufferSize];
  const int fd = open(get<0>(argsTuple).c_str(), O_RDONLY);
  if (fd == -1) {
    state.SkipWithError("[setup] open() failed: "s + strerror(errno));
  }

  for (auto _ : state) {
    state.PauseTiming();
    if (lseek(fd, 0, SEEK_SET) == -1) {
      state.SkipWithError("lseek() failed: "s + strerror(errno));
    }

    state.ResumeTiming();

    ssize_t n = read(fd, buffer, sizeof(buffer));
    if (n != sizeof(buffer)) {
      state.SkipWithError("read() failed: "s + strerror(errno));
    }
    benchmark::DoNotOptimize(n);
  }

  if (close(fd) == -1) {
    state.SkipWithError("[teardown] close() failed: "s + strerror(errno));
  }
}

template <class... Args>
void Write(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  char buffer[bufferSize];
  memset(buffer, 'A', sizeof(buffer));
  const int fd = open(get<0>(argsTuple).c_str(), O_WRONLY | O_TRUNC);
  if (fd == -1) {
    state.SkipWithError("[setup] open() failed: "s + strerror(errno));
  }

  for (auto _ : state) {
    state.PauseTiming();
    if (lseek(fd, 0, SEEK_SET) == -1) {
      state.SkipWithError("lseek() failed: "s + strerror(errno));
    }
    state.ResumeTiming();

    ssize_t n = write(fd, buffer, sizeof(buffer));
    if (n != sizeof(buffer)) {
      state.SkipWithError("write() failed: "s + strerror(errno));
    }
    benchmark::DoNotOptimize(n);
  }

  if (close(fd) == -1) {
    state.SkipWithError("[teardown] close() failed: "s + strerror(errno));
  }
}

template <class... Args>
void ReadThroughput(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  auto result    = system(("dd if=/dev/zero of='" + get<0>(argsTuple).string() +
                           "' bs=1M count=1000 oflag=dsync &>/dev/null")
                              .c_str());
  if (result == -1) {
    state.SkipWithError("[setup] system() failed: "s + strerror(errno));
  } else if (WEXITSTATUS(result) != 0) {
    state.SkipWithError("exit status is " + to_string(WEXITSTATUS(result)));
  }

  for (auto _ : state) {
    result = system(("dd if='" + get<0>(argsTuple).string() +
                     "' of=/dev/null bs=1M count=1000 oflag=dsync &>/dev/null")
                        .c_str());
    if (result == -1) {
      state.SkipWithError("system() failed: "s + strerror(errno));
    } else if (WEXITSTATUS(result) != 0) {
      state.SkipWithError("exit status is " + to_string(WEXITSTATUS(result)));
    }
  }
}

template <class... Args>
void WriteThroughput(benchmark::State& state, Args&&... args)
{
  auto argsTuple = std::make_tuple(std::move(args)...);
  for (auto _ : state) {
    auto result = system(("dd if=/dev/zero of='" + get<0>(argsTuple).string() +
                          "' bs=1M count=1000 oflag=dsync &>/dev/null")
                             .c_str());
    if (result == -1) {
      state.SkipWithError("system() failed: "s + strerror(errno));
    } else if (WEXITSTATUS(result) != 0) {
      state.SkipWithError("exit status is " + to_string(WEXITSTATUS(result)));
    }
  }
}

}  // namespace

BENCHMARK_CAPTURE(Stat, native, paths::file)
    ->Name("usvfs/stat")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Stat, usvfs, paths::fileUsvfs)
    ->Name("usvfs/stat_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Open, native, paths::file)
    ->Name("usvfs/open")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Open, usvfs, paths::fileUsvfs)
    ->Name("usvfs/open_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Lseek, native, paths::file)
    ->Name("usvfs/lseek")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Lseek, usvfs, paths::fileUsvfs)
    ->Name("usvfs/lseek_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Sync, native, paths::file)
    ->Name("usvfs/sync")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Sync, usvfs, paths::fileUsvfs)
    ->Name("usvfs/sync_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Close, native, paths::file)
    ->Name("usvfs/close")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Close, usvfs, paths::fileUsvfs)
    ->Name("usvfs/close_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Dup, native, paths::file)
    ->Name("usvfs/dup")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Dup, usvfs, paths::fileUsvfs)
    ->Name("usvfs/dup_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Read, native, paths::file)
    ->Name("usvfs/read")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Read, usvfs, paths::fileUsvfs)
    ->Name("usvfs/read_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(Write, native, paths::file)
    ->Name("usvfs/write")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(Write, usvfs, paths::fileUsvfs)
    ->Name("usvfs/write_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(ReadThroughput, native, paths::file)
    ->Name("usvfs/throughput/read")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(ReadThroughput, usvfs, paths::fileUsvfs)
    ->Name("usvfs/throughput/read_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);

BENCHMARK_CAPTURE(WriteThroughput, native, paths::file)
    ->Name("usvfs/throughput/write")
    ->Setup(DoSetup)
    ->Teardown(DoTeardown);
BENCHMARK_CAPTURE(WriteThroughput, usvfs, paths::fileUsvfs)
    ->Name("usvfs/throughput/write_usvfs")
    ->Setup(DoSetup_usvfs)
    ->Teardown(DoTeardown_usvfs);
