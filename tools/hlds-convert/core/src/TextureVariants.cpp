#include "hlds/TextureVariants.hpp"

#include <locale>
#include <sstream>
#include <vector>

#include "hlds/AtomicWrite.hpp"

namespace hlds
{
    namespace
    {
        constexpr const char *kHeader = "hlds-texture-variants 1";
        constexpr const char *kListNames[] = {"card", "base", "guest"};
    } // namespace

    std::string stagedTextureName(const std::string &fileName, int colours)
    {
        const std::size_t dot = fileName.rfind('.');
        const std::string stem = dot == std::string::npos ? fileName : fileName.substr(0, dot);
        const std::string extension = dot == std::string::npos ? std::string() : fileName.substr(dot);
        return stem + ".c" + std::to_string(colours) + extension;
    }

    std::filesystem::path textureVariantsPath(const std::filesystem::path &stage, const std::string &map)
    {
        return stage / "maps" / (map + ".tcol");
    }

    bool writeTextureVariants(const std::filesystem::path &path, const TextureVariants &variants,
                              std::string &error)
    {
        std::string text = std::string(kHeader) + "\n";
        for (int v = 0; v < static_cast<int>(TextureVariant::Count); ++v)
            for (const auto &entry : variants.lists[v])
                text += std::string(kListNames[v]) + " " + std::to_string(entry.second) + " " + entry.first + "\n";
        return writeFileAtomic(path, std::vector<std::uint8_t>(text.begin(), text.end()), error);
    }

    bool readTextureVariants(const std::filesystem::path &path, TextureVariants &variants)
    {
        variants = TextureVariants();
        std::vector<std::uint8_t> bytes;
        std::string error;
        if (!readFile(path, bytes, error))
            return false;
        std::istringstream in(std::string(bytes.begin(), bytes.end()));
        std::string line;
        if (!std::getline(in, line) || line != kHeader)
            return false;
        while (std::getline(in, line))
        {
            if (line.empty())
                continue;
            std::istringstream fields(line);
            fields.imbue(std::locale::classic()); // (numbers as written, whatever the locale)
            std::string list, name;
            int colours = 0;
            if (!(fields >> list >> colours) || colours <= 0)
            {
                variants = TextureVariants();
                return false;
            }
            std::getline(fields >> std::ws, name);
            int v = 0;
            while (v < static_cast<int>(TextureVariant::Count) && list != kListNames[v])
                ++v;
            if (v == static_cast<int>(TextureVariant::Count) || name.empty())
            {
                variants = TextureVariants();
                return false;
            }
            variants.lists[v][name] = colours;
        }
        return true;
    }

    std::string stagedTextureFile(const TextureVariants &variants, TextureVariant variant,
                                  const std::string &fileName)
    {
        const auto &list = variants.of(variant);
        const auto found = list.find(fileName);
        return found == list.end() ? fileName : stagedTextureName(fileName, found->second);
    }
} // namespace hlds
