#include <stdafx.hpp>
#include <cstdlib>
#include <app/context.hpp>
#include <core/memory/compatibility.hpp>
#include <app/startup_stage.hpp>
#include <app/workers.hpp>
#include <simulation/seed_diagnostics.hpp>
#include <simulation/shot_trace.hpp>
#include <simulation/trace_session.hpp>
#include <render/overlay/ui.hpp>
#include <scripting/runtime.hpp>
#include <system/trial.hpp>
#include <shellapi.h>

namespace features::misc { int auto_accept_report( const char* path ); }

#include <timeapi.h>
#pragma comment( lib, "winmm.lib" )

namespace
{
	struct timer_period_guard
	{
		timer_period_guard( ) { timeBeginPeriod( 1 ); }
		~timer_period_guard( ) { timeEndPeriod( 1 ); }
	};

	struct single_instance_guard
	{
		single_instance_guard( )
		{
			handle = CreateMutexW( nullptr, FALSE, L"Local\\WAYNE.overlay.single-instance" );
			acquired = handle != nullptr && GetLastError( ) != ERROR_ALREADY_EXISTS;
		}

		~single_instance_guard( )
		{
			if ( handle != nullptr )
			{
				CloseHandle( handle );
			}
		}

		HANDLE handle{};
		bool acquired{};
	};

}

int main(int argc, char** argv)
{
    trial::register_activation_uri();
    const std::string activation_code = trial::activation_code_from_args(argc, argv);
    if (!activation_code.empty())
    {
        const auto exchanged = trial::desktop_exchange(activation_code);
        if (!exchanged.active)
        {
            ::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/", nullptr, nullptr, SW_SHOWNORMAL);
            trial::show_activation_window(exchanged);
            return 0;
        }
        const auto validated = trial::desktop_validate(exchanged.license_id);
        if (!validated.active)
        {
            ::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/dashboard", nullptr, nullptr, SW_SHOWNORMAL);
            trial::show_activation_window(validated);
            return 0;
        }
        if (!trial::restart_after_activation())
        {
            auto restart_error = validated;
            restart_error.active = false;
            restart_error.invalid = true;
            restart_error.message = "License activated, but Wayne could not restart.";
            trial::show_activation_window(restart_error);
        }
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--license-restarted")
    {
        char* end{};
        const unsigned long parent_id = std::strtoul(argv[2], &end, 10);
        if (end != argv[2] && *end == '\0')
        {
            if (const HANDLE parent = ::OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(parent_id)))
            {
                ::WaitForSingleObject(parent, INFINITE);
                ::CloseHandle(parent);
            }
        }
    }
#if defined(WAYNE_SHOT_TRACE_ENABLED) && WAYNE_SHOT_TRACE_ENABLED
    if (argc == 3 && std::string_view(argv[1]) == "--seed-snapshot-report")
        return simulation::seed_diagnostics::report(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "--compatibility-report")
        return game::compatibility::report(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "--auto-accept-report")
        return features::misc::auto_accept_report(argv[2]);
#endif
	::SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 );

	// Server-only licensing: never auto-create or validate a trial client-side.
	// If no key exists locally, open the server window immediately.
	if (trial::saved_key().empty() && trial::saved_license_id().empty())
	{
		trial::status server_license{};
		server_license.invalid = true;
		server_license.message = "Sign in on the WAYNE server to obtain a license.";
		::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/", nullptr, nullptr, SW_SHOWNORMAL);
		trial::show_activation_window(server_license);
		return 0;
	}

	// Handle existing-key failures before elevation.
	const auto pre_elevation_license = trial::check();
	if (!pre_elevation_license.active || pre_elevation_license.expired ||
		pre_elevation_license.revoked || pre_elevation_license.invalid ||
		pre_elevation_license.network_error)
	{
		::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/", nullptr, nullptr, SW_SHOWNORMAL);
		trial::show_activation_window(pre_elevation_license);
		return 0;
	}

#if (defined(WAYNE_WINDOWED_PROFILE) && WAYNE_WINDOWED_PROFILE) || (defined(WAYNE_WINDOWED_SESSION) && WAYNE_WINDOWED_SESSION)
	constexpr DWORD ui_access_result = ERROR_SUCCESS;
#elif defined(WAYNE_INSTALLED_UIACCESS) && WAYNE_INSTALLED_UIACCESS
	if (!ui_access::enabled())
	{
		::MessageBoxW(nullptr,
		              L"WAYNE requires the UIAccess token declared in its manifest. "
		              L"Install a trusted, signed build in Program Files.",
		              L"WAYNE installation", MB_OK | MB_ICONERROR);
		return 1;
	}
	constexpr DWORD ui_access_result = ERROR_SUCCESS;
