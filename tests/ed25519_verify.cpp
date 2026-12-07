#include <system/ed25519_verify.hpp>

int main() {
    constexpr char public_key[] =
        "-----BEGIN PUBLIC KEY-----\n"
        "MCowBQYDK2VwAyEA11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=\n"
        "-----END PUBLIC KEY-----\n";
    constexpr char public_key_base64[] =
        "MCowBQYDK2VwAyEA11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=";
    constexpr char signature[] =
        "5VZDAMNgrHKQhuLMgG6CioSHfx645dl02HPgZSJJAVVfuIIVkKM7rMYeOXAc+bRr"
        "0lv18FlbviRlUUFDjnoQCw==";

    if (!trial::verify_ed25519(public_key, "", signature)) return 1;
    if (trial::verify_ed25519(public_key, "altered", signature)) return 2;
    if (trial::verify_ed25519("not a PEM key", "", signature)) return 3;
    if (!trial::verify_ed25519(public_key_base64, "", signature)) return 4;
    return 0;
}
