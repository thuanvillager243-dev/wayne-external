#include <stdafx.hpp>
#include <system/trial.hpp>
#include <system/ed25519_verify.hpp>
#include <diagnostics/log.hpp>
#include <commctrl.h>
#include <winhttp.h>
#include <shellapi.h>
#include <nlohmann/json.hpp>
#include <sstream>
#include <ctime>
#include <optional>
#include <wincred.h>

#pragma comment(lib, "advapi32.lib")

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "comctl32.lib")

namespace trial {
namespace {
constexpr wchar_t key_path[] = L"Software\\WAYNE\\License";
constexpr wchar_t key_name[] = L"Key";
constexpr wchar_t license_id_name[] = L"LicenseId";
constexpr wchar_t credential_access_target[] = L"WAYNE:SupabaseAccess";
constexpr wchar_t credential_refresh_target[] = L"WAYNE:SupabaseRefresh";
constexpr wchar_t credential_email_target[] = L"WAYNE:AccountEmail";

struct http_response { long http_status{}; std::string body; bool network_error{}; };

std::wstring utf16(const std::string& value) {
    if (value.empty()) return {};
    const int size = ::MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size);
    return result;
}

std::string utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), size, nullptr, nullptr);
    return result;
}

std::string trim(std::string value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool read_key(std::string& key) {
    HKEY registry{};
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_READ, &registry) != ERROR_SUCCESS) return false;
    DWORD type{};
    DWORD bytes{};
    LSTATUS result = ::RegGetValueW(registry, nullptr, key_name, RRF_RT_REG_SZ, &type, nullptr, &bytes);
    if (result == ERROR_SUCCESS && bytes) {
        std::wstring buffer(bytes / sizeof(wchar_t), L'\0');
        result = ::RegGetValueW(registry, nullptr, key_name, RRF_RT_REG_SZ, &type, buffer.data(), &bytes);
        if (result == ERROR_SUCCESS) key = trim(utf8(std::wstring(buffer.c_str())));
    }
    ::RegCloseKey(registry);
    return result == ERROR_SUCCESS && !key.empty();
}

bool credential_write(const wchar_t* target, const std::string& value) {
    if (value.empty()) return false;
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<wchar_t*>(target);
    credential.CredentialBlobSize = static_cast<DWORD>(value.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(value.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return ::CredWriteW(&credential, 0) == TRUE;
}

bool credential_read(const wchar_t* target, std::string& value) {
    value.clear();
    PCREDENTIALW credential{};
    if (!::CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return false;
    if (credential->CredentialBlobSize) value.assign(reinterpret_cast<const char*>(credential->CredentialBlob), credential->CredentialBlobSize);
    ::CredFree(credential);
    return !value.empty();
}

bool credential_delete(const wchar_t* target) {
    return ::CredDeleteW(target, CRED_TYPE_GENERIC, 0) == TRUE;
}

http_response http_json(const wchar_t* host, const wchar_t* path, const wchar_t* method,
    const std::string& body, const wchar_t* extra_headers = nullptr) {
    http_response out{};
    const HINTERNET session = ::WinHttpOpen(L"WAYNE-License/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { out.network_error = true; return out; }
    DWORD timeout = 10000;
    ::WinHttpSetTimeouts(session, timeout, timeout, timeout, timeout);
    const HINTERNET connection = ::WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) { ::WinHttpCloseHandle(session); out.network_error = true; return out; }
    const HINTERNET request = ::WinHttpOpenRequest(connection, method, path, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) { ::WinHttpCloseHandle(connection); ::WinHttpCloseHandle(session); out.network_error = true; return out; }
    ::WinHttpSetTimeouts(request, timeout, timeout, timeout, timeout);

    std::wstring headers = L"Accept: application/json\r\nContent-Type: application/json\r\n";
    if (extra_headers) headers += extra_headers;
    if (!::WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1),
        body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
        static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) ||
        !::WinHttpReceiveResponse(request, nullptr)) {
        out.network_error = true;
    } else {
        DWORD status_code = 0;
        DWORD size = sizeof(status_code);
        ::WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &size, WINHTTP_NO_HEADER_INDEX);
        out.http_status = status_code;
        while (true) {
            DWORD available = 0;
            if (!::WinHttpQueryDataAvailable(request, &available) || !available) break;
            std::string chunk(available, '\0');
            DWORD read = 0;
            if (!::WinHttpReadData(request, chunk.data(), static_cast<DWORD>(chunk.size()), &read)) break;
            chunk.resize(read);
            out.body.append(chunk);
        }
    }
    ::WinHttpCloseHandle(request);
    ::WinHttpCloseHandle(connection);
    ::WinHttpCloseHandle(session);
    return out;
}

bool write_registry_string(const wchar_t* name, const std::string& value) {
    HKEY registry{};
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, key_path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &registry, nullptr) != ERROR_SUCCESS)
        return false;
    const auto wide = utf16(trim(value));
    const bool ok = ::RegSetValueExW(registry, name, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(wide.c_str()), static_cast<DWORD>((wide.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    ::RegCloseKey(registry);
    return ok;
}

bool write_key(const std::string& key) { return write_registry_string(key_name, key); }

bool delete_registry_value(const wchar_t* name) {
    HKEY registry{};
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_SET_VALUE, &registry) == ERROR_FILE_NOT_FOUND)
        return true;
    if (!registry) return false;
    const LSTATUS result = ::RegDeleteValueW(registry, name);
    ::RegCloseKey(registry);
    return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND;
}

bool read_license_id(std::string& license_id) {
    HKEY registry{};
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, key_path, 0, KEY_READ, &registry) != ERROR_SUCCESS) return false;
    DWORD type{};
    DWORD bytes{};
    LSTATUS result = ::RegGetValueW(registry, nullptr, license_id_name, RRF_RT_REG_SZ, &type, nullptr, &bytes);
    if (result == ERROR_SUCCESS && bytes) {
        std::wstring buffer(bytes / sizeof(wchar_t), L'\0');
        result = ::RegGetValueW(registry, nullptr, license_id_name, RRF_RT_REG_SZ, &type, buffer.data(), &bytes);
        if (result == ERROR_SUCCESS) license_id = trim(utf8(std::wstring(buffer.c_str())));
    }
    ::RegCloseKey(registry);
    return result == ERROR_SUCCESS && !license_id.empty();
}

const nlohmann::json* find_field(const nlohmann::json& root, std::initializer_list<const char*> names, unsigned depth = 0) {
    if (!root.is_object() || depth > 3) return nullptr;
    for (const char* name : names) {
        if (root.contains(name)) return &root.at(name);
    }
    for (const char* container : {"data", "license", "subscription", "result", "license_data"}) {
        if (root.contains(container) && root.at(container).is_object()) {
            if (const auto found = find_field(root.at(container), names, depth + 1)) return found;
        }
    }
    return nullptr;
}

std::optional<bool> bool_field(const nlohmann::json& root, std::initializer_list<const char*> names) {
    const auto field = find_field(root, names);
    if (!field) return std::nullopt;
    if (field->is_boolean()) return field->get<bool>();
    if (field->is_number()) return field->get<double>() != 0.0;
    if (field->is_string()) {
        const auto value = lower(trim(field->get<std::string>()));
        if (value == "true" || value == "1" || value == "yes" || value == "active" || value == "valid" || value == "ok" || value == "success") return true;
        if (value == "false" || value == "0" || value == "no" || value == "inactive" || value == "invalid") return false;
    }
    return std::nullopt;
}

