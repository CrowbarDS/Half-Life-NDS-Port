#pragma once

// The project's releases: which of two versions is the newer, what a
// release's files are called, and what they must sum to.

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

    /// A release's file for one package ("windows-x64-setup.exe"), as
    /// .github/workflows/bundle.yml names it; empty if `tag` is no version.
    std::string releaseFile(const std::string &tag, const std::string &package);
    /// The SHA-256 a release's SHA256SUMS.txt gives for `file`, in lower
    /// case; empty if it gives none, or no whole one.
    std::string sumOf(const std::string &sums, const std::string &file);
} // namespace hlds::install
