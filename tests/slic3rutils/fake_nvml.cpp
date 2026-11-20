// A stand-in for libnvidia-ml.so.1 that VramOffload_test.cpp loads through probe_gpu(path): just the entry points the
// probe calls, answering for two GPUs according to the FAKE_NVML environment variable (read at every call, so one load
// serves all scenarios):
//
//   FAKE_NVML=second-unreadable   GPU 0 draws (graphics pid FAKE_NVML_SELF) and is readable; GPU 1 cannot be queried
//   FAKE_NVML=drawing-unreadable  GPU 0 is readable but does not draw; GPU 1 draws and cannot be queried
//   FAKE_NVML=both-unreadable     neither GPU can be queried
//
// Readable GPUs report 1 GiB free of 8 GiB and one compute process (pid 100, 2 GiB).
#include <cstdlib>
#include <cstring>

namespace {

struct Memory
{
    unsigned long long total, free, used;
};
struct ProcessInfo
{
    unsigned int       pid;
    unsigned long long usedGpuMemory;
    unsigned int       gpuInstanceId;
    unsigned int       computeInstanceId;
};

bool scenario(const char* name)
{
    const char* value = std::getenv("FAKE_NVML");
    return value != nullptr && std::strcmp(value, name) == 0;
}

unsigned int self_pid()
{
    const char* value = std::getenv("FAKE_NVML_SELF");
    return value != nullptr ? static_cast<unsigned int>(std::strtoul(value, nullptr, 10)) : 0;
}

bool readable(std::size_t index)
{
    if (scenario("both-unreadable"))
        return false;
    if (scenario("second-unreadable"))
        return index == 0;
    if (scenario("drawing-unreadable") || scenario("compute-unknown"))
        return index == 0;
    return true;
}

// The GPU that lists the probing process as a graphics client (none in compute-unknown).
std::size_t drawing_gpu() { return scenario("drawing-unreadable") ? 1 : scenario("compute-unknown") ? 99 : 0; }

std::size_t index_of(void* device) { return reinterpret_cast<std::size_t>(device) - 1; }

} // namespace

// The project may build with hidden default visibility; the probe finds these by dlsym.
#pragma GCC visibility push(default)
extern "C" {

int nvmlInit_v2() { return 0; }
int nvmlShutdown() { return 0; }
int nvmlDeviceGetCount_v2(unsigned int* count)
{
    *count = 2;
    return 0;
}
int nvmlDeviceGetHandleByIndex_v2(unsigned int index, void** device)
{
    *device = reinterpret_cast<void*>(static_cast<std::size_t>(index) + 1);
    return 0;
}
int nvmlDeviceGetMemoryInfo(void* device, Memory* memory)
{
    if (!readable(index_of(device)))
        return 15; // NVML_ERROR_GPU_IS_LOST
    memory->total = 8ULL << 30;
    memory->free  = 1ULL << 30;
    memory->used  = memory->total - memory->free;
    return 0;
}
int nvmlDeviceGetComputeRunningProcesses_v3(void* device, unsigned int* count, ProcessInfo* infos)
{
    if (!readable(index_of(device)))
        return 15;
    // drawing-unreadable: the readable GPU 0 lists the probing process as a compute client as well (a CUDA context of
    // Orca): the trap that would make it pass for the GPU that draws.
    const unsigned int n = scenario("drawing-unreadable") || scenario("compute-unknown") ? 2 : 1;
    if (infos == nullptr || *count < n) {
        *count = n;
        return 7; // NVML_ERROR_INSUFFICIENT_SIZE
    }
    infos[0] = ProcessInfo{100, 2ULL << 30, 0, 0};
    if (n == 2)
        infos[1] = ProcessInfo{self_pid(), 1ULL << 20, 0, 0};
    *count = n;
    return 0;
}
int nvmlDeviceGetGraphicsRunningProcesses_v3(void* device, unsigned int* count, ProcessInfo* infos)
{
    // Answers also for a GPU whose memory and compute queries fail: which GPU draws is known apart from them.
    // graphics-unknown: GPU 1 cannot say (and GPU 0 lists the process, e.g. an offscreen context of it).
    if (scenario("graphics-unknown") && index_of(device) == 1)
        return 3; // NVML_ERROR_NOT_SUPPORTED
    const unsigned int n = index_of(device) == drawing_gpu() ? 1 : 0;
    if (n == 0) {
        *count = 0;
        return 0;
    }
    if (infos == nullptr || *count < n) {
        *count = n; // like NVML: the size query of a non-empty list reports INSUFFICIENT_SIZE
        return 7;
    }
    infos[0] = ProcessInfo{self_pid(), 1ULL << 29, 0, 0};
    *count   = 1;
    return 0;
}

} // extern "C"
#pragma GCC visibility pop