std::string string_field(const nlohmann::json& root, std::initializer_list<const char*> names) {
    const auto field = find_field(root, names);
    if (!field) return {};
    if (field->is_string()) return trim(field->get<std::string>());
    if (field->is_number_integer()) return std::to_string(field->get<std::int64_t>());
    if (field->is_number_unsigned()) return std::to_string(field->get<std::uint64_t>());
    return {};
}

std::int64_t parse_unix_time(const nlohmann::json& field) {
    if (field.is_number_integer()) return field.get<std::int64_t>();
    if (field.is_number_unsigned()) return static_cast<std::int64_t>(field.get<std::uint64_t>());
    if (field.is_number_float()) return static_cast<std::int64_t>(field.get<double>());
    if (!field.is_string()) return 0;

    const auto text = trim(field.get<std::string>());
    if (text.empty()) return 0;
    std::int64_t seconds{};
    char extra{};
    if (std::sscanf(text.c_str(), "%lld%c", reinterpret_cast<long long*>(&seconds), &extra) == 1)
        return seconds;

    int year{}, month{}, day{}, hour{}, minute{}, second{};
    if (std::sscanf(text.c_str(), "%d-%d-%dT%d:%d:%d", &year, &month, &day, &hour, &minute, &second) == 6) {
        std::tm time{};
        time.tm_year = year - 1900;
        time.tm_mon = month - 1;
        time.tm_mday = day;
        time.tm_hour = hour;
        time.tm_min = minute;
        time.tm_sec = second;
        const std::int64_t result = static_cast<std::int64_t>(_mkgmtime64(&time));
        return result >= 0 ? result : 0;
    }
    return 0;
}

std::int64_t parse_duration(const nlohmann::json& field) {
    if (field.is_number_integer()) return field.get<std::int64_t>();
    if (field.is_number_unsigned()) return static_cast<std::int64_t>(field.get<std::uint64_t>());
    if (field.is_number_float()) return static_cast<std::int64_t>(field.get<double>());
    if (!field.is_string()) return 0;

    const auto text = lower(trim(field.get<std::string>()));
    if (text == "lifetime" || text == "permanent" || text == "never" || text == "-1") return -1;

    std::int64_t amount{};
    char unit{};
    if (std::sscanf(text.c_str(), "%lld%c", reinterpret_cast<long long*>(&amount), &unit) == 1)
        return amount;
    if (std::sscanf(text.c_str(), "%lld%c", reinterpret_cast<long long*>(&amount), &unit) == 2) {
        if (unit == 's') return amount;
        if (unit == 'm') return amount * 60;
        if (unit == 'h') return amount * 3600;
        if (unit == 'd') return amount * 86400;
        if (unit == 'w') return amount * 604800;
    }
    if (text.find("second") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1) return amount;
    }
    if (text.find("minute") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1) return amount * 60;
    }
    if (text.find("hour") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1) return amount * 3600;
    }
    if (text.find("day") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1) return amount * 86400;
    }
    if (text.find("week") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1) return amount * 604800;
    }
    if (text.find("month") != std::string::npos) {
        if (std::sscanf(text.c_str(), "%lld", reinterpret_cast<long long*>(&amount)) == 1)
            return amount * 2592000;
    }
    return 0;
}

std::string normalize_plan(std::string plan) {
    plan = lower(trim(plan));
    if (plan == "permanent" || plan == "forever") return "lifetime";
    if (plan == "hourly" || plan == "hours") return "hour";
    if (plan == "daily" || plan == "days") return "day";
    if (plan == "weekly" || plan == "weeks") return "week";
    if (plan == "monthly" || plan == "months") return "month";
    if (plan == "trial" || plan == "lifetime" || plan == "hour" || plan == "day" || plan == "week" || plan == "month") return plan;
    return {};
}

