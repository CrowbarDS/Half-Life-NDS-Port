#include "Release.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace hlds::install
{
    namespace
    {
        bool digits(const std::string &text)
        {
            return !text.empty() && text.size() <= 6 &&
                   std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
        }

        /// rc.2 before rc.10: the numbers in them as numbers.
        int comparePre(const std::string &a, const std::string &b)
        {
            std::size_t i = 0, j = 0;
            const auto digit = [](char c) { return c >= '0' && c <= '9'; };
            while (i < a.size() && j < b.size())
            {
                if (digit(a[i]) && digit(b[j]))
                {
                    long x = 0, y = 0;
                    for (; i < a.size() && digit(a[i]); ++i)
                        x = std::min(x * 10 + (a[i] - '0'), 100000000L);
                    for (; j < b.size() && digit(b[j]); ++j)
                        y = std::min(y * 10 + (b[j] - '0'), 100000000L);
                    if (x != y)
                        return x < y ? -1 : 1;
                    continue;
                }
                if (a[i] != b[j])
                    return a[i] < b[j] ? -1 : 1;
                ++i;
                ++j;
            }
            return i < a.size() ? 1 : j < b.size() ? -1 : 0;
        }
    } // namespace

    Version versionOf(const std::string &text)
    {
        Version version;
        std::string rest = text;
        if (rest.size() > 6 && rest.compare(rest.size() - 6, 6, "-dirty") == 0)
            rest.resize(rest.size() - 6);
        if (!rest.empty() && rest[0] == 'v')
            rest.erase(0, 1);
        // The commits after it: -<n>-g<hash>, at the end.
        if (const std::size_t hash = rest.rfind("-g"); hash != std::string::npos && hash > 0)
        {
            const std::size_t count = rest.rfind('-', hash - 1);
            const std::string name = rest.substr(hash + 2);
            if (count != std::string::npos && digits(rest.substr(count + 1, hash - count - 1)) && name.size() >= 4 &&
                std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))
            {
                version.ahead = std::atoi(rest.substr(count + 1, hash - count - 1).c_str());
                rest.resize(count);
            }
        }
        if (const std::size_t dash = rest.find('-'); dash != std::string::npos)
        {
            version.pre = rest.substr(dash + 1);
            rest.resize(dash);
        }
        std::size_t from = 0;
        for (int n = 0; n < 3; ++n)
        {
            const std::size_t dot = n < 2 ? rest.find('.', from) : rest.size();
            if (dot == std::string::npos || !digits(rest.substr(from, dot - from)))
                return Version();
            version.number[n] = std::atoi(rest.substr(from, dot - from).c_str());
            from = dot + 1;
        }
        version.ok = true;
        return version;
    }

    int compareVersions(const std::string &a, const std::string &b)
    {
        const Version x = versionOf(a), y = versionOf(b);
        if (!x.ok || !y.ok)
            return 0;
        for (int n = 0; n < 3; ++n)
        {
            if (x.number[n] != y.number[n])
                return x.number[n] < y.number[n] ? -1 : 1;
        }
        if (x.pre.empty() != y.pre.empty())
            return x.pre.empty() ? 1 : -1;
        if (const int pre = comparePre(x.pre, y.pre); pre != 0)
            return pre;
        return x.ahead < y.ahead ? -1 : x.ahead > y.ahead ? 1 : 0;
    }

    std::string releaseFile(const std::string &tag, const std::string &package)
    {
        // (It goes into a file's name and an address: nothing but what a tag
        // is made of.)
        const bool plain = std::all_of(tag.begin(), tag.end(), [](unsigned char c)
                                       { return (c < 0x80 && std::isalnum(c) != 0) || c == '.' || c == '-'; });
        return plain && versionOf(tag).ok ? "hlds-convert-" + tag + "-" + package : std::string();
    }

    std::string sumOf(const std::string &sums, const std::string &file)
    {
        constexpr std::size_t kDigits = 64;
        for (std::size_t at = 0; at < sums.size();)
        {
            const std::size_t end = std::min(sums.find('\n', at), sums.size());
            std::string line = sums.substr(at, end - at);
            at = end + 1;
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            // "<sum>  <file>", or "<sum> *<file>".
            if (file.empty() || line.size() != kDigits + 2 + file.size() || line[kDigits] != ' ' ||
                (line[kDigits + 1] != ' ' && line[kDigits + 1] != '*') || line.compare(kDigits + 2, file.size(), file) != 0)
                continue;
            std::string sum = line.substr(0, kDigits);
            for (char &c : sum)
                c = c >= 'A' && c <= 'F' ? static_cast<char>(c - 'A' + 'a') : c;
            return std::all_of(sum.begin(), sum.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) ? sum : std::string();
        }
        return {};
    }
} // namespace hlds::install
