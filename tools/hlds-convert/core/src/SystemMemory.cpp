#include "hlds/SystemMemory.hpp"

#include <cstddef>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#else
#include <fstream>
#include <sstream>
#include <string>
#endif

namespace hlds
{
#if !defined(_WIN32) && !defined(__APPLE__)
    namespace
    {
        /// A line of /proc/meminfo, in bytes; 0 without it.
        std::uint64_t memInfo(const char *wanted)
        {
            std::ifstream in("/proc/meminfo");
            std::string line;
            while (std::getline(in, line))
            {
                std::istringstream words(line);
                std::string key;
                std::uint64_t value = 0;
                if (words >> key >> value && key == wanted)
                    return value * 1024;
            }
            return 0;
        }
    } // namespace
#endif

    std::uint64_t totalMemoryBytes()
    {
#if defined(_WIN32)
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        return GlobalMemoryStatusEx(&status) ? static_cast<std::uint64_t>(status.ullTotalPhys) : 0;
#elif defined(__APPLE__)
        std::uint64_t bytes = 0;
        std::size_t size = sizeof(bytes);
        return sysctlbyname("hw.memsize", &bytes, &size, nullptr, 0) == 0 ? bytes : 0;
#else
        return memInfo("MemTotal:");
#endif
    }

    std::uint64_t freeMemoryBytes()
    {
#if defined(_WIN32)
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        return GlobalMemoryStatusEx(&status) ? static_cast<std::uint64_t>(status.ullAvailPhys) : 0;
#elif defined(__APPLE__)
        // (Free pages, and those the system takes back at once: inactive.)
        vm_size_t page = 0;
        vm_statistics64_data_t stats{};
        mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
        if (host_page_size(mach_host_self(), &page) != KERN_SUCCESS ||
            host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&stats), &count) !=
                KERN_SUCCESS)
            return 0;
        return (static_cast<std::uint64_t>(stats.free_count) + stats.inactive_count) * page;
#else
        // (Linux's own reckoning of what can be had without swapping.)
        return memInfo("MemAvailable:");
#endif
    }
} // namespace hlds