status post(const char* path, const std::string& key, const std::string& hwid) {
    status out{};
    out.key = key;
    out.hwid = hwid;

    const HINTERNET session = ::WinHttpOpen(L"WAYNE-License/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { out.network_error = true; out.message = "WinHttpOpen failed"; return out; }

    DWORD timeout = 10000;
    ::WinHttpSetTimeouts(session, timeout, timeout, timeout, timeout);
    const HINTERNET connection = ::WinHttpConnect(session, L"serverwayne.vercel.app", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) { ::WinHttpCloseHandle(session); out.network_error = true; out.message = "WinHttpConnect failed"; return out; }
    const HINTERNET request = ::WinHttpOpenRequest(connection, L"POST", utf16(path).c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) { ::WinHttpCloseHandle(connection); ::WinHttpCloseHandle(session); out.network_error = true; out.message = "WinHttpOpenRequest failed"; return out; }

    ::WinHttpSetTimeouts(request, timeout, timeout, timeout, timeout);
    const nlohmann::json payload = {{"key", key}, {"hwid", hwid}};
    const std::string body = payload.dump();
    const wchar_t headers[] = L"Content-Type: application/json\r\nAccept: application/json\r\n";

    if (!::WinHttpSendRequest(request, headers, static_cast<DWORD>(-1),
        const_cast<char*>(body.data()), static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0) ||
        !::WinHttpReceiveResponse(request, nullptr)) {
        out.network_error = true;
        out.message = "Server connection failed (" + std::to_string(::GetLastError()) + ")";
    } else {
        DWORD status_code = 0;
        DWORD size = sizeof(status_code);
        ::WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &size, WINHTTP_NO_HEADER_INDEX);
        out.http_status = status_code;

        std::string response;
        while (true) {
            DWORD available = 0;
            DWORD read = 0;
            if (!::WinHttpQueryDataAvailable(request, &available) || !available) break;
            std::string chunk(std::min<DWORD>(available, 4096), '\0');
            if (!::WinHttpReadData(request, chunk.data(), static_cast<DWORD>(chunk.size()), &read)) break;
            chunk.resize(read);
            response.append(chunk);
        }

        try {
            const auto json = nlohmann::json::parse(response);
            const auto message = string_field(json, {"message", "error", "detail", "reason"});
            if (!message.empty()) out.message = message;

            const auto response_key = string_field(json, {"key", "license_key", "licenseKey"});
            if (!response_key.empty()) out.key = response_key;

            out.plan = normalize_plan(string_field(json, {"plan", "type", "plan_type", "tier"}));
            const auto status_text = lower(string_field(json, {"status", "state", "license_status"}));
            if (out.plan.empty()) out.plan = normalize_plan(status_text);

            const auto revoked = bool_field(json, {"revoked", "is_revoked"});
            const auto expired = bool_field(json, {"expired", "is_expired"});
            const auto ok = bool_field(json, {"ok", "success"});
            const auto active = bool_field(json, {"active", "is_active"});
            const auto valid = bool_field(json, {"valid", "is_valid"});

            if (revoked.value_or(false) || status_text == "revoked" || status_text == "banned" || status_code == 403)
                out.revoked = true;
            if (expired.value_or(false) || status_text == "expired" || status_code == 410)
                out.expired = true;

            bool positive = ok.value_or(false) || active.value_or(false) || valid.value_or(false);
            if (status_text == "active" || status_text == "valid" || status_text == "ok" || status_text == "success" ||
                status_text == "lifetime" || status_text == "trial" || status_text == "hour" || status_text == "day" ||
                status_text == "week" || status_text == "month") positive = true;

            const bool explicit_negative =
                ok.value_or(true) == false || active.value_or(true) == false || valid.value_or(true) == false ||
                status_text == "invalid" || status_text == "inactive" || status_text == "not_found";

            if (!positive && status_code >= 200 && status_code < 300 && !explicit_negative &&
                status_text.empty() && !find_field(json, {"error"}))
                positive = true;

            if (!out.revoked && !out.expired && positive && !explicit_negative && status_code >= 200 && status_code < 300)
                out.active = true;

            if (!out.active && !out.revoked && !out.expired && status_code >= 500)
                out.network_error = true;
            else if (!out.active && !out.revoked && !out.expired && status_code >= 400)
                out.invalid = true;

            if (out.active) {
                out.remaining_seconds = -1;
                const auto remaining_field = find_field(json, {"remaining_seconds", "remainingSeconds", "remain", "remaining"});
                if (remaining_field) out.remaining_seconds = parse_duration(*remaining_field);
                else {
                    const auto expires_field = find_field(json, {"expires_at", "expiresAt", "expiry", "expiration"});
                    if (expires_field) {
                        const auto expires = parse_unix_time(*expires_field);
                        const auto now = static_cast<std::int64_t>(std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch()).count());
                        out.remaining_seconds = expires > 0 ? expires - now : 0;
                    } else {
                        if (out.plan == "lifetime") out.remaining_seconds = -1;
                        else if (out.plan == "trial") out.remaining_seconds = 0;
                        else if (out.plan == "hour") out.remaining_seconds = 3600;
                        else if (out.plan == "day") out.remaining_seconds = 86400;
                        else if (out.plan == "week") out.remaining_seconds = 604800;
                        else if (out.plan == "month") out.remaining_seconds = 2592000;
                    }
                }

                if (out.remaining_seconds <= 0 && out.remaining_seconds != -1) {
                        if (out.plan == "trial") {
                            out.remaining_seconds = 0;
                            out.expired = true;
                            out.active = false;
                            out.message = "Trial expired";
                        } else {
                        out.active = false;
                        out.expired = true;
                    }
                }
            }

            if (out.revoked) out.message = out.message.empty() ? "License revoked" : out.message;
            else if (out.expired) out.message = out.message.empty() ? "License expired" : out.message;
            else if (!out.active && out.message.empty()) out.message = "Invalid or inactive license";
        } catch (...) {
            out.invalid = status_code < 500;
            out.network_error = status_code >= 500 || status_code == 0;
            out.message = status_code >= 500 ? "Server unavailable" : "Invalid server response";
        }
    }

    ::WinHttpCloseHandle(request);
    ::WinHttpCloseHandle(connection);
    ::WinHttpCloseHandle(session);
    return out;
}

struct activation_window_state {
    HWND key_edit{};
    HWND log_edit{};
    HWND email_edit{};
    HWND password_edit{};
    HWND mode_key{};
    HWND mode_account{};
    HWND license_combo{};
    std::vector<account_license> account_licenses;
    bool account_mode{true};
    HFONT font{};
    HFONT log_font{};
    HBRUSH edit_brush{};
    bool* restart_destination{};
};

LRESULT CALLBACK activation_button_subclass(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    if (message == WM_MOUSEMOVE) {
        if (!::GetPropW(window, L"WAYNE_BUTTON_HOVER")) {
            ::SetPropW(window, L"WAYNE_BUTTON_HOVER", reinterpret_cast<HANDLE>(1));
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            ::TrackMouseEvent(&track);
            ::InvalidateRect(window, nullptr, TRUE);
        }
    } else if (message == WM_MOUSELEAVE) {
        ::RemovePropW(window, L"WAYNE_BUTTON_HOVER");
        ::InvalidateRect(window, nullptr, TRUE);
    }
    return ::DefSubclassProc(window, message, wparam, lparam);
}

