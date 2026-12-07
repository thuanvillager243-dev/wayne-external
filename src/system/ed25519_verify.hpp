#pragma once

#include <string_view>

namespace trial {

bool verify_ed25519(
    std::string_view public_key_pem,
    std::string_view signed_payload,
    std::string_view signature_base64);

} // namespace trial
