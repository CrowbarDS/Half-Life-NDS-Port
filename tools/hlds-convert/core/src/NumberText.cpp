#include "hlds/NumberText.hpp"

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace hlds
{
    namespace
    {
        // C's own classes of character, whatever the locale's are.
        bool blank(char c)
        {
            return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
        }
        bool digit(char c) { return c >= '0' && c <= '9'; }
        bool hexDigit(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
        char lowerOf(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

        bool wordAt(std::string_view text, std::size_t at, std::string_view word)
        {
            if (text.size() - at < word.size())
                return false;
            for (std::size_t k = 0; k < word.size(); ++k)
            {
                if (lowerOf(text[at + k]) != word[k])
                    return false;
            }
            return true;
        }

        /// The decimal point of the locale the C library is in now. (Asked
        /// one at a time: localeconv's answer is one the next call overwrites.)
        std::string decimalPoint()
        {
            static std::mutex lock;
            const std::lock_guard<std::mutex> hold(lock);
            const char *point = std::localeconv()->decimal_point;
            return point != nullptr && point[0] != '\0' ? std::string(point) : std::string(".");
        }
    } // namespace

    double readNumber(std::string_view text, std::size_t *used)
    {
        if (used != nullptr)
            *used = 0;
        const std::size_t n = text.size();
        std::size_t i = 0;
        while (i < n && blank(text[i]))
            ++i;
        const std::size_t start = i;
        if (i < n && (text[i] == '+' || text[i] == '-'))
            ++i;
        // Where the number ends, by C's rules; and whether it has a point,
        // which is the only thing a locale changes about how it is read.
        std::size_t end = 0;
        bool point = false;
        if (wordAt(text, i, "infinity"))
            end = i + 8;
        else if (wordAt(text, i, "inf"))
            end = i + 3;
        else if (wordAt(text, i, "nan"))
        {
            end = i + 3;
            if (end < n && text[end] == '(')
            {
                std::size_t k = end + 1;
                while (k < n && (digit(text[k]) || (lowerOf(text[k]) >= 'a' && lowerOf(text[k]) <= 'z') || text[k] == '_'))
                    ++k;
                if (k < n && text[k] == ')')
                    end = k + 1;
            }
        }
        else
        {
            const bool hex = i + 1 < n && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X');
            const auto isDigit = [&](char c) { return hex ? hexDigit(c) : digit(c); };
            std::size_t k = hex ? i + 2 : i;
            std::size_t digits = 0;
            for (; k < n && isDigit(text[k]); ++k)
                ++digits;
            if (k < n && text[k] == '.')
            {
                point = true;
                for (++k; k < n && isDigit(text[k]); ++k)
                    ++digits;
            }
            if (digits == 0)
            {
                // ("0x" with no digit after it is the 0 before the x.)
                if (!hex)
                    return 0.0;
                end = i + 1;
                point = false;
            }
            else
            {
                end = k;
                // An exponent only if a digit follows its letter and sign.
                if (k < n && lowerOf(text[k]) == (hex ? 'p' : 'e'))
                {
                    std::size_t m = k + 1;
                    if (m < n && (text[m] == '+' || text[m] == '-'))
                        ++m;
                    if (m < n && digit(text[m]))
                    {
                        while (m < n && digit(text[m]))
                            ++m;
                        end = m;
                    }
                }
            }
        }
        // The C library reads it, correctly rounded, with the point it is
        // expecting now in place of the '.'.
        std::string number(text.substr(start, end - start));
        if (point)
        {
            const std::string now = decimalPoint();
            if (now != ".")
                number.replace(number.find('.'), 1, now);
        }
        const double value = std::strtod(number.c_str(), nullptr);
        if (used != nullptr)
            *used = end;
        return value;
    }

    std::string fixedText(double value, int places)
    {
        const int length = std::snprintf(nullptr, 0, "%.*f", places, value);
        if (length <= 0)
            return std::string();
        std::string text(static_cast<std::size_t>(length) + 1, '\0');
        std::snprintf(text.data(), text.size(), "%.*f", places, value);
        text.resize(static_cast<std::size_t>(length));
        const std::string now = decimalPoint();
        if (now != ".")
        {
            const std::size_t at = text.find(now);
            if (at != std::string::npos)
                text.replace(at, now.size(), ".");
        }
        return text;
    }
} // namespace hlds