bool restart_self() {
    wchar_t executable[MAX_PATH]{};
    const DWORD length = ::GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
    if (!length || length >= std::size(executable)) return false;

    std::wstring command = L"\"" + std::wstring(executable) + L"\" --license-restarted " + std::to_wstring(::GetCurrentProcessId());
    STARTUPINFOW startup{.cb = sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!::CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
        return false;
    ::CloseHandle(process.hThread);
    ::CloseHandle(process.hProcess);
    return true;
}

void append_log(HWND log_edit, const std::wstring& text) {
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    const auto timestamp = std::format(L"{:02}:{:02}:{:02}", now.wHour, now.wMinute, now.wSecond);
    const std::wstring line = L"[" + timestamp + L"] " + text;
    ::SendMessageW(log_edit, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(line.c_str()));
    const LRESULT count = ::SendMessageW(log_edit, LB_GETCOUNT, 0, 0);
    if (count > 0) ::SendMessageW(log_edit, LB_SETTOPINDEX, static_cast<WPARAM>(count - 1), 0);
}

void draw_owner_button(LPDRAWITEMSTRUCT item) {
    const bool hover = ::GetPropW(item->hwndItem, L"WAYNE_BUTTON_HOVER") != nullptr;
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const int control = ::GetDlgCtrlID(item->hwndItem);
    auto* state = reinterpret_cast<activation_window_state*>(
        ::GetWindowLongPtrW(::GetParent(item->hwndItem), GWLP_USERDATA));
    const bool selected_mode = state &&
        ((control == 1011 && state->account_mode) || (control == 1010 && !state->account_mode));
    const bool primary = control == 1002 || control == 1006 || control == 1012 ||
        control == 1013 || control == 1016 || selected_mode;
    const COLORREF background = primary
        ? (pressed ? RGB(26, 83, 207) : hover ? RGB(48, 119, 255) : RGB(36, 104, 232))
        : (pressed ? RGB(226, 237, 255) : hover ? RGB(239, 246, 255) : RGB(255, 255, 255));

    HBRUSH brush = ::CreateSolidBrush(background);
    ::FillRect(item->hDC, &item->rcItem, brush);
    ::DeleteObject(brush);

    RECT border = item->rcItem;
    HBRUSH border_brush = ::CreateSolidBrush(primary ? background : RGB(207, 222, 244));
    ::FrameRect(item->hDC, &border, border_brush);
    ::DeleteObject(border_brush);

    ::SetBkMode(item->hDC, TRANSPARENT);
    ::SetTextColor(item->hDC, primary ? RGB(255, 255, 255) : RGB(33, 75, 137));
    wchar_t text[64]{};
    ::GetWindowTextW(item->hwndItem, text, static_cast<int>(std::size(text)));
    ::DrawTextW(item->hDC, text, -1, &item->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK activation_wndproc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCHITTEST) {
        POINT point{LOWORD(lparam), HIWORD(lparam)};
        ::ScreenToClient(window, &point);
        if (point.y >= 0 && point.y < 66) return HTCAPTION;
    }

    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = ::BeginPaint(window, &paint);
        RECT client{};
        ::GetClientRect(window, &client);
        HBRUSH background = ::CreateSolidBrush(RGB(247, 249, 253));
        ::FillRect(dc, &client, background);
        ::DeleteObject(background);

        RECT header{0, 0, client.right, 66};
        HBRUSH header_brush = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(dc, &header, header_brush);
        ::DeleteObject(header_brush);

        ::SetBkMode(dc, TRANSPARENT);
        RECT logo{24, 14, 62, 52};
        HBRUSH logo_brush = ::CreateSolidBrush(RGB(39, 110, 245));
        ::FillRect(dc, &logo, logo_brush);
        ::DeleteObject(logo_brush);

        ::SetTextColor(dc, RGB(255, 255, 255));
        HFONT logo_font = ::CreateFontW(-19, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old_font = ::SelectObject(dc, logo_font);
        ::DrawTextW(dc, L"W", -1, &logo, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        ::SelectObject(dc, old_font);
        ::DeleteObject(logo_font);

        ::SetTextColor(dc, RGB(23, 36, 59));
        HFONT title_font = ::CreateFontW(-21, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        old_font = ::SelectObject(dc, title_font);
        RECT title{74, 10, 280, 38};
        ::DrawTextW(dc, L"WAYNE", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ::SelectObject(dc, old_font);
        ::DeleteObject(title_font);

        HFONT eyebrow_font = ::CreateFontW(-10, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old_eyebrow_font = ::SelectObject(dc, eyebrow_font);
        ::SetTextColor(dc, RGB(111, 126, 151));
        RECT subtitle{75, 34, 300, 54};
        ::DrawTextW(dc, L"LICENSE CENTER", -1, &subtitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT secure_label{340, 20, client.right - 24, 44};
        ::DrawTextW(dc, L"SECURE LICENSE CHECK", -1, &secure_label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        ::SelectObject(dc, old_eyebrow_font);
        ::DeleteObject(eyebrow_font);

        RECT card{24, 78, client.right - 24, 370};
        HBRUSH card_brush = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(dc, &card, card_brush);
        ::DeleteObject(card_brush);
        HBRUSH card_border = ::CreateSolidBrush(RGB(224, 232, 244));
        ::FrameRect(dc, &card, card_border);
        ::DeleteObject(card_border);

        auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
        HFONT form_font = ::CreateFontW(-12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old_form_font = ::SelectObject(dc, form_font);
        ::SetTextColor(dc, RGB(76, 97, 128));
        if (!state || state->account_mode) {
            RECT email_label{38, 132, client.right - 38, 150};
            RECT password_label{38, 193, client.right - 38, 211};
            RECT license_label{38, 256, client.right - 38, 274};
            ::DrawTextW(dc, L"EMAIL", -1, &email_label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ::DrawTextW(dc, L"PASSWORD", -1, &password_label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            ::DrawTextW(dc, L"LICENSE TO ACTIVATE", -1, &license_label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else {
            RECT key_label{38, 132, client.right - 38, 150};
            ::DrawTextW(dc, L"LICENSE KEY", -1, &key_label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        ::SelectObject(dc, old_form_font);
        ::DeleteObject(form_font);

        RECT log_card{24, 382, client.right - 24, 552};
        HBRUSH log_card_brush = ::CreateSolidBrush(RGB(255, 255, 255));
        ::FillRect(dc, &log_card, log_card_brush);
        ::DeleteObject(log_card_brush);
        HBRUSH log_card_border = ::CreateSolidBrush(RGB(224, 232, 244));
        ::FrameRect(dc, &log_card, log_card_border);
        ::DeleteObject(log_card_border);

        RECT log_title{38, 391, client.right - 38, 409};
        ::SetTextColor(dc, RGB(76, 97, 128));
        HFONT log_font = ::CreateFontW(-11, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old_log_font = ::SelectObject(dc, log_font);
        ::DrawTextW(dc, L"ACTIVATION STATUS", -1, &log_title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ::SelectObject(dc, old_log_font);
        ::DeleteObject(log_font);

        RECT footer{32, 616, client.right - 32, 640};
        ::SetTextColor(dc, RGB(119, 133, 155));
        HFONT footer_font = ::CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old_footer_font = ::SelectObject(dc, footer_font);
        ::DrawTextW(dc, L"License status is checked securely with the Wayne server.", -1,
            &footer, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        ::SelectObject(dc, old_footer_font);
        ::DeleteObject(footer_font);

        ::EndPaint(window, &paint);
        return 0;
    }

    if (message == WM_DRAWITEM) {
        draw_owner_button(reinterpret_cast<LPDRAWITEMSTRUCT>(lparam));
        return TRUE;
    }

    if (message == WM_CTLCOLOREDIT) {
        auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
        if (state) {
            HDC dc = reinterpret_cast<HDC>(wparam);
            ::SetBkColor(dc, RGB(247, 249, 253));
            ::SetTextColor(dc, RGB(35, 49, 72));
            if (!state->edit_brush) state->edit_brush = ::CreateSolidBrush(RGB(247, 249, 253));
            return reinterpret_cast<LRESULT>(state->edit_brush);
        }
    }

    if (message == WM_CTLCOLORLISTBOX) {
        auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
        if (state) {
            HDC dc = reinterpret_cast<HDC>(wparam);
            ::SetBkColor(dc, RGB(247, 249, 253));
            ::SetTextColor(dc, RGB(35, 49, 72));
            if (!state->edit_brush) state->edit_brush = ::CreateSolidBrush(RGB(247, 249, 253));
            return reinterpret_cast<LRESULT>(state->edit_brush);
        }
    }

    if (message == WM_CTLCOLORSTATIC) {
        HDC dc = reinterpret_cast<HDC>(wparam);
        ::SetBkMode(dc, TRANSPARENT);
        ::SetTextColor(dc, RGB(35, 49, 72));
        return reinterpret_cast<LRESULT>(::GetStockObject(WHITE_BRUSH));
    }

    if (message == WM_COMMAND) {
        const int control = LOWORD(wparam);
        auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
        if (control == 1010) {
            if (!state) return 0;
            state->account_mode = false;
            ::ShowWindow(state->email_edit, SW_HIDE);
            ::ShowWindow(state->password_edit, SW_HIDE);
            ::ShowWindow(state->license_combo, SW_HIDE);
            ::ShowWindow(state->key_edit, SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1002), SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1003), SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1016), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1012), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1013), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1014), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1015), SW_HIDE);
            ::InvalidateRect(window, nullptr, TRUE);
            return 0;
        }
        if (control == 1011) {
            if (!state) return 0;
            state->account_mode = true;
            ::ShowWindow(state->key_edit, SW_HIDE);
            ::ShowWindow(state->email_edit, SW_SHOW);
            ::ShowWindow(state->password_edit, SW_SHOW);
            ::ShowWindow(state->license_combo, state->account_licenses.empty() ? SW_HIDE : SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1002), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1003), SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1012), SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1013), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1016), state->account_licenses.empty() ? SW_HIDE : SW_SHOW);
            ::ShowWindow(::GetDlgItem(window, 1014), SW_HIDE);
            ::ShowWindow(::GetDlgItem(window, 1015), SW_SHOW);
            ::InvalidateRect(window, nullptr, TRUE);
            return 0;
        }
        if (control == 1002) {
            auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
            wchar_t key[512]{};
            ::GetWindowTextW(state->key_edit, key, static_cast<int>(std::size(key)));
            const std::string key_utf8 = trim(utf8(std::wstring(key)));
            if (key_utf8.empty()) {
                append_log(state->log_edit, L"Enter a license key.");
                return 0;
            }

            append_log(state->log_edit, L"Activating...");
            const auto result = activate(key_utf8);
            if (result.active) {
                append_log(state->log_edit, L"Activation successful. Restarting WAYNE...");
                if (restart_self()) {
                    if (state->restart_destination) *state->restart_destination = true;
                    ::DestroyWindow(window);
                } else {
                    append_log(state->log_edit, L"Activation saved, but EXE restart failed.");
                }
            } else {
                const std::wstring message = utf16(result.message.empty() ? "Activation failed" : result.message);
                append_log(state->log_edit, L"Activation failed: " + message);
            }
            return 0;
        }
        if (control == 1003) {
            ::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/dashboard", nullptr, nullptr, SW_SHOWNORMAL);
            auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
            append_log(state->log_edit, L"Opened server dashboard.");
            return 0;
        }
        if (control == 1006) {
            auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
            append_log(state->log_edit, L"Retrying server license validation...");
            const auto result = check();
            if (result.active) {
                append_log(state->log_edit, L"Activation successful. Restarting WAYNE...");
                if (restart_self()) {
                    if (state->restart_destination) *state->restart_destination = true;
                    ::DestroyWindow(window);
                }
            } else {
                append_log(state->log_edit, L"Retry failed: " + utf16(result.message.empty() ? "Server license unavailable" : result.message));
            }
            return 0;
        }
        if (control == 1012 && state) {
            wchar_t email[256]{};
            wchar_t password[256]{};
            ::GetWindowTextW(state->email_edit, email, static_cast<int>(std::size(email)));
            ::GetWindowTextW(state->password_edit, password, static_cast<int>(std::size(password)));
            if (trim(utf8(std::wstring(email))).empty() || std::wstring(password).empty()) {
                append_log(state->log_edit, L"Enter your email and password.");
                return 0;
            }
            append_log(state->log_edit, L"Signing in...");
            const auto session = account_sign_in(utf8(std::wstring(email)), utf8(std::wstring(password)));
            ::SetWindowTextW(state->password_edit, L"");
            if (session.authenticated) {
                append_log(state->log_edit, utf16("Signed in: " + session.email));
                if (!session.email_verified) {
                    append_log(state->log_edit, L"Email verification is required. Check your inbox.");
                    return 0;
                }
                const auto licenses = account_licenses();
                if (!licenses.authenticated || licenses.network_error) {
                    append_log(state->log_edit, L"Could not load licenses: " +
                        utf16(licenses.message.empty() ? "Server unavailable" : licenses.message));
                    return 0;
                }

                state->account_licenses.clear();
                ::SendMessageW(state->license_combo, CB_RESETCONTENT, 0, 0);
                int trial_index = CB_ERR;
                for (const auto& license : licenses.licenses) {
                    if (license.revoked || license.status == "expired") continue;
                    const std::string description = license.plan + " | " + license.status + " | " + license.key_masked;
                    const LRESULT item = ::SendMessageW(
                        state->license_combo, CB_ADDSTRING, 0,
                        reinterpret_cast<LPARAM>(utf16(description).c_str()));
                    if (item == CB_ERR || item == CB_ERRSPACE) continue;
                    state->account_licenses.push_back(license);
                    ::SendMessageW(state->license_combo, CB_SETITEMDATA, item,
                        static_cast<LPARAM>(state->account_licenses.size() - 1));
                    if (trial_index == CB_ERR && license.plan == "trial") trial_index = static_cast<int>(item);
                }

                if (state->account_licenses.empty()) {
                    append_log(state->log_edit,
                        L"No eligible licenses were returned for this account. Check that the signed-in account matches the dashboard.");
                    ::ShowWindow(state->license_combo, SW_HIDE);
                    ::ShowWindow(::GetDlgItem(window, 1016), SW_HIDE);
                } else {
                    const int selection = trial_index == CB_ERR ? 0 : trial_index;
                    ::SendMessageW(state->license_combo, CB_SETCURSEL, selection, 0);
                    ::ShowWindow(state->license_combo, SW_SHOW);
                    ::ShowWindow(::GetDlgItem(window, 1016), SW_SHOW);
                    append_log(state->log_edit, L"Loaded " +
                        std::to_wstring(state->account_licenses.size()) +
                        L" license(s). Choose one, then select ACTIVATE SELECTED.");
                }
            } else {
                append_log(state->log_edit, L"Sign-in failed: " + utf16(session.message.empty() ? "Check email and password" : session.message));
            }
            return 0;
        }
        if (control == 1016 && state) {
            const LRESULT selected = ::SendMessageW(state->license_combo, CB_GETCURSEL, 0, 0);
            if (selected == CB_ERR) {
                append_log(state->log_edit, L"Select a license first.");
                return 0;
            }
            const LRESULT item_data = ::SendMessageW(state->license_combo, CB_GETITEMDATA, selected, 0);
            if (item_data == CB_ERR || item_data < 0 ||
                static_cast<std::size_t>(item_data) >= state->account_licenses.size()) {
                append_log(state->log_edit, L"Selected license is unavailable.");
                return 0;
            }

            const auto& license = state->account_licenses[static_cast<std::size_t>(item_data)];
            append_log(state->log_edit, L"Activating selected " + utf16(license.plan) + L" license...");
            const auto result = account_activate(license.license_id);
            if (result.active) {
                append_log(state->log_edit, L"Activation successful. Restarting WAYNE...");
                if (restart_self()) {
                    if (state->restart_destination) *state->restart_destination = true;
                    ::DestroyWindow(window);
                } else {
                    append_log(state->log_edit, L"Activation saved, but EXE restart failed.");
                }
            } else {
                append_log(state->log_edit, L"Activation failed: " +
                    utf16(result.message.empty() ? "Unknown error" : result.message));
            }
            return 0;
        }
        if (control == 1013 && state) {
            wchar_t key[512]{};
            ::GetWindowTextW(state->key_edit, key, static_cast<int>(std::size(key)));
            const auto result = account_link_license(utf8(std::wstring(key)));
            append_log(state->log_edit, result.active
                ? L"License linked to account. Activating..."
                : L"License link failed: " + utf16(result.message.empty() ? "Unknown error" : result.message));
            if (result.active && !result.license_id.empty()) {
                const auto activated = account_activate(result.license_id);
                if (activated.active) {
                    append_log(state->log_edit, L"Activation successful. Restarting WAYNE...");
                    if (restart_self()) {
                        if (state->restart_destination) *state->restart_destination = true;
                        ::DestroyWindow(window);
                    }
                } else append_log(state->log_edit, L"Activation failed: " + utf16(activated.message.empty() ? "Unknown error" : activated.message));
            }
            return 0;
        }
        if (control == 1014 && state) {
            account_sign_out();
            append_log(state->log_edit, L"Signed out.");
            return 0;
        }
        if (control == 1015) {
            ::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/register", nullptr, nullptr, SW_SHOWNORMAL);
            auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
            append_log(state->log_edit, L"Opened server account registration.");
            return 0;
        }
    }

    if (message == WM_CLOSE) {
        ::DestroyWindow(window);
            return 0;
        }

        if (message == WM_DESTROY) {
        auto* state = reinterpret_cast<activation_window_state*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
        if (state) {
            if (state->edit_brush) ::DeleteObject(state->edit_brush);
            if (state->log_font) ::DeleteObject(state->log_font);
            if (state->font) ::DeleteObject(state->font);
            delete state;
            ::SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        }
        ::PostQuitMessage(0);
        return 0;
    }

    return ::DefWindowProcW(window, message, wparam, lparam);
}
} // namespace

std::string get_hwid() {
    HW_PROFILE_INFOA profile{};
    if (::GetCurrentHwProfileA(&profile)) return std::string(profile.szHwProfileGuid);
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD size = std::size(computer);
    if (::GetComputerNameW(computer, &size)) return utf8(computer);
    return "UNKNOWN-HWID";
}

std::string saved_key() { std::string key; read_key(key); return key; }
std::string saved_license_id() { std::string license_id; read_license_id(license_id); return license_id; }
bool restart_after_activation() { return restart_self(); }

bool register_activation_uri() {
    wchar_t executable[MAX_PATH]{};
    const DWORD length = ::GetModuleFileNameW(nullptr, executable, std::size(executable));
    if (!length || length >= std::size(executable)) return false;

    const std::wstring command = L"\"" + std::wstring(executable) + L"\" \"%1\"";
    HKEY registry{};
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\wayne", 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, &registry, nullptr) != ERROR_SUCCESS) return false;
    ::RegSetValueExW(registry, nullptr, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(L"URL:Wayne External Activation Protocol"),
        static_cast<DWORD>((std::wcslen(L"URL:Wayne External Activation Protocol") + 1) * sizeof(wchar_t)));
    ::RegSetValueExW(registry, L"URL Protocol", 0, REG_SZ,
        reinterpret_cast<const BYTE*>(L""), sizeof(wchar_t));
    ::RegCloseKey(registry);

    HKEY shell{};
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\wayne\\shell\\open\\command", 0, nullptr, 0,
        KEY_SET_VALUE, nullptr, &shell, nullptr) != ERROR_SUCCESS) return false;
    const bool ok = ::RegSetValueExW(shell, nullptr, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(command.c_str()),
        static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    ::RegCloseKey(shell);
    return ok;
}

std::string url_decode(std::string value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            char hex[3]{value[i + 1], value[i + 2], '\0'};
            char* end{};
            const unsigned long byte = std::strtoul(hex, &end, 16);
            if (end == hex + 2) { out.push_back(static_cast<char>(byte)); i += 2; continue; }
        }
        if (value[i] == '+') out.push_back(' ');
        else out.push_back(value[i]);
    }
    return out;
}

std::string activation_code_from_args(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        const std::string prefix = "--wayne-activate=";
        if (arg.rfind(prefix, 0) == 0) return trim(url_decode(arg.substr(prefix.size())));

        const std::string scheme = "wayne://activate";
        if (arg.rfind(scheme, 0) == 0) {
            const auto query = arg.find('?');
            if (query == std::string::npos) continue;
            const std::string parameters = arg.substr(query + 1);
            for (std::size_t start = 0; start < parameters.size();) {
                const auto end = parameters.find('&', start);
                const auto part = parameters.substr(start, end - start);
                const auto equals = part.find('=');
                if (equals != std::string::npos && part.substr(0, equals) == "code")
                    return trim(url_decode(part.substr(equals + 1)));
                if (end == std::string::npos) break;
                start = end + 1;
            }
        }
    }
    return {};
}

