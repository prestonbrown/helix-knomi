// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.h"
#include "version_compare.h"

using namespace knomi;

TEST("versions parse with an optional v, prerelease and build") {
    Version v;
    CHECK(parse_version("1.2.3", &v));
    CHECK(v.major == 1 && v.minor == 2 && v.patch == 3 && v.pre.empty());
    CHECK(parse_version("v10.0.7-beta.2+build5", &v));
    CHECK(v.major == 10 && v.patch == 7 && v.pre == "beta.2");
}

TEST("malformed versions are rejected") {
    for (const char* bad : {"", "1", "1.2", "1.2.3.4", "a.b.c", "1.2.x", "1.2.3-", "1.2.3-a..b", "1.2.3+",
                            "1.-2.3", "1.2.3 ", "v", "1.2.3-be ta", "9999999999.0.0"})
        CHECK(!parse_version(bad, nullptr));
}

TEST("numeric parts compare as numbers") {
    CHECK(is_newer("0.10.0", "0.9.0"));
    CHECK(is_newer("1.0.0", "0.99.99"));
    CHECK(is_newer("0.1.1", "0.1.0"));
    CHECK(!is_newer("0.1.0", "0.1.0"));
    CHECK(!is_newer("0.1.0", "0.1.1"));
    CHECK(is_newer("v0.2.0", "0.1.0"));
}

TEST("a prerelease sorts before its release") {
    CHECK(is_newer("0.2.0", "0.2.0-beta.1"));
    CHECK(!is_newer("0.2.0-beta.1", "0.2.0"));
    CHECK(is_newer("0.2.0-beta.1", "0.1.9"));
}

TEST("prerelease identifiers follow semver precedence") {
    CHECK(is_newer("1.0.0-beta.2", "1.0.0-beta.1"));
    CHECK(is_newer("1.0.0-beta.11", "1.0.0-beta.2"));
    CHECK(is_newer("1.0.0-beta", "1.0.0-alpha"));
    CHECK(is_newer("1.0.0-beta.1", "1.0.0-beta"));
    CHECK(is_newer("1.0.0-alpha.beta", "1.0.0-alpha.1"));
    CHECK(!is_newer("1.0.0-alpha.1", "1.0.0-alpha.beta"));
    CHECK(is_newer("1.0.0-rc.1", "1.0.0-beta.11"));
}

TEST("build metadata is ignored and unparsable input is never newer") {
    CHECK(!is_newer("1.0.0+b2", "1.0.0+b1"));
    CHECK(!is_newer("garbage", "1.0.0"));
    CHECK(!is_newer("1.0.0", "garbage"));
}
