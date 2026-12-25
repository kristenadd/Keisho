// ██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
// ██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
// █████╔╝ █████╗  ██║███████╗███████║██║   ██║
// ██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
// ██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
// ╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
//            継 承  ( k e i s h ō )
//
// A Sega Model 1, 2 & 3 arcade emulator.
// Copyright (c) 2025+ Daniel Martin (dmanlfc)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This header must not be removed. Keisho is licensed under the GNU General
// Public License, version 3 or later, with additional terms under section 7 of
// that licence. See LICENSE and NOTICE.
#include "core/safe_file.h"

#include "core/log.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#  include <io.h>
#else
#  include <fcntl.h>
#  include <unistd.h>
#endif

namespace sm2::core {
namespace {

bool sync_to_storage(std::FILE* handle)
{
#ifdef _WIN32
    return _commit(_fileno(handle)) == 0;
#else
    return ::fsync(::fileno(handle)) == 0;
#endif
}

/// Make the rename itself last. Not every file system can sync a directory,
/// and without it the file is still whole (old or new), so failure is fine.
void sync_directory([[maybe_unused]] const std::filesystem::path& directory)
{
#ifndef _WIN32
    const std::string name = directory.empty() ? std::string(".") : directory.string();
    const int         fd   = ::open(name.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        (void)::fsync(fd);
        ::close(fd);
    }
#endif
}

}  // namespace

bool write_file_safely(const std::string& path, const void* data, usize size)
{
    const std::string temp   = path + ".tmp";
    std::FILE*        handle = std::fopen(temp.c_str(), "wb");
    if (handle == nullptr) {
        SM2_WARN("could not write '%s': %s", temp.c_str(), std::strerror(errno));
        return false;
    }

    // The sync must come before the rename: the cabinet mounts /data with
    // noauto_da_alloc, so a rename alone can still leave an empty file.
    errno     = 0;
    bool good = std::fwrite(data, 1, size, handle) == size && std::fflush(handle) == 0
             && sync_to_storage(handle);
    int  code = errno;
    if (std::fclose(handle) != 0 && good) {
        good = false;
        code = errno;
    }

    std::error_code error;
    if (!good) {
        SM2_WARN("could not save '%s': %s; keeping the old file", path.c_str(),
                 std::strerror(code));
        std::filesystem::remove(temp, error);
        return false;
    }

    std::filesystem::rename(temp, path, error);
    if (error) {
        SM2_WARN("could not save '%s': %s; keeping the old file", path.c_str(),
                 error.message().c_str());
        std::error_code ignored;
        std::filesystem::remove(temp, ignored);
        return false;
    }
    sync_directory(std::filesystem::path(path).parent_path());
    return true;
}

}  // namespace sm2::core
