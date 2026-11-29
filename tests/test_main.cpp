// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"

namespace knomi_test {
std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}
int failures = 0;
}  // namespace knomi_test

int main() {
    for (auto& c : knomi_test::registry()) {
        const int before = knomi_test::failures;
        c.fn();
        std::printf("%s %s\n", knomi_test::failures == before ? "ok  " : "FAIL", c.name);
    }
    std::printf("%zu cases, %d failed checks\n", knomi_test::registry().size(), knomi_test::failures);
    return knomi_test::failures ? 1 : 0;
}
