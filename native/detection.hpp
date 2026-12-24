#pragma once
#include <ocha.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
#include "../plugins/shared/web_support.hpp"
#endif

namespace ocha {
namespace detection {
using std::string;
using std::string_view;

inline string fold(string text) {
    for (char &c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}
inline string_view leaf(string_view name) {
    return name.substr(name.rfind('/') + 1);
}

inline string extension(string_view name) {
    const auto dot = name.rfind('.');
    return dot == name.npos ? string{} : string(name.substr(dot));
}

// An empty suffix selects extensionless entries, including numbered scenarios.
// Filter just that extension's in-memory list once, preserving original case.
inline const char *listFiles(std::map<string, string> &index, const char *query) {
    if (index.empty() || !query) return nullptr;
    const auto key = fold(query);
    if (auto found = index.find(key); found != index.end()) return found->second.c_str();
    if (key.empty()) return "";
    auto group = index.find(extension(key));
    if (group == index.end()) return "";
    auto &filtered = index[key];
    string_view paths = group->second;
    while (!paths.empty()) {
        const auto eol = paths.find('\n');
        const auto path = paths.substr(0, eol);
        const auto name = fold(string(leaf(path)));
        if (key.front() == '.' ? name.ends_with(key) : name == key)
            filtered.append(path).push_back('\n');
        if (eol == paths.npos) break;
        paths.remove_prefix(eol + 1);
    }
    return filtered.c_str();
}

// Own the registration data even if a plugin constructed it on its stack.
struct Detector {
    string path, tag, prefix, contains, companion, second, asset;
    unsigned minimum, tail, page;
    bool source;
    explicit Detector(const OchaDetector &d)
        : path(fold(d.path)), tag(d.tag), prefix(d.prefix ? d.prefix : "", d.length),
          contains(d.contains ? d.contains : ""), companion(fold(d.companion ? d.companion : "")),
          second(d.second ? d.second : ""), asset(d.asset ? d.asset : ""),
          minimum(d.minimum), tail(d.tail), page(d.page), source(d.source != 0) {}

    bool matchesPath(string_view name) const {
        return name.ends_with(path) &&
               (path.front() == '.' || name.size() == path.size() ||
                name[name.size() - path.size() - 1] == '/');
    }
};

struct RuleRef {
    const Detector *rule;
    size_t module, rank;
};

struct Match {
    const Detector *rule = nullptr;
    string entry;
    size_t rank = SIZE_MAX, position = SIZE_MAX;
    bool prefers(size_t priority, size_t row) const {
        return priority < rank || (priority == rank && row < position);
    }
};

// The plan borrows immutable detectors from the loaded modules.
struct Plan {
    std::unordered_map<string_view, std::vector<RuleRef>> byName;
    std::unordered_set<string_view> companions;

    void add(size_t module, const std::vector<Detector> &rules) {
        size_t rank = 0; // Native detectors follow declaration order. Pages have their own queue.
        for (const auto &rule : rules) {
            if (rule.page) {
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
                for (auto key : {".html", ".htm"})
                    byName[key].push_back({&rule, module, 0});
#endif
                continue;
            }
            byName[leaf(rule.path)].push_back({&rule, module, rank++});
            if (!rule.companion.empty()) companions.insert(leaf(rule.companion));
        }
    }
};

class Scan {
    const Plan &plan;
    const string data;
    std::vector<RuleRef> active;
    std::unordered_set<string> present;
    struct Pending {
        RuleRef ref;
        string entry, companion;
        size_t position;
    };
    std::vector<Pending> pending;
    size_t position = 0;
    std::array<char, 16384> head;
    std::array<char, OCHA_MAX_PREFIX> tail;
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
    size_t pages = 0;
#endif

    void accept(RuleRef ref, const string &entry, size_t row) {
        auto &best = matches[ref.module];
        if (best.prefers(ref.rank, row)) best = {ref.rule, entry, ref.rank, row};
    }

    static bool test(const Detector &rule, string_view bytes) {
        if (!bytes.starts_with(rule.prefix)) return false;
        if (rule.contains.empty()) return true;
        if (rule.tail) return bytes.ends_with(rule.contains);
        return bytes.substr(0, 16384).find(rule.contains) != string_view::npos;
    }

    struct ReadPlan {
        size_t first = 0, last = 0;
        bool page = false;
    };

    ReadPlan collect(string_view name, string_view file) {
        active.clear();
        ReadPlan reads;
        auto lookup = [&](string_view key) {
            auto it = plan.byName.find(key);
            if (it == plan.byName.end()) return;
            for (auto ref : it->second) {
                const auto &rule = *ref.rule;
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
                if (rule.page) {
                    if (pages > 256) continue;
                    ref.rank = file == "index.html" || file == "index.htm" ? 0 : 1;
                    reads.page = true;
                    active.push_back(ref);
                    continue;
                }
#endif
                if (!matches[ref.module].prefers(ref.rank, position)) continue;
                // The index already matched a basename or suffix. Only rules
                // containing a directory need to compare the full path.
                if (rule.path != key && !rule.matchesPath(name)) continue;
                active.push_back(ref);
                if (rule.tail) reads.last = std::max<size_t>(reads.last, rule.tail);
                else reads.first = std::max(reads.first, rule.contains.empty() ? rule.prefix.size() : head.size());
            }
        };
        lookup(file);
        for (auto dot = file.find('.', 1); dot != file.npos; dot = file.find('.', dot + 1))
            lookup(file.substr(dot));
        return reads;
    }

    // Reuse bytes covered by the prefix when the two read ranges overlap.
    string_view readTail(std::ifstream &stream, uint64_t size, size_t count, string_view start) {
        count = size_t(std::min<uint64_t>(count, size));
        if (start.size() == size) return start.substr(start.size() - count);

        const auto missing = size_t(std::min<uint64_t>(count, size - start.size()));
        const auto overlap = count - missing;
        if (overlap) std::memcpy(tail.data(), start.data() + start.size() - overlap, overlap);
        ++tailReads;
        if (!stream.seekg(-std::streamoff(missing), std::ios::end).read(tail.data() + overlap, missing))
            return {};
        return {tail.data(), count};
    }

    void matchFile(RuleRef ref, const string &entry, const string &name, string_view start, string_view end) {
        const auto &rule = *ref.rule;
        if (!matches[ref.module].prefers(ref.rank, position) || rule.tail > end.size()) return;
        if (!test(rule, rule.tail ? end.substr(end.size() - rule.tail) : start)) return;
        if (!rule.companion.empty()) {
            auto expected = name.substr(0, name.size() - rule.path.size()) + rule.companion;
            if (!present.contains(expected)) {
                pending.push_back({ref, entry, std::move(expected), position});
                return;
            }
        }
        accept(ref, entry, position);
    }

#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
    struct WebPage {
        string html, body, root;
        std::optional<bool> validScripts;

        bool matches(const Detector &rule) {
            if (body.find(rule.contains) == body.npos || body.find(rule.second) == body.npos) return false;
            if (!validScripts.has_value()) validScripts = web::scripts(html, body, root);
            return *validScripts && (rule.asset.empty() || web::regular(root, rule.asset));
        }
    };
#endif

  public:
    // Kept per scan so tests can assert I/O work independently of OS cache timing.
    size_t opens = 0, headReads = 0, tailReads = 0;
    std::vector<Match> matches;
    // Original resources and local web exports may coexist in the same folder.
    std::map<size_t, std::vector<Match>> pageMatches;
    std::map<string, string> fileIndex;
    bool hasHtml = false;
    Scan(const Plan &compiled, const string &directory, size_t modules)
        : plan(compiled), data(directory), matches(modules) {}

    void visit(const string &entry) {
        ++position;
        if (!ocha_valid_path_n(entry.data(), entry.size())) return;
        const auto name = fold(entry);
        const auto file = leaf(name);
        const bool html = file.ends_with(".html") || file.ends_with(".htm");
        hasHtml |= html;
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
        if (html) ++pages;
#endif
        fileIndex[extension(file)].append(entry).push_back('\n');
        const bool companion = plan.companions.contains(file);
        const auto reads = collect(name, file);
        if (active.empty() && !companion) return;

        const auto path = data + "/" + entry;
        ++opens;
        std::ifstream stream(std::filesystem::path(reinterpret_cast<const char8_t *>(path.c_str())),
                             std::ios::binary | std::ios::ate);
        const auto length = stream.tellg();
        if (length <= 0) return;
        const auto size = static_cast<uint64_t>(length);
        if (companion) present.insert(name);
        if (active.empty()) return;

        // A single open, one shared prefix and at most one non-overlapping tail read.
        string_view start, end;
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
        WebPage page;
        if (reads.page && size >= 40 && size <= (16u << 20)) {
            ++headReads;
            page.html.resize(size_t(size));
            if (!stream.seekg(0).read(page.html.data(), page.html.size())) return;
            start = page.html;
            if (start.find('\0') == string::npos) {
                page.body = web::asciiLower(page.html);
                page.root = path.substr(0, path.rfind('/') + 1);
            }
        }
#endif
        if (start.empty() && reads.first) {
            ++headReads;
            const auto first = size_t(std::min<uint64_t>(reads.first, size));
            if (!stream.seekg(0).read(head.data(), first)) return;
            start = {head.data(), first};
        }
        if (reads.last) {
            end = readTail(stream, size, reads.last, start);
            if (end.empty()) return;
        }
        for (auto ref : active) {
            if (size < ref.rule->minimum) continue;
#if defined(__ANDROID__) || defined(OCHA_WEB_HOST_TEST)
            if (ref.rule->page) {
                if (!page.matches(*ref.rule)) continue;
                auto &list = pageMatches[ref.module];
                if (list.empty() || list.back().position != position)
                    list.push_back({ref.rule, entry, ref.rank, position});
                continue;
            }
#endif
            matchFile(ref, entry, name, start, end);
        }
    }

    void finish() {
        for (const auto &p : pending)
            if (present.contains(p.companion)) accept(p.ref, p.entry, p.position);
        for (auto &[module, entries] : pageMatches)
            std::stable_sort(entries.begin(), entries.end(),
                             [](const Match &a, const Match &b) { return a.rank < b.rank; });
    }
};
} // namespace detection
} // namespace ocha
