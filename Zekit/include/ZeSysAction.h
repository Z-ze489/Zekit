/// @file ZeSysAction.h
/// @brief Kit::Sys -- OS-level desktop actions: hand a path to the platform shell.
///
/// All functions take UTF-8 paths (library-wide convention) and dispatch the
/// request to the operating system; they never block on the launched
/// application and own no resources.
///
/// @par Example
/// @code
/// Kit::Sys::OpenInFileExplorer("D:/work/project");
/// @endcode

#pragma once

#include <string>

namespace Kit {

    /// @brief Fire-and-forget desktop actions delegated to the OS shell
    namespace Sys {

        /// @brief Opens a path in the platform file manager.
        ///
        /// - Folder: opens a window showing the folder itself.
        /// - File: opens the parent folder with the file selected
        ///   (Windows: `explorer /select`; Linux: the freedesktop
        ///   FileManager1 contract when the desktop provides it, falling
        ///   back to opening the parent folder).
        ///
        /// @param utf8Path UTF-8 path to an existing file or folder
        ///   (relative paths are resolved against the process working directory).
        /// @return true when the request was dispatched; false when the path
        ///   does not exist or no file manager could be launched.
        /// @note Asynchronous by design: the launched process is never waited on.
        bool OpenInFileExplorer(const std::string& utf8Path);

    } // namespace Sys

} // namespace Kit
