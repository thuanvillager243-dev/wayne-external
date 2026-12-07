#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace trial {

enum class result { inactive, active, expired, revoked, invalid, network_error };

struct status {
	bool active{};
	bool expired{};
	bool revoked{};
	bool invalid{};
	bool network_error{};
	std::int64_t remaining_seconds{};
	std::string hwid{};
	std::string key{};
	std::string license_id{};
	std::string plan{};
	std::string message{};
	long http_status{};
};

struct account_license {
	std::string license_id{};
	std::string key_masked{};
	std::string plan{};
	std::string status{};
	std::string expires_at{};
	std::int64_t remaining_seconds{};
	bool revoked{};
	bool active{};
	std::int64_t max_hwid_count{-1};
	std::int64_t hwid_count{};
};

struct account_status {
	bool configured{};
	bool authenticated{};
	bool email_verified{};
	bool network_error{};
	std::string email{};
	std::string access_token{};
	std::string refresh_token{};
	std::string message{};
	long http_status{};
	std::vector<account_license> licenses{};
};

status check();
status activate(const std::string& key);
account_status account_sign_in(const std::string& email, const std::string& password);
account_status account_session();
account_status account_licenses();
status account_link_license(const std::string& license_key);
status account_activate(const std::string& license_id);
status account_validate(const std::string& license_id);
status desktop_exchange(const std::string& code);
status desktop_validate(const std::string& license_id);
bool account_sign_out();
bool restart_after_activation();
std::string saved_key();
std::string saved_license_id();
bool register_activation_uri();
std::string activation_code_from_args(int argc, char** argv);
std::string format_remaining(std::int64_t seconds);
std::string get_hwid();
bool show_activation_window(const status& initial_status);

} // namespace trial