bool verify_ed25519(const std::string& signed_payload, const std::string& signature) {
#ifdef WAYNE_LICENSE_SIGNING_PUBLIC_KEY
    std::string pem = WAYNE_LICENSE_SIGNING_PUBLIC_KEY;
#else
    std::string pem;
#endif
    return trial::verify_ed25519(pem, signed_payload, signature);
}

account_status account_sign_in(const std::string& email, const std::string& password) {
    account_status out{};
#ifdef WAYNE_SUPABASE_URL
    out.configured = true;
#else
    return out;
#endif
    nlohmann::json payload = {{"email", trim(email)}, {"password", password}};
    const std::string body = payload.dump();
    std::wstring anon = utf16(std::string("apikey: ") + WAYNE_SUPABASE_ANON_KEY + "\r\nAuthorization: Bearer " + WAYNE_SUPABASE_ANON_KEY + "\r\n");
    const auto response = http_json(L"uxarlxvjblidspthiodh.supabase.co",
        L"/auth/v1/token?grant_type=password", L"POST", body,
        anon.c_str());
    out.http_status = response.http_status;
    out.network_error = response.network_error;
    if (out.network_error) { out.message = "Server connection failed"; return out; }
    try {
        const auto json = nlohmann::json::parse(response.body);
        if (json.contains("access_token") && json["access_token"].is_string()) {
            out.access_token = json["access_token"].get<std::string>();
            out.refresh_token = json.value("refresh_token", std::string{});
            out.email = json.contains("user") && json["user"].is_object()
                ? json["user"].value("email", trim(email)) : trim(email);
            out.email_verified = json.contains("user") && json["user"].is_object()
                ? json["user"].contains("email_confirmed_at") && !json["user"]["email_confirmed_at"].is_null()
                : false;
            out.authenticated = !out.access_token.empty();
            if (out.authenticated) {
                credential_write(credential_access_target, out.access_token);
                credential_write(credential_refresh_target, out.refresh_token);
                credential_write(credential_email_target, out.email);
            }
        } else {
            out.message = json.value("error_description", json.value("msg", json.value("error", std::string{"Sign-in failed"})));
        }
    } catch (...) { out.message = "Invalid server response"; }
    return out;
}

