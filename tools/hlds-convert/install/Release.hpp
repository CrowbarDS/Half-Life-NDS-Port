#pragma once

// The project's releases: which of two versions is the newer.

#include <string>

namespace hlds::install
{
    /// A version as `git describe` gives it (Converter.hpp's
    /// kConverterVersion): v0.8.0, v0.8.0-rc.1, or, of a build made after a
    /// release, v0.8.0-12-g0123abc; each perhaps -dirty.
    struct Version
    {
        bool ok = false;      ///< it is one (a build with no tag to go by has none)
        int number[3] = {};
        std::string pre;      ///< rc.1: before the release of that number
        int ahead = 0;        ///< commits after it
    };
    Version versionOf(const std::string &text);
    /// Below 0: `a` is older than `b`; above 0: newer; 0: the same, or one of
    /// them is no version.
    int compareVersions(const std::string &a, const std::string &b);
} // namespace hlds::install
