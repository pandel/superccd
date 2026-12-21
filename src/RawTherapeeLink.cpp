#include "RawTherapeeLink.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>

namespace {

const QString kPathSetting = QStringLiteral("rawTherapee/path");
const QString kProfileResource = QStringLiteral(":/rawtherapee/s3pro_dng.pp3");
const QString kProfileFileName = QStringLiteral("s3pro_dng.pp3");

QSettings appSettings()
{
    return QSettings(QStringLiteral("superccd"), QStringLiteral("superccd2dng"));
}

// The executable for a path that is either an executable or a macOS app bundle.
QString executableFor(const QString &path)
{
    const QFileInfo info(path);
    if (info.isBundle() || (info.isDir() && path.endsWith(QStringLiteral(".app")))) {
        const QString inside = QDir(path).filePath(QStringLiteral("Contents/MacOS/rawtherapee"));
        return QFileInfo(inside).isExecutable() ? inside : QString();
    }
    return info.isFile() && info.isExecutable() ? info.absoluteFilePath() : QString();
}

QString findInstalled()
{
#if defined(Q_OS_MACOS)
    QStringList folders = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    folders.append(QStringLiteral("/Applications"));
    for (const QString &folder : std::as_const(folders)) {
        // The newest version, should several be installed side by side.
        const QStringList bundles = QDir(folder).entryList({QStringLiteral("RawTherapee*.app")},
                                                           QDir::Dirs, QDir::Name | QDir::Reversed);
        for (const QString &bundle : bundles) {
            const QString executable = executableFor(QDir(folder).filePath(bundle));
            if (!executable.isEmpty()) {
                return executable;
            }
        }
    }
    return {};
#else
    const QString onPath = QStandardPaths::findExecutable(QStringLiteral("rawtherapee"));
    if (!onPath.isEmpty()) {
        return onPath;
    }
#if defined(Q_OS_WIN)
    // The installer puts each version into a folder of its own.
    for (const char *variable : {"ProgramFiles", "ProgramW6432"}) {
        const QDir base(QDir(qEnvironmentVariable(variable)).filePath(QStringLiteral("RawTherapee")));
        const QStringList versions = base.entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                                    QDir::Name | QDir::Reversed);
        for (const QString &version : versions) {
            const QString executable =
                executableFor(base.filePath(version + QStringLiteral("/rawtherapee.exe")));
            if (!executable.isEmpty()) {
                return executable;
            }
        }
    }
#endif
    return {};
#endif
}

#if defined(Q_OS_MACOS)
// The RawTherapee of rawtherapee.com runs in the macOS sandbox, which moves its
// home folder into a container named after the bundle identifier. Empty when
// there is no such container.
QString sandboxHome()
{
    QString identifier = QStringLiteral("com.rawtherapee.rawtherapee5");
    const QString executable = RawTherapeeLink::executablePath();
    if (!executable.isEmpty()) {
        // <bundle>/Contents/MacOS/rawtherapee
        const QString plist = QFileInfo(executable).dir().filePath(QStringLiteral("../Info.plist"));
        const QString found = QSettings(QDir::cleanPath(plist), QSettings::NativeFormat)
                                  .value(QStringLiteral("CFBundleIdentifier")).toString();
        if (!found.isEmpty()) {
            identifier = found;
        }
    }
    const QString home = QDir::homePath() + QStringLiteral("/Library/Containers/") + identifier
        + QStringLiteral("/Data");
    return QDir(home).exists() ? home : QString();
}
#endif

// Where RawTherapee keeps its "options" file and, by default, the profiles.
QString configFolder()
{
    const QString fromEnvironment = qEnvironmentVariable("RT_SETTINGS");
    if (QDir::isAbsolutePath(fromEnvironment)) {
        return fromEnvironment;
    }
#if defined(Q_OS_MACOS)
    const QString sandbox = sandboxHome();
    return (sandbox.isEmpty() ? QDir::homePath() : sandbox)
        + QStringLiteral("/Library/Application Support/RawTherapee/config");
#elif defined(Q_OS_WIN)
    return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath(QStringLiteral("RawTherapee"));
#else
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(QStringLiteral("RawTherapee"));
#endif
}

// The value of Directory in the [Profiles] group of RawTherapee's options file.
QString configuredProfileFolder(const QString &optionsPath)
{
    QFile file(optionsPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    QTextStream stream(&file);
    bool inProfiles = false;
    while (!stream.atEnd()) {
        const QString line = stream.readLine().trimmed();
        if (line.startsWith(QLatin1Char('['))) {
            inProfiles = line == QStringLiteral("[Profiles]");
        } else if (inProfiles && line.startsWith(QStringLiteral("Directory="))) {
            return line.mid(10).trimmed();
        }
    }
    return {};
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

namespace RawTherapeeLink {

QString executablePath()
{
    const QString chosen = executableFor(appSettings().value(kPathSetting).toString());
    return chosen.isEmpty() ? findInstalled() : chosen;
}

bool setApplicationPath(const QString &path)
{
    if (executableFor(path).isEmpty()) {
        return false;
    }
    appSettings().setValue(kPathSetting, path);
    return true;
}

bool open(const QString &path, QString *error)
{
    const QString executable = executablePath();
    if (executable.isEmpty()) {
        if (error) {
            *error = QObject::tr("RawTherapee was not found.");
        }
        return false;
    }
    QProcess process;
    process.setProgram(executable);
    process.setArguments({QDir::toNativeSeparators(path)});
    // RawTherapee must not hold on to the output of this application.
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    if (!process.startDetached()) {
        if (error) {
            *error = QObject::tr("Could not start %1.").arg(executable);
        }
        return false;
    }
    return true;
}

QString userProfileFolder()
{
    const QString config = configFolder();
    QString folder = configuredProfileFolder(QDir(config).filePath(QStringLiteral("options")));
    if (folder.isEmpty()) {
        folder = QStringLiteral("profiles");
    }
    return QDir::isAbsolutePath(folder) ? folder : QDir(config).filePath(folder);
}

InstallResult installProfile(bool overwrite, QString *installedPath, QString *error)
{
    const QString folder = userProfileFolder();
    const QString target = QDir(folder).filePath(kProfileFileName);
    if (installedPath) {
        *installedPath = target;
    }
    const QByteArray profile = readAll(kProfileResource);
    if (profile.isEmpty()) {
        if (error) {
            *error = QObject::tr("The profile is missing from the application.");
        }
        return InstallResult::Failed;
    }
#if defined(Q_OS_MACOS)
    // Before its first start it is not known whether this RawTherapee uses the
    // sandbox, and so where it will look for its profiles.
    if (!QDir(configFolder()).exists()) {
        if (error) {
            *error = QObject::tr("RawTherapee has no settings folder yet. Start RawTherapee "
                                 "once, quit it, and install the profile again.");
        }
        return InstallResult::Failed;
    }
#endif
    if (QFile::exists(target)) {
        if (readAll(target) == profile) {
            return InstallResult::AlreadyInstalled;
        }
        if (!overwrite) {
            return InstallResult::Differs;
        }
    }
    QFile file(target);
    if (!QDir().mkpath(folder) || !file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || file.write(profile) != profile.size()) {
        if (error) {
            *error = QObject::tr("Could not write %1.").arg(target);
        }
        return InstallResult::Failed;
    }
    return InstallResult::Installed;
}

} // namespace RawTherapeeLink