account_status account_session() {
    account_status out{};
    out.configured = true;
    std::string access;
    std::string refresh;
    if (credential_read(credential_access_target, access)) {
        out.authenticated = true;
        out.access_token = access;
        credential_read(credential_refresh_target, refresh);
        out.refresh_token = refresh;
        credential_read(credential_email_target, out.email);
    }
    return out;
}

account_status account_licenses() {
    account_status out = account_session();
    if (!out.authenticated) { out.message = "Not signed in"; return out; }
    const std::wstring auth = L"Authorization: Bearer " + utf16(out.access_token) + L"\r\n";
    const auto response = http_json(L"serverwayne.vercel.app", L"/api/user/dashboard", L"GET", {}, auth.c_str());
    out.http_status = response.http_status;
    out.network_error = response.network_error;
    if (out.network_error) { out.message = "Server connection failed"; return out; }
    try {
        const auto json = nlohmann::json::parse(response.body);
        if (response.http_status == 401) { out.authenticated = false; out.message = "Session expired"; return out; }
        out.email = json.value("email", out.email);
        if (json.contains("licenses") && json["licenses"].is_array()) {
            for (const auto& item : json["licenses"]) {
                account_license license{};
                license.license_id = item.value("license_id", item.value("id", std::string{}));
                license.key_masked = item.value("key_masked", item.value("key", std::string{}));
                license.plan = item.value("plan", std::string{});
                license.status = item.value("status", std::string{});
                license.expires_at = item.contains("expires_at") && item["expires_at"].is_string()
                    ? item["expires_at"].get<std::string>() : std::string{};
                license.remaining_seconds = item.contains("remaining_seconds") &&
                    item["remaining_seconds"].is_number_integer()
                    ? item["remaining_seconds"].get<std::int64_t>() : -1;
                license.revoked = item.value("revoked", false);
                license.active = !license.revoked && license.status != "expired";
                license.max_hwid_count = item.value("max_hwid_count", std::int64_t{-1});
                license.hwid_count = item.value("hwid_count", std::int64_t{0});
                out.licenses.push_back(std::move(license));
            }
        }
    } catch (...) { out.message = "Invalid server response"; }
    return out;
}

