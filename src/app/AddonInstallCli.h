#pragma once

namespace drift::addon {

// `drift --headless --install-addons <id,id,...> [--addons-root <dir>]`: true when argv carries
// either flag. --addons-root on its own is refused by runAddonInstall rather than read as a
// project path.
bool wantsAddonInstall(int argc, char *argv[]);

// Installs the ids (and the dependencies the store catalog names) with AddonManager and exits:
// progress on stderr, non-zero when any id is unknown or fails. --addons-root writes the install
// there instead of the user's addons directory, which is how an image build fills the read-only
// system root (drift::addon::systemAddonsDir()). Needs the application object and runs before
// anything else in the headless process. Returns the exit code.
int runAddonInstall(int argc, char *argv[]);

} // namespace drift::addon
