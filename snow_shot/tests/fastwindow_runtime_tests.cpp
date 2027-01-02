// SPDX-License-Identifier: GPL-3.0-or-later
#include "fastwindow_test_support.h"

#include "snow_shot/fastwindow/fw_args.h"
#include "snow_shot/fastwindow/launch_config.h"
#include "snow_shot/fastwindow/single_instance_state.h"
#include "snow_shot/fastwindow/window_bounds.h"
#include "snow_shot/storage/internalpaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

namespace {

using namespace snow_shot::fastwindow;
using snow_shot::fastwindow::tests::require;
using snow_shot::fastwindow::tests::sampleAbsPath;
using snow_shot::fastwindow::tests::writeUtf8File;

void testFwArgsParsingAndStripping() {
    const FwArgs defaults = parseFwArgs({});
    require(!defaults.launched && defaults.action == u"toggle" && defaults.mode == u"default" &&
                defaults.command.isEmpty() && !defaults.x && !defaults.y && !defaults.width &&
                !defaults.height,
            "default FwArgs values");

    const QStringList args{
        QStringLiteral("snow_shot.exe"),   QStringLiteral("--fw-launched"),
        QStringLiteral("--fw-action"),     QStringLiteral("hide"),
        QStringLiteral("--fw-mode=top"),   QStringLiteral("--fw-command"),
        QStringLiteral("open-settings"),   QStringLiteral("--fw-x"),
        QStringLiteral("-120"),            QStringLiteral("--fw-y=84"),
        QStringLiteral("--fw-width"),      QStringLiteral("1024"),
        QStringLiteral("--fw-height=700"), QStringLiteral("--instance"),
        QStringLiteral("iso-a"),           QStringLiteral("--data-dir=C:/isolated"),
        QStringLiteral("--show-main-window"),
    };
    const FwArgs parsed = parseFwArgs(args);
    require(parsed.launched && parsed.action == u"hide" && parsed.mode == u"top" &&
                parsed.command == u"open-settings" && parsed.x == -120 && parsed.y == 84 &&
                parsed.width == 1024 && parsed.height == 700,
            "parse valid FastWindow CLI flags");

    const FwArgs invalid = parseFwArgs({
        QStringLiteral("--fw-action"),
        QStringLiteral("bogus"),
        QStringLiteral("--fw-mode"),
        QStringLiteral("invalid"),
        QStringLiteral("--fw-command"),
        QStringLiteral("--fw-launched"),
        QStringLiteral("--fw-width"),
        QStringLiteral("0"),
        QStringLiteral("--fw-height"),
        QStringLiteral("-5"),
    });
    require(invalid.launched && invalid.action == u"toggle" && invalid.mode == u"default" &&
                invalid.command.isEmpty() && !invalid.width && !invalid.height,
            "invalid FastWindow flag values fall back cleanly");

    const QStringList stripped = stripFastWindowArgs(args);
    require(stripped == QStringList{QStringLiteral("snow_shot.exe"),
                                    QStringLiteral("--show-main-window")},
            "stripFastWindowArgs removes all FastWindow and isolation flags");
}

void testLaunchConfigPrecedenceAndFailFast() {
    QTemporaryDir tempRoot;
    require(tempRoot.isValid(), "create temp dir for launch config tests");
    const QString appRoot = tempRoot.filePath(QStringLiteral("app"));
    const QString binDir = QDir(appRoot).filePath(QStringLiteral("bin"));
    require(QDir().mkpath(binDir), "create bin dir");
    writeUtf8File(QDir(appRoot).filePath(QStringLiteral("fw-app.json")), "{}");

    require(resolveDefaultAppRoot(binDir) == QDir::cleanPath(appRoot),
            "resolveDefaultAppRoot detects bin/ under fw-app.json root");

    const auto emptyEnv = [](QStringView) -> std::optional<QString> { return std::nullopt; };
    const auto defResult = resolveLaunchConfig(binDir, {}, emptyEnv);
    require(defResult.ok && !defResult.config.hasOverrides() &&
                defResult.config.desktopIdentifier == u"com.snowshot.app" &&
                defResult.config.userDataDir == QDir(appRoot).filePath(QStringLiteral("user-data")),
            "default portable launch config");

    const QString fileDir = sampleAbsPath(QStringLiteral("from-file"));
    const QString envDir = sampleAbsPath(QStringLiteral("from-env"));
    const QString cliDir = sampleAbsPath(QStringLiteral("from-cli"));

    const QByteArray bomJson =
        QByteArray("\xEF\xBB\xBF") +
        QJsonDocument(QJsonObject{{QStringLiteral("instance"), QStringLiteral("file-inst")},
                                  {QStringLiteral("dataDir"), fileDir}})
            .toJson(QJsonDocument::Compact);
    writeUtf8File(QDir(appRoot).filePath(QStringLiteral("launch.local.json")), bomJson);

    const auto fileRes = resolveLaunchConfig(binDir, {}, emptyEnv);
    require(fileRes.ok && fileRes.config.instance == u"file-inst" &&
                fileRes.config.instanceSource == OverrideSource::LaunchFile &&
                fileRes.config.dataDirOverride == QDir::cleanPath(fileDir) &&
                fileRes.config.dataDirSource == OverrideSource::LaunchFile &&
                fileRes.config.singleInstancePath ==
                    QDir(fileDir).filePath(QStringLiteral("single-instance.json")),
            "launch.local.json with BOM parsed and isolated singleInstancePath set");

    const auto envLookup = [&](QStringView key) -> std::optional<QString> {
        if (key == kEnvInstance) {
            return QStringLiteral("env-inst");
        }
        if (key == kEnvDataDir) {
            return envDir;
        }
        return std::nullopt;
    };
    const auto envRes = resolveLaunchConfig(binDir, {}, envLookup);
    require(envRes.ok && envRes.config.instance == u"env-inst" &&
                envRes.config.instanceSource == OverrideSource::Env &&
                envRes.config.dataDirOverride == QDir::cleanPath(envDir) &&
                envRes.config.dataDirSource == OverrideSource::Env,
            "env overrides launch.local.json");

    const auto cliRes = resolveLaunchConfig(
        binDir,
        {QStringLiteral("--instance"), QStringLiteral("cli-inst"),
         QStringLiteral("--data-dir=") + cliDir},
        envLookup);
    require(cliRes.ok && cliRes.config.instance == u"cli-inst" &&
                cliRes.config.instanceSource == OverrideSource::Cli &&
                cliRes.config.dataDirOverride == QDir::cleanPath(cliDir) &&
                cliRes.config.dataDirSource == OverrideSource::Cli &&
                cliRes.config.desktopIdentifier == u"com.snowshot.app.cli-inst" &&
                cliRes.config.activeOverrides.size() == 2,
            "CLI overrides env and launch.local.json");

    const auto badEnv = [](QStringView key) -> std::optional<QString> {
        if (key == kEnvInstance) {
            return QStringLiteral("../escape");
        }
        return std::nullopt;
    };
    require(!resolveLaunchConfig(binDir, {QStringLiteral("--instance=good")}, badEnv).ok,
            "invalid env fails fast even when CLI overrides");

    require(!resolveLaunchConfig(binDir, {QStringLiteral("--instance")}, emptyEnv).ok,
            "missing --instance value fails fast");
    require(!resolveLaunchConfig(binDir, {QStringLiteral("--data-dir=relative/path")}, emptyEnv).ok,
            "relative --data-dir fails fast");
    require(!resolveLaunchConfig(binDir, {QStringLiteral("--instance=foo..bar")}, emptyEnv).ok,
            "instance containing .. fails fast");
    require(!resolveLaunchConfig(binDir, {QStringLiteral("--instance=-bad")}, emptyEnv).ok,
            "instance starting with - fails fast");

    writeUtf8File(QDir(appRoot).filePath(QStringLiteral("launch.local.json")),
                  R"({"unknownKey":"x"})");
    require(!resolveLaunchConfig(binDir, {}, emptyEnv).ok, "unknown key fails fast");

    writeUtf8File(QDir(appRoot).filePath(QStringLiteral("launch.local.json")), "{corrupt");
    require(!resolveLaunchConfig(binDir, {}, emptyEnv).ok, "corrupt JSON fails fast");

    writeUtf8File(QDir(appRoot).filePath(QStringLiteral("launch.local.json")),
                  R"({"dataDir":"rel/dir"})");
    require(!resolveLaunchConfig(binDir, {}, emptyEnv).ok, "relative dataDir in file fails fast");
}

void testSingleInstanceSchemaValidation() {
    SingleInstanceRecord rec;
    rec.appId = QStringLiteral("snow-shot");
    rec.desktopIdentifier = QStringLiteral("com.snowshot.app.iso-a");
    rec.serverId = QStringLiteral("single-instance");
    rec.addr = QStringLiteral("127.0.0.1:45123");
    rec.token = QStringLiteral("snow-shot-single-abcdef0123456789");
    rec.pid = 4242;
    rec.updatedAt = 1000;

    const QByteArray bytes = serializeSingleInstanceRecord(rec);
    const auto parsed =
        parseAndValidateSingleInstanceRecord(bytes, QStringLiteral("com.snowshot.app.iso-a"));
    require(parsed.has_value() && *parsed == rec, "valid single-instance.json round-trips");

    require(
        !parseAndValidateSingleInstanceRecord(bytes, QStringLiteral("com.snowshot.app")).has_value(),
        "mismatched desktopIdentifier rejected");

    auto badAddr = rec;
    badAddr.addr = QStringLiteral("192.168.1.5:45123");
    require(!parseAndValidateSingleInstanceRecord(serializeSingleInstanceRecord(badAddr),
                                                  rec.desktopIdentifier)
                 .has_value(),
            "non-loopback addr rejected");

    auto zeroPort = rec;
    zeroPort.addr = QStringLiteral("127.0.0.1:0");
    require(!parseAndValidateSingleInstanceRecord(serializeSingleInstanceRecord(zeroPort),
                                                  rec.desktopIdentifier)
                 .has_value(),
            "port 0 rejected");

    FwArgs hideArgs;
    hideArgs.action = QStringLiteral("hide");
    require(computeForwardedAction(hideArgs) == u"hide", "forwarded hide action");
    FwArgs closeLaunched;
    closeLaunched.launched = true;
    closeLaunched.action = QStringLiteral("close");
    require(computeForwardedAction(closeLaunched) == u"close", "forwarded close when launched");
    FwArgs closeStandalone;
    closeStandalone.launched = false;
    closeStandalone.action = QStringLiteral("close");
    require(computeForwardedAction(closeStandalone) == u"show",
            "standalone close forwards as show");
}

void testWindowBoundsResolution() {
    const QVector<MonitorRect> monitors{
        MonitorRect{0, 0, 1920, 1080},
        MonitorRect{1920, 0, 1920, 1080},
    };
    const PersistedWindowBounds validSaved{WindowBounds{2000, 120, 1000, 700}, true};

    FwArgs cliFull;
    cliFull.x = 100;
    cliFull.y = 80;
    cliFull.width = 900;
    cliFull.height = 600;
    const StartupBoundsPlan fullPlan = resolveStartupBounds(cliFull, validSaved, monitors);
    require(fullPlan.bounds == WindowBounds{100, 80, 900, 600} && !fullPlan.maximize,
            "full CLI bounds override persisted and clear maximize");

    const StartupBoundsPlan savedPlan = resolveStartupBounds(FwArgs{}, validSaved, monitors);
    require(savedPlan.bounds == validSaved.bounds && savedPlan.maximize,
            "valid persisted bounds on secondary monitor preserved");

    const QVector<MonitorRect> singleMonitor{MonitorRect{0, 0, 1920, 1080}};
    const StartupBoundsPlan disconnectedPlan =
        resolveStartupBounds(FwArgs{}, validSaved, singleMonitor);
    require(disconnectedPlan.bounds == WindowBounds{460, 190, 1000, 700} &&
                disconnectedPlan.maximize,
            "disconnected monitor bounds recenter on primary");

    FwArgs cliPosOnly;
    cliPosOnly.x = 50;
    cliPosOnly.y = 60;
    const StartupBoundsPlan partialPlan = resolveStartupBounds(cliPosOnly, validSaved, monitors);
    require(partialPlan.bounds == WindowBounds{50, 60, 1000, 700} && !partialPlan.maximize,
            "partial CLI pos merges with persisted size");

    const PersistedWindowBounds hiddenSaved{WindowBounds{-10000, -10000, 1000, 700}, false};
    const StartupBoundsPlan fallbackPlan =
        resolveStartupBounds(FwArgs{}, hiddenSaved, singleMonitor);
    require(fallbackPlan.bounds == WindowBounds{320, 160, 1280, 760} && !fallbackPlan.maximize,
            "hidden -10000 persisted bounds fall back to centered 1280x760");

    QTemporaryDir boundsDir;
    require(boundsDir.isValid(), "temp dir for window bounds file");
    const QString boundsPath = boundsDir.filePath(QStringLiteral("window-bounds.json"));
    require(!savePersistedWindowBounds(boundsPath, hiddenSaved),
            "refuse to persist offscreen -10000 bounds");
    require(savePersistedWindowBounds(boundsPath, validSaved), "persist valid bounds");
    const auto reloaded = loadPersistedWindowBounds(boundsPath);
    require(reloaded.has_value() && *reloaded == validSaved, "reload persisted bounds");
}

void testStrictIsolatedStorageLayout() {
    QTemporaryDir isolatedDir;
    require(isolatedDir.isValid(), "temp dir for strict isolated storage layout");
    const QString userData = isolatedDir.filePath(QStringLiteral("user-data"));
    snow_shot::storage::PathInputs inputs;
    inputs.executableDirectory = isolatedDir.filePath(QStringLiteral("bin"));
    inputs.explicitPortableDirectory = userData;
    inputs.strictIsolated = true;

    const auto inspected = snow_shot::storage::inspectStorageLayout(inputs);
    require(inspected.strictIsolated && inspected.systemData.isEmpty() &&
                inspected.localData.isEmpty(),
            "strict isolated inspect never populates platform AppData paths");

    const auto prepared = snow_shot::storage::prepareStorageLayout(inspected);
    require(prepared.portable() && prepared.strictIsolated && !prepared.defaultDirectory.isEmpty() &&
                prepared.systemData == prepared.defaultDirectory &&
                prepared.localData == prepared.defaultDirectory &&
                prepared.legacyLocalData == prepared.defaultDirectory &&
                prepared.systemCache == prepared.cache &&
                prepared.previousRuntimeDirectory.isEmpty(),
            "strict isolated prepare binds all storage paths inside explicit portable root");
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    testFwArgsParsingAndStripping();
    testLaunchConfigPrecedenceAndFailFast();
    testSingleInstanceSchemaValidation();
    testWindowBoundsResolution();
    snow_shot::fastwindow::tests::runControlServerHttpTests();
    testStrictIsolatedStorageLayout();
    return 0;
}
