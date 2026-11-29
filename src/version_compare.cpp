// SPDX-License-Identifier: GPL-3.0-or-later
#include "version_compare.h"

#include <vector>

namespace knomi {

namespace {

bool all_digits(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

bool parse_number(const std::string& s, uint32_t* out) {
    if (!all_digits(s) || s.size() > 9) return false;
    uint32_t v = 0;
    for (char c : s) v = v * 10 + static_cast<uint32_t>(c - '0');
    *out = v;
    return true;
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> parts;
    size_t b = 0;
    for (;;) {
        const size_t e = s.find(sep, b);
        if (e == std::string::npos) {
            parts.push_back(s.substr(b));
            return parts;
        }
        parts.push_back(s.substr(b, e - b));
        b = e + 1;
    }
}

bool pre_ok(const std::string& pre) {
    for (const std::string& id : split(pre, '.')) {
        if (id.empty()) return false;
        for (char c : id)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-'))
                return false;
    }
    return true;
}

int cmp(uint64_t a, uint64_t b) { return a < b ? -1 : (a > b ? 1 : 0); }

// One prerelease identifier against another.
int compare_identifier(const std::string& a, const std::string& b) {
    const bool na = all_digits(a), nb = all_digits(b);
    if (na && nb) {
        if (a.size() != b.size()) return cmp(a.size(), b.size());  // no leading-zero ambiguity
        return a < b ? -1 : (a > b ? 1 : 0);
    }
    if (na) return -1;
    if (nb) return 1;
    return a < b ? -1 : (a > b ? 1 : 0);
}

}  // namespace

bool parse_version(const std::string& text, Version* out) {
    std::string s = text;
    if (!s.empty() && s[0] == 'v') s.erase(0, 1);
    const size_t plus = s.find('+');
    if (plus != std::string::npos) {
        if (plus + 1 >= s.size()) return false;
        s.erase(plus);
    }
    Version v;
    const size_t dash = s.find('-');
    if (dash != std::string::npos) {
        v.pre = s.substr(dash + 1);
        if (!pre_ok(v.pre)) return false;
        s.erase(dash);
    }
    const std::vector<std::string> nums = split(s, '.');
    if (nums.size() != 3 || !parse_number(nums[0], &v.major) || !parse_number(nums[1], &v.minor) ||
        !parse_number(nums[2], &v.patch))
        return false;
    if (out) *out = v;
    return true;
}

int compare_versions(const Version& a, const Version& b) {
    if (int c = cmp(a.major, b.major)) return c;
    if (int c = cmp(a.minor, b.minor)) return c;
    if (int c = cmp(a.patch, b.patch)) return c;
    if (a.pre.empty() || b.pre.empty()) return a.pre.empty() == b.pre.empty() ? 0 : (a.pre.empty() ? 1 : -1);
    const std::vector<std::string> pa = split(a.pre, '.'), pb = split(b.pre, '.');
    for (size_t i = 0; i < pa.size() && i < pb.size(); i++)
        if (int c = compare_identifier(pa[i], pb[i])) return c;
    return cmp(pa.size(), pb.size());
}

bool is_newer(const std::string& latest, const std::string& current) {
    Version l, c;
    return parse_version(latest, &l) && parse_version(current, &c) && compare_versions(l, c) > 0;
}

}  // namespace knomi
