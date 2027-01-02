// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_FASTWINDOW_PRE_QT_BOOTSTRAP_H
#define SNOW_SHOT_FASTWINDOW_PRE_QT_BOOTSTRAP_H

#include "snow_shot/fastwindow/fw_args.h"
#include "snow_shot/fastwindow/launch_config.h"

namespace snow_shot::fastwindow {

enum class BootstrapAction {
    Continue,
    ExitClean,
    ExitConfigError,
};

struct PreQtBootstrapResult {
    BootstrapAction action = BootstrapAction::Continue;
    int exitCode = 0;
    FwArgs fwArgs;
    LaunchConfig launchConfig;
};

[[nodiscard]] PreQtBootstrapResult bootstrapPreQt(int argc, char* argv[]);

} // namespace snow_shot::fastwindow

#endif // SNOW_SHOT_FASTWINDOW_PRE_QT_BOOTSTRAP_H
