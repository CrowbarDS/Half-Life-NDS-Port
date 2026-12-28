#pragma once

// A small ISO 9660 image made in memory, for the disc image reader's tests
// (test_disc.cpp): folders and files, with Joliet's names, Rock Ridge's, or
// only the plain upper-case ones; files in more than one extent; raw CD
// sectors. Written from the standard's layout (ECMA-119, Joliet, SUSP/RRIP);
// it leaves out what the reader never looks at (path tables, owners, modes).

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace hldstest
{
    struct IsoFile
    {
        std::string path; ///< "Half-Life/valve/maps/c0a0.bsp"
        std::vector<std::uint8_t> data;
    };

    struct IsoOptions
    {
        bool joliet = false;
        bool rockRidge = false;
        std::uint32_t extentBytes = 0;  ///< a file bigger than this in extents of it (a multiple of 2048)
        bool rawSectors = false;        ///< 2352-byte mode 1 sectors
        std::size_t continueAfter = 0;  ///< Rock Ridge: a longer name goes on in a "CE" area
    };

    /// The date every record has: 2020-05-17 12:34:56 UTC.
    inline constexpr std::int64_t kIsoTime = 1589718896;

    namespace iso
    {
        constexpr std::uint32_t kBlock = 2048;

        struct Node
        {
            std::string name;
            bool dir = false;
            std::vector<std::uint8_t> data;
            std::map<std::string, std::unique_ptr<Node>> children;
            std::uint32_t extent[2] = {}; ///< primary's, Joliet's (folders)
            std::uint32_t bytes[2] = {};
            std::uint32_t dataAt = 0;     ///< files
        };

        inline void le16(std::uint8_t *p, std::uint32_t v)
        {
            p[0] = static_cast<std::uint8_t>(v);
            p[1] = static_cast<std::uint8_t>(v >> 8);
        }
        inline void be16(std::uint8_t *p, std::uint32_t v)
        {
            p[0] = static_cast<std::uint8_t>(v >> 8);
            p[1] = static_cast<std::uint8_t>(v);
        }
        inline void both16(std::uint8_t *p, std::uint32_t v)
        {
            le16(p, v);
            be16(p + 2, v);
        }
        inline void both32(std::uint8_t *p, std::uint32_t v)
        {
            for (int i = 0; i < 4; ++i)
            {
                p[i] = static_cast<std::uint8_t>(v >> (8 * i));
                p[7 - i] = static_cast<std::uint8_t>(v >> (8 * i));
            }
        }

        inline std::string upper(std::string s)
        {
            for (char &c : s)
                c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
            return s;
        }

        inline std::vector<std::uint8_t> ucs2(const std::string &s)
        {
            std::vector<std::uint8_t> out;
            for (const char c : s)
            {
                out.push_back(0);
                out.push_back(static_cast<std::uint8_t>(c));
            }
            return out;
        }

        class Writer
        {
        public:
            Writer(const std::vector<IsoFile> &files, const IsoOptions &options) : options_(options)
            {
                root_.dir = true;
                for (const IsoFile &file : files)
                {
                    Node *at = &root_;
                    std::size_t from = 0;
                    for (;;)
                    {
                        const std::size_t slash = file.path.find('/', from);
                        const std::string part = file.path.substr(from, slash - from);
                        auto &child = at->children[part];
                        if (!child)
                        {
                            child = std::make_unique<Node>();
                            child->name = part;
                        }
                        if (slash == std::string::npos)
                        {
                            child->data = file.data;
                            break;
                        }
                        child->dir = true;
                        at = child.get();
                        from = slash + 1;
                    }
                }
            }

            std::vector<std::uint8_t> write()
            {
                // Blocks: 16 empty, the descriptors, then the folders (each
                // tree's), the Rock Ridge continuations, then the files.
                next_ = 16 + 1 + (options_.joliet ? 1 : 0) + 1;
                placeFolders(root_, 0);
                if (options_.joliet)
                    placeFolders(root_, 1);
                placeFiles(root_);
                image_.assign(static_cast<std::size_t>(next_) * kBlock, 0);
                writeFolders(root_, root_, 0);
                if (options_.joliet)
                    writeFolders(root_, root_, 1);
                writeFileData(root_);
                writeDescriptors();
                return options_.rawSectors ? raw() : image_;
            }

        private:
            /// The name as a tree writes it.
            std::vector<std::uint8_t> nameOf(const Node &node, int tree) const
            {
                if (tree == 1)
                {
                    std::string name = node.name;
                    if (!node.dir)
                        name += ";1";
                    return ucs2(name);
                }
                std::string name = upper(node.name);
                if (!node.dir)
                    name += (name.find('.') == std::string::npos ? ".;1" : ";1");
                return std::vector<std::uint8_t>(name.begin(), name.end());
            }

            /// The Rock Ridge area of a record: its name (and the root's
            /// "." record's SP).
            std::vector<std::uint8_t> susp(const Node *node, bool rootSelf, std::uint32_t &continueAt)
            {
                std::vector<std::uint8_t> out;
                if (!options_.rockRidge)
                    return out;
                if (rootSelf)
                {
                    out = {'S', 'P', 7, 1, 0xBE, 0xEF, 0};
                    return out;
                }
                if (node == nullptr)
                    return out;
                std::string name = node->name;
                std::string rest;
                if (options_.continueAfter > 0 && name.size() > options_.continueAfter)
                {
                    rest = name.substr(options_.continueAfter);
                    name.resize(options_.continueAfter);
                }
                out = {'N', 'M', static_cast<std::uint8_t>(5 + name.size()), 1,
                       static_cast<std::uint8_t>(rest.empty() ? 0 : 1)};
                out.insert(out.end(), name.begin(), name.end());
                if (!rest.empty())
                {
                    // (The rest of the name in its folder's block for it:
                    // one such name a folder.)
                    continues_.push_back({continueAt, rest});
                    std::uint8_t ce[28] = {'C', 'E', 28, 1};
                    both32(ce + 4, continueAt);
                    both32(ce + 12, 0);
                    both32(ce + 20, static_cast<std::uint32_t>(5 + rest.size()));
                    out.insert(out.end(), ce, ce + 28);
                }
                return out;
            }

            std::vector<std::uint8_t> record(const std::vector<std::uint8_t> &name, std::uint32_t extent,
                                             std::uint32_t bytes, std::uint8_t flags,
                                             const std::vector<std::uint8_t> &area)
            {
                std::size_t length = 33 + name.size();
                if (length & 1)
                    ++length;
                const std::size_t areaAt = length;
                length += area.size();
                if (length & 1)
                    ++length;
                std::vector<std::uint8_t> r(length, 0);
                r[0] = static_cast<std::uint8_t>(length);
                both32(r.data() + 2, extent);
                both32(r.data() + 10, bytes);
                const std::uint8_t date[7] = {120, 5, 17, 12, 34, 56, 0};
                std::memcpy(r.data() + 18, date, 7);
                r[25] = flags;
                both16(r.data() + 28, 1);
                r[32] = static_cast<std::uint8_t>(name.size());
                std::memcpy(r.data() + 33, name.data(), name.size());
                if (!area.empty())
                    std::memcpy(r.data() + areaAt, area.data(), area.size());
                return r;
            }

            /// A folder's records, in order.
            std::vector<std::vector<std::uint8_t>> records(Node &folder, Node &parent, int tree, bool dry)
            {
                std::vector<std::vector<std::uint8_t>> out;
                (void)dry;
                std::uint32_t none = 0;
                const auto found = folderContinue_.find(&folder);
                std::uint32_t ce = found == folderContinue_.end() ? 0 : found->second;
                const bool rr = tree == 0;
                out.push_back(record({0}, folder.extent[tree], folder.bytes[tree], 2,
                                     rr ? susp(nullptr, &folder == &root_, none) : std::vector<std::uint8_t>()));
                out.push_back(record({1}, parent.extent[tree], parent.bytes[tree], 2, {}));
                for (auto &[key, child] : folder.children)
                {
                    const std::vector<std::uint8_t> area =
                        rr ? susp(child.get(), false, ce) : std::vector<std::uint8_t>();
                    if (child->dir)
                    {
                        out.push_back(record(nameOf(*child, tree), child->extent[tree], child->bytes[tree], 2, area));
                        continue;
                    }
                    const std::uint32_t size = static_cast<std::uint32_t>(child->data.size());
                    const std::uint32_t piece =
                        options_.extentBytes > 0 && size > options_.extentBytes ? options_.extentBytes : size;
                    std::uint32_t at = 0;
                    do
                    {
                        const std::uint32_t n = std::min(piece, size - at);
                        const bool more = at + n < size;
                        out.push_back(record(nameOf(*child, tree), child->dataAt + at / kBlock, n, more ? 0x80 : 0,
                                             area));
                        at += n;
                    } while (at < size);
                }
                return out;
            }

            void placeFolders(Node &folder, int tree)
            {
                if (!folder.dir)
                    return;
                if (tree == 0 && options_.rockRidge && options_.continueAfter > 0)
                {
                    // (Measured with the continuation's place as yet unknown:
                    // the record is the same size either way.)
                    for (auto &[key, child] : folder.children)
                    {
                        if (child->name.size() > options_.continueAfter)
                        {
                            folderContinue_[&folder] = next_++;
                            break;
                        }
                    }
                }
                std::uint32_t bytes = 0;
                for (const auto &r : records(folder, folder, tree, true))
                {
                    if (bytes % kBlock + r.size() > kBlock)
                        bytes = (bytes / kBlock + 1) * kBlock;
                    bytes += static_cast<std::uint32_t>(r.size());
                }
                continues_.clear();
                folder.bytes[tree] = (bytes + kBlock - 1) / kBlock * kBlock;
                folder.extent[tree] = next_;
                next_ += folder.bytes[tree] / kBlock;
                for (auto &[key, child] : folder.children)
                    placeFolders(*child, tree);
            }

            void placeFiles(Node &node)
            {
                for (auto &[key, child] : node.children)
                {
                    if (child->dir)
                    {
                        placeFiles(*child);
                        continue;
                    }
                    child->dataAt = next_;
                    next_ += static_cast<std::uint32_t>((child->data.size() + kBlock - 1) / kBlock);
                }
            }

            void writeFolders(Node &folder, Node &parent, int tree)
            {
                if (!folder.dir)
                    return;
                continues_.clear();
                std::uint32_t at = folder.extent[tree] * kBlock, used = 0;
                for (const auto &r : records(folder, parent, tree, false))
                {
                    if (used % kBlock + r.size() > kBlock)
                        used = (used / kBlock + 1) * kBlock;
                    std::memcpy(image_.data() + at + used, r.data(), r.size());
                    used += static_cast<std::uint32_t>(r.size());
                }
                // (Each continuation block holds one name's rest, at its start:
                // the writer gives each folder one block, so one per folder.)
                for (const auto &[block, rest] : continues_)
                {
                    std::uint8_t *p = image_.data() + static_cast<std::size_t>(block) * kBlock;
                    p[0] = 'N';
                    p[1] = 'M';
                    p[2] = static_cast<std::uint8_t>(5 + rest.size());
                    p[3] = 1;
                    p[4] = 0;
                    std::memcpy(p + 5, rest.data(), rest.size());
                }
                for (auto &[key, child] : folder.children)
                    writeFolders(*child, folder, tree);
            }

            void writeFileData(Node &node)
            {
                for (auto &[key, child] : node.children)
                {
                    if (child->dir)
                        writeFileData(*child);
                    else if (!child->data.empty())
                        std::memcpy(image_.data() + static_cast<std::size_t>(child->dataAt) * kBlock,
                                    child->data.data(), child->data.size());
                }
            }

            void writeDescriptor(std::uint32_t block, std::uint8_t type, int tree)
            {
                std::uint8_t *d = image_.data() + static_cast<std::size_t>(block) * kBlock;
                d[0] = type;
                std::memcpy(d + 1, "CD001", 5);
                d[6] = 1;
                if (type == 255)
                    return;
                both32(d + 80, next_);
                both16(d + 120, 1);
                both16(d + 124, 1);
                both16(d + 128, kBlock);
                if (type == 2)
                {
                    d[88] = '%';
                    d[89] = '/';
                    d[90] = 'E';
                }
                const auto root = record({0}, root_.extent[tree], root_.bytes[tree], 2, {});
                std::memcpy(d + 156, root.data(), 34);
            }

            void writeDescriptors()
            {
                std::uint32_t block = 16;
                writeDescriptor(block++, 1, 0);
                if (options_.joliet)
                    writeDescriptor(block++, 2, 1);
                writeDescriptor(block, 255, 0);
            }

            std::vector<std::uint8_t> raw() const
            {
                std::vector<std::uint8_t> out;
                const std::size_t blocks = image_.size() / kBlock;
                out.reserve(blocks * 2352);
                for (std::size_t b = 0; b < blocks; ++b)
                {
                    std::uint8_t head[16] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
                    const std::size_t at = b + 150;
                    head[12] = static_cast<std::uint8_t>(at / 4500);
                    head[13] = static_cast<std::uint8_t>(at / 75 % 60);
                    head[14] = static_cast<std::uint8_t>(at % 75);
                    head[15] = 1;
                    out.insert(out.end(), head, head + 16);
                    out.insert(out.end(), image_.begin() + b * kBlock, image_.begin() + (b + 1) * kBlock);
                    out.insert(out.end(), 288, 0);
                }
                return out;
            }

            IsoOptions options_;
            Node root_;
            std::uint32_t next_ = 0;
            std::vector<std::uint8_t> image_;
            std::map<Node *, std::uint32_t> folderContinue_;
            std::vector<std::pair<std::uint32_t, std::string>> continues_;
        };
    } // namespace iso

    inline std::vector<std::uint8_t> makeIso(const std::vector<IsoFile> &files, const IsoOptions &options = {})
    {
        return iso::Writer(files, options).write();
    }
} // namespace hldstest