status account_post(const char* path, const nlohmann::json& payload, bool require_session = true) {
    status out{};
    out.hwid = get_hwid();
    std::wstring auth;
    if (require_session) {
        const account_status session = account_session();
        if (!session.authenticated) { out.invalid = true; out.message = "Not signed in"; return out; }
        auth = L"Authorization: Bearer " + utf16(session.access_token) + L"\r\n";
    }
    const std::wstring wide_path = utf16(path);
    const auto response = http_json(L"serverwayne.vercel.app", wide_path.c_str(), L"POST",
        payload.dump(), auth.empty() ? nullptr : auth.c_str());
    out.http_status = response.http_status;
    if (response.network_error) { out.network_error = true; out.message = "Server connection failed"; return out; }
    try {
        const auto json = nlohmann::json::parse(response.body);
        if (!json.is_object()) throw std::runtime_error("response");
        out.message = json.value("error", json.value("message", std::string{}));
        out.key = json.value("key", std::string{});
        out.license_id = json.value("license_id", std::string{});
        out.plan = normalize_plan(json.value("plan", std::string{}));
        out.remaining_seconds = json.value("remaining_seconds", std::int64_t{-1});
        out.revoked = json.value("revoked", false);
        out.expired = json.value("expired", false);
        out.active = json.value("valid", false);
        if (out.active && json.contains("signed_payload") && json.contains("signature") &&
            json["signed_payload"].is_string() && json["signature"].is_string()) {
            if (!verify_ed25519(json["signed_payload"].get<std::string>(), json["signature"].get<std::string>())) {
                out.active = false;
                out.invalid = true;
                out.message = "Invalid license signature";
            }
        } else if (out.active) {
            out.active = false;
            out.invalid = true;
            out.message = "Missing license signature";
        }
        if (!out.active && !out.invalid && !out.revoked && !out.expired) {
            if (response.http_status >= 500) out.network_error = true;
            else out.invalid = true;
        }
    } catch (...) {
        out.invalid = response.http_status < 500;
        out.network_error = response.http_status >= 500 || response.http_status == 0;
        out.message = out.network_error ? "Server unavailable" : "Invalid server response";
    }
    return out;
}

status account_link_license(const std::string& license_key) {
    status out{};
    const auto session = account_session();
    if (!session.authenticated) { out.invalid = true; out.message = "Not signed in"; return out; }
    const nlohmann::json payload = {{"key", trim(license_key)}};
    const std::wstring auth = L"Authorization: Bearer " + utf16(session.access_token) + L"\r\n";
    const auto response = http_json(L"serverwayne.vercel.app", L"/api/user/licenses/link", L"POST", payload.dump(), auth.c_str());
    out.http_status = response.http_status;
    if (response.network_error) { out.network_error = true; out.message = "Server connection failed"; return out; }
    try {
        const auto json = nlohmann::json::parse(response.body);
        if (json.contains("license") && json["license"].is_object()) {
            const auto& license = json["license"];
            out.license_id = license.value("license_id", std::string{});
            out.key = license.value("key_masked", license.value("key", std::string{}));
            out.plan = normalize_plan(license.value("plan", std::string{}));
            out.active = response.http_status >= 200 && response.http_status < 300;
        } else out.message = json.value("error", "License link failed");
    } catch (...) { out.invalid = true; out.message = "Invalid server response"; }
    if (!out.active && out.message.empty()) out.invalid = true;
    return out;
}

status account_activate(const std::string& license_id) {
    status result = account_post(
        "/api/user/licenses/activate",
        {{"license_id", trim(license_id)}, {"hwid", get_hwid()}});
    if (result.active && !result.license_id.empty() &&
        (!write_registry_string(license_id_name, result.license_id) ||
            !delete_registry_value(key_name))) {
        result.active = false;
        result.invalid = true;
        result.message = "Failed to save account license in HKCU";
    }
    return result;
}

status desktop_exchange(const std::string& code) {
    status out{};
    out.hwid = get_hwid();
    const nlohmann::json payload = {{"code", trim(code)}, {"hwid", out.hwid}};
    const auto response = http_json(L"serverwayne.vercel.app",
        L"/api/user/licenses/desktop-exchange", L"POST", payload.dump(), nullptr);
    out.http_status = response.http_status;
    if (response.network_error) {
        out.network_error = true;
        out.message = "Server connection failed";
        return out;
    }

    try {
        const auto json = nlohmann::json::parse(response.body);
        out.message = json.value("error", json.value("message", std::string{}));
        out.license_id = json.value("license_id", std::string{});
        out.plan = normalize_plan(json.value("plan", std::string{}));
        out.remaining_seconds = json.value("remaining_seconds", std::int64_t{-1});
        out.revoked = json.value("revoked", false);
        out.expired = json.value("expired", false);
        out.active = json.value("valid", false);

        if (out.active && json.contains("signed_payload") && json.contains("signature") &&
            json["signed_payload"].is_string() && json["signature"].is_string()) {
            if (!verify_ed25519(json["signed_payload"].get<std::string>(),
                json["signature"].get<std::string>())) {
                out.active = false;
                out.invalid = true;
                out.message = "Invalid license signature";
            }
        } else if (out.active) {
            out.active = false;
            out.invalid = true;
            out.message = "Missing license signature";
        }

        if (out.active) {
            if (out.license_id.empty()) {
                out.active = false;
                out.invalid = true;
                out.message = "Signed activation response has no license_id";
            } else if (!write_registry_string(license_id_name, out.license_id) ||
                !delete_registry_value(key_name)) {
                out.active = false;
                out.invalid = true;
                out.message = "Failed to save account license in HKCU";
            }
        }

        if (!out.active && !out.invalid && !out.revoked && !out.expired) {
            if (response.http_status >= 500) out.network_error = true;
            else out.invalid = true;
        }
    } catch (...) {
        out.invalid = response.http_status < 500;
        out.network_error = response.http_status >= 500 || response.http_status == 0;
        out.message = out.network_error ? "Server unavailable" : "Invalid server response";
    }
    return out;
}