#else
	// Elevation is a bootstrap stage; no game, window or D3D state exists yet.
	if (app::select_startup_stage(ui_access::elevated(), ui_access::enabled()) ==
	    app::startup_stage::request_elevation)
		return ui_access::elevate() == ERROR_SUCCESS ? 0 : 1;
	const DWORD ui_access_result = ui_access::prepare( );
#endif
	const single_instance_guard instance{};
	if ( !instance.acquired )
	{
		return 0;
	}

	{
		if ( !app::context().diagnostics.open( " :> " ) )
		{
			return 1;
		}

		if ( ui_access_result != ERROR_SUCCESS )
		{
			const auto message = std::format(
                L"UIAccess initialization failed (Win32 {}). WAYNE requires UIAccess for presentation.",
                ui_access_result );
            ::MessageBoxW(nullptr, message.c_str(), L"WAYNE startup", MB_OK | MB_ICONERROR);
            return 1;
		}
	}

	const auto license = trial::check();
	if (!license.active || license.expired || license.revoked || license.invalid || license.network_error)
	{
		app::context().diagnostics.warning(
			"license invalid; CS2 attach, input, workers and overlay disabled (HTTP {}, {})",
			license.http_status, license.message);
		::ShellExecuteW(nullptr, L"open", L"https://serverwayne.vercel.app/", nullptr, nullptr, SW_SHOWNORMAL);
		trial::show_activation_window(license);
		return 0;
	}
	app::context().diagnostics.success("license active (HTTP {}, {})", license.http_status, license.plan);

	const timer_period_guard timer_period{};

	{

		if ( !app::context().process.attach( L"cs2.exe" ) )
		{
			return 1;
		}

		if ( !app::context().input.connect( ) )
		{
			return 1;
		}
	}

	{
		if ( !app::context().modules.discover( app::context().process ) )
		{
			return 1;
		}

		if ( !app::context().addresses.initialize( ) )
		{
			return 1;
		}

		if ( !game::fields( ).initialize( ) )
		{
			return 1;
		}
	}

	{
		// Start from the curated legit profile, then overlay the user's last live
		// cache.  Clean installs and missing/new keys therefore inherit legit.cfg.
		config::apply_default_config( );
		if ( !config::storage.read_cache( ) )
		{
			config::storage.write_cache( );
		}
		if ( !scripting::runtime().initialize( ) )
		{
			app::context().diagnostics.warning(
				"Lua runtime storage could not be initialized; scripting is disabled." );
			config::general_settings.lua_enabled = false;
		}

		config::publish_runtime_snapshot();
        simulation::trace_session::initialize();

		const auto game_process = static_cast<HANDLE>(
			app::context().process.native_handle( ) );
		std::thread( [game_process]
		{
			if ( ::WaitForSingleObject( game_process, INFINITE ) != WAIT_OBJECT_0 )
				return;

			::ClipCursor( nullptr );
			app::context().input.set_key_gate( 0, false );
			app::context().input.set_movement_gate( {}, false );
			app::context().input.key( VK_ESCAPE, false );
			const std::array movement_releases{
				platform::windows::input_gateway::key_transition{ VK_CONTROL, false },
				platform::windows::input_gateway::key_transition{ VK_F24, false },
			};
			app::context().input.keys( movement_releases );
			app::context().input.pointer(
				0, 0,
				platform::windows::pointer_action::primary_up
					| platform::windows::pointer_action::secondary_up );

			app::context().overlay.request_shutdown( );
		} ).detach( );

		std::thread( app::workers::game ).detach( );
		std::thread( app::workers::movement ).detach( );
		std::thread( app::workers::combat ).detach( );
		std::thread( app::workers::nade_helper ).detach( );
		std::thread( app::workers::seed_trigger ).detach( );
#if defined( WAYNE_ENABLE_CONSOLE ) && WAYNE_ENABLE_CONSOLE
		std::thread( app::workers::watchdog ).detach( );
#endif

#if defined(WAYNE_WINDOWED_PROFILE) && WAYNE_WINDOWED_PROFILE
		std::thread([] {
			::Sleep(90'000);
			app::context().overlay.request_shutdown();
		}).detach();
#endif

		if ( !app::context().overlay.launch( ) )
		{
			scripting::runtime().shutdown( );
            simulation::trace_session::shutdown();
            simulation::shot_trace::shutdown();
			::ExitProcess(EXIT_FAILURE);
		}
	}
	scripting::runtime().shutdown( );

    simulation::trace_session::shutdown();
    simulation::shot_trace::shutdown();
	::ExitProcess( EXIT_SUCCESS );
}
