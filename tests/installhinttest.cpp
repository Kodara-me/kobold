// SPDX-License-Identifier: MIT

#include "installhint.h"
#include "support/check.h"

using namespace Kobold;
using InstallHint::System;

TEST(readsTheDistribution)
{
    CHECK(InstallHint::systemFrom("NAME=\"Fedora Linux\"\nID=fedora\n") == System::Fedora);
    CHECK(InstallHint::systemFrom("ID=arch\n") == System::Arch);
    CHECK(InstallHint::systemFrom("ID=\"nobara\"\nID_LIKE=\"rhel centos fedora\"\n") == System::Fedora);
    CHECK(InstallHint::systemFrom("ID=cachyos\nID_LIKE=arch\n") == System::Arch);
    CHECK(InstallHint::systemFrom("NAME=\"arch\"\nID=debian\n") == System::Other);
    CHECK(InstallHint::systemFrom(std::string()) == System::Other);
}

// R21: on Fedora, the tools that are not packaged come from their official pages.
TEST(eachSystemHasItsOwnHint)
{
    EQUAL(InstallHint::kepubify(System::Arch), "install it with: paru -S kepubify");
    EQUAL(InstallHint::kepubifyUpdate(System::Arch), "install it with: paru -Syu kepubify");
    EQUAL(InstallHint::sevenZip(System::Fedora), "install it with: sudo dnf install 7zip");
    for (const System system : {System::Fedora, System::Other}) {
        CHECK(Text::contains(InstallHint::kepubify(system), "https://github.com/pgaskin/kepubify/releases"));
        CHECK(Text::contains(InstallHint::kcc(system), "https://github.com/ciromattia/kcc/releases"));
        CHECK(!Text::contains(InstallHint::kepubifyUpdate(system), "paru"));
    }
}

TEST_MAIN
