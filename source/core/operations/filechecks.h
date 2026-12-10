#pragma once

#include <QString>
#include <QtGlobal>

namespace Waypoint
{

/**
 * Checks on files about to be committed or sent (specs.md, seção 7.3):
 * sizes that GitHub warns about or refuses, and names that look like secrets.
 */
namespace FileChecks
{
/// GitHub warns from this size on.
constexpr qint64 largeFileBytes = 50LL * 1024 * 1024;
/// GitHub refuses files from this size on.
constexpr qint64 refusedFileBytes = 100LL * 1024 * 1024;

/// .env, id_rsa, id_ed25519, *.pem, *.key, credentials*
bool looksLikeSecret(const QString &path);
} // namespace FileChecks

} // namespace Waypoint
