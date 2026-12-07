#include <system/ed25519_verify.hpp>
#include <ed25519.h>
#include <windows.h>
#include <wincrypt.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

namespace trial {
namespace {

bool base64_decode(std::string_view input, std::vector<unsigned char>& output) {
    std::string encoded(input);
    if (encoded.empty()) return false;
    DWORD size = 0;
    if (!::CryptStringToBinaryA(encoded.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr))
        return false;
    output.resize(size);
    return ::CryptStringToBinaryA(encoded.c_str(), 0, CRYPT_STRING_BASE64,
        output.data(), &size, nullptr, nullptr) == TRUE;
}

bool valid_base64(std::string_view input) {
    return !input.empty() && std::all_of(input.begin(), input.end(), [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') || ch == '+' || ch == '/' || ch == '=';
    });
}

} // namespace

bool verify_ed25519(
    std::string_view public_key_pem,
    std::string_view signed_payload,
    std::string_view signature_base64) {
    constexpr std::string_view begin_marker = "-----BEGIN PUBLIC KEY-----";
    constexpr std::string_view end_marker = "-----END PUBLIC KEY-----";
    constexpr std::array<unsigned char, 12> spki_header{
        0x30, 0x2a, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x03, 0x21, 0x00,
    };

    std::string_view encoded_key = public_key_pem;
    const auto begin = public_key_pem.find(begin_marker);
    if (begin != std::string_view::npos) {
        const auto content_begin = begin + begin_marker.size();
        const auto end = public_key_pem.find(end_marker, content_begin);
        if (end == std::string_view::npos) return false;
        encoded_key = public_key_pem.substr(content_begin, end - content_begin);
    }

    std::string public_key_base64;
    for (const unsigned char ch : encoded_key) {
        if (!std::isspace(ch)) public_key_base64.push_back(static_cast<char>(ch));
    }

    std::vector<unsigned char> public_der;
    std::vector<unsigned char> signature;
    if (!valid_base64(public_key_base64) || !valid_base64(signature_base64) ||
        !base64_decode(public_key_base64, public_der) ||
        !base64_decode(signature_base64, signature) ||
        public_der.size() != spki_header.size() + 32 ||
        signature.size() != 64 ||
        !std::equal(spki_header.begin(), spki_header.end(), public_der.begin())) {
        return false;
    }

    return ed25519_verify(
        signature.data(),
        reinterpret_cast<const unsigned char*>(signed_payload.data()),
        signed_payload.size(),
        public_der.data() + spki_header.size()) == 1;
}

} // namespace trial
