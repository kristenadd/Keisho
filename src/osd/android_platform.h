// ██╗  ██╗███████╗██╗███████╗██╗  ██╗ ██████╗
// ██║ ██╔╝██╔════╝██║██╔════╝██║  ██║██╔═══██╗
// █████╔╝ █████╗  ██║███████╗███████║██║   ██║
// ██╔═██╗ ██╔══╝  ██║╚════██║██╔══██║██║   ██║
// ██║  ██╗███████╗██║███████║██║  ██║╚██████╔╝
// ╚═╝  ╚═╝╚══════╝╚═╝╚══════╝╚═╝  ╚═╝ ╚═════╝
//            継 承  ( k e i s h ō )
//
#pragma once

#include <string>

namespace sm2::osd {

/// Extract bundled APK assets into internal storage and return its path.
[[nodiscard]] std::string android_prepare_assets();

[[nodiscard]] std::string android_assets_dir();

/// App-specific external files directory, falling back to internal storage.
[[nodiscard]] std::string android_external_root_dir();

[[nodiscard]] std::string android_shared_storage_dir();

[[nodiscard]] bool android_has_storage_access();

void android_request_storage_access();

#ifdef SM2_ARCADE1UP
/// The cabinet's wheel motor (KeishoActivity.wheelShake): 0..1. Call every
/// frame while it is on: it stops by itself half a second after the last call.
void android_wheel_shake(float strength);
#endif

}  // namespace sm2::osd
