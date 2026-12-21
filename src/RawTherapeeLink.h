#pragma once

#include <QString>

// Finds an installed RawTherapee, hands files to it and installs the processing
// profile that ships with this application into its profile folder.
namespace RawTherapeeLink {

enum class InstallResult {
    Installed,
    AlreadyInstalled,
    // A different file of that name is in the profile folder; nothing was written.
    Differs,
    Failed,
};

// The RawTherapee executable: the one the user chose, otherwise the one found in
// the usual places of the platform. Empty when there is none.
QString executablePath();

// Stores the user's choice of RawTherapee. On macOS this may be the app bundle.
// Returns false, and stores nothing, when no executable is found there.
bool setApplicationPath(const QString &path);

// Starts RawTherapee with a file (opens its editor) or a folder (opens its file
// browser there).
bool open(const QString &path, QString *error);

// The folder RawTherapee lists the user's processing profiles from.
QString userProfileFolder();

// Copies the profile for the converted DNGs into userProfileFolder().
InstallResult installProfile(bool overwrite, QString *installedPath, QString *error);

} // namespace RawTherapeeLink