status account_validate(const std::string& license_id) {
    return account_post("/api/user/licenses/validate", {{"license_id", trim(license_id)}, {"hwid", get_hwid()}});
}

status desktop_validate(const std::string& license_id) {
    return account_post(
        "/api/user/licenses/desktop-validate",
        {{"license_id", trim(license_id)}, {"hwid", get_hwid()}},
        false);
}

bool account_sign_out() {
    const bool access = credential_delete(credential_access_target);
    const bool refresh = credential_delete(credential_refresh_target);
    const bool email = credential_delete(credential_email_target);
    return access || refresh || email;
}

status activate(const std::string& key) {
    const auto key_trimmed = trim(key);
    const auto result = post("/api/activate", key_trimmed, get_hwid());
    diagnostics::process_log().info("license activate HTTP status={} result={}", result.http_status, result.message);
    if (result.active && write_key(key_trimmed) && delete_registry_value(license_id_name)) return result;
    if (result.active) {
        status failed = result;
        failed.active = false;
        failed.invalid = true;
        failed.message = "Failed to save key license in HKCU";
        return failed;
    }
    return result;
}

status check() {
    const std::string license_id = saved_license_id();
    if (!license_id.empty()) return desktop_validate(license_id);

    const std::string key = saved_key();
    status result{};
    result.hwid = get_hwid();
    result.key = key;
    if (key.empty()) {
        result.invalid = true;
        result.message = "Sign in on the WAYNE server to obtain a license.";
        return result;
    }
    result = post("/api/validate", key, result.hwid);
    diagnostics::process_log().info("license validate HTTP status={} result={}", result.http_status, result.message);
    return result;
}

std::string format_remaining(std::int64_t seconds) {
    if (seconds == -1) return "Lifetime";
    if (seconds == 0) return "Trial";
    if (seconds < 0) return "Expired";
    const auto days = seconds / 86400;
    const auto hours = (seconds % 86400) / 3600;
    const auto minutes = (seconds % 3600) / 60;
    const auto secs = seconds % 60;
    std::ostringstream stream;
    if (days) stream << days << "d ";
    if (hours) stream << hours << "h ";
    if (minutes) stream << minutes << "m ";
    stream << secs << "s";
    return stream.str();
}

bool show_activation_window(const status& initial_status) {
    ::InitCommonControls();

    const wchar_t class_name[] = L"WAYNEActivationWindow";
    WNDCLASSEXW descriptor{.cbSize = sizeof(descriptor)};
    descriptor.style = CS_DBLCLKS;
    descriptor.lpfnWndProc = activation_wndproc;
    descriptor.hInstance = ::GetModuleHandleW(nullptr);
    descriptor.hCursor = ::LoadCursorW(nullptr, MAKEINTRESOURCEW(IDC_ARROW));
    descriptor.hIcon = ::LoadIconW(descriptor.hInstance, MAKEINTRESOURCEW(101));
    descriptor.hIconSm = descriptor.hIcon;
    descriptor.hbrBackground = reinterpret_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH));
    descriptor.lpszClassName = class_name;
    ::RegisterClassExW(&descriptor);

    const int screen_width = ::GetSystemMetrics(SM_CXSCREEN);
    const int screen_height = ::GetSystemMetrics(SM_CYSCREEN);
    constexpr int width = 560;
    constexpr int height = 650;
    HWND window = ::CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        class_name, L"WAYNE License", WS_POPUP,
        (screen_width - width) / 2, (screen_height - height) / 2,
        width, height, nullptr, nullptr, descriptor.hInstance, nullptr);
    if (!window) return false;

    auto* state = new activation_window_state{};
    state->font = ::CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    state->log_font = ::CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    ::SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));

    std::wstring reason = L"WAYNE license unavailable.";
    if (initial_status.revoked) reason = L"License revoked.";
    else if (initial_status.expired) reason = L"License expired.";
    else if (initial_status.plan == "trial" && initial_status.remaining_seconds <= 0) reason = L"Trial expired.";
    else if (initial_status.network_error) reason = L"Network error. Unable to validate the license.";
    else if (!initial_status.message.empty()) reason = utf16(initial_status.message);
    else if (initial_status.invalid) reason = L"Invalid license.";

    auto create_button = [&](const wchar_t* text, int id, int x, int y, int button_width,
                             int button_height, bool visible) {
        const DWORD style = WS_CHILD | WS_TABSTOP | BS_OWNERDRAW | (visible ? WS_VISIBLE : 0);
        HWND control = ::CreateWindowExW(0, L"BUTTON", text, style,
            x, y, button_width, button_height, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), descriptor.hInstance, nullptr);
        ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);
        ::SetWindowSubclass(control, activation_button_subclass, static_cast<UINT_PTR>(id), 0);
        return control;
    };

    state->mode_account = create_button(L"ACCOUNT LOGIN", 1011, 32, 84, 235, 40, true);
    state->mode_key = create_button(L"LICENSE KEY", 1010, 293, 84, 235, 40, true);
    state->email_edit = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        38, 152, width - 76, 35, window, reinterpret_cast<HMENU>(1017), descriptor.hInstance, nullptr);
    state->password_edit = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_PASSWORD,
        38, 213, width - 76, 35, window, reinterpret_cast<HMENU>(1018), descriptor.hInstance, nullptr);
    state->key_edit = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL,
        38, 154, width - 76, 35, window, reinterpret_cast<HMENU>(1001), descriptor.hInstance, nullptr);
    state->license_combo = ::CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
        WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL,
        38, 278, width - 76, 150, window, reinterpret_cast<HMENU>(1019), descriptor.hInstance, nullptr);
    ::SendMessageW(state->email_edit, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);
    ::SendMessageW(state->password_edit, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);
    ::SendMessageW(state->key_edit, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);
    ::SendMessageW(state->license_combo, WM_SETFONT, reinterpret_cast<WPARAM>(state->font), TRUE);

    create_button(L"SIGN IN", 1012, 32, 323, 150, 42, true);
    create_button(L"ACTIVATE SELECTED", 1016, 190, 323, 180, 42, false);
    create_button(L"CREATE ACCOUNT", 1015, 384, 323, 144, 42, true);
    create_button(L"ACTIVATE KEY", 1002, 32, 323, 235, 42, false);
    create_button(L"RETRY CHECK", 1006, 32, 564, 235, 42, true);
    create_button(L"OPEN DASHBOARD", 1003, 293, 564, 235, 42, true);

    state->log_edit = ::CreateWindowExW(0, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | LBS_NOSEL | LBS_NOINTEGRALHEIGHT | WS_VSCROLL,
        38, 412, width - 76, 132, window, reinterpret_cast<HMENU>(1005), descriptor.hInstance, nullptr);
    ::SendMessageW(state->log_edit, WM_SETFONT, reinterpret_cast<WPARAM>(state->log_font), TRUE);
    ::SendMessageW(state->log_edit, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(reason.c_str()));

    ::ShowWindow(window, SW_SHOW);
    ::UpdateWindow(window);
    ::SetForegroundWindow(window);
    ::SetFocus(state->email_edit);

    MSG message{};
    while (::GetMessageW(&message, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&message);
        ::DispatchMessageW(&message);
    }

    return false;
}
} // namespace trial
