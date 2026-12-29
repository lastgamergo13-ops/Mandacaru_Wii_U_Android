#include "config/CemuConfig.h"
#include "util/helpers/helpers.h"
#include "config/ActiveSettings.h"
#include "Cafe/Account/Account.h"

void CemuConfig::SetMLCPath(fs::path path, bool save)
{
	mlc_path.SetValue(_pathToUtf8(path));
	if(save)
		GetConfigHandle().Save();
	Account::RefreshAccounts();
}

XMLConfigParser CemuConfig::Load(XMLConfigParser& parser)
{
	auto new_parser = parser.get("content");
	if (new_parser.valid())
		parser = new_parser;

	// general settings
	log_flag = parser.get("logflag", log_flag.GetInitValue());
	cemuLog_setActiveLoggingFlags(GetConfig().log_flag.GetValue());
	advanced_ppc_logging = parser.get("advanced_ppc_logging", advanced_ppc_logging.GetInitValue());
	advanced_iml_optimizations = parser.get("advanced_iml_optimizations", advanced_iml_optimizations.GetInitValue());
	memory_usage_brake = parser.get("memory_usage_brake", memory_usage_brake.GetInitValue());
	memory_ceiling_mb = parser.get("memory_ceiling_mb", memory_ceiling_mb.GetInitValue());
	mandacaru_soft_assert = parser.get("mandacaru_soft_assert", mandacaru_soft_assert.GetInitValue());
	mandacaru_buffer_cache_guard = parser.get("mandacaru_buffer_cache_guard", mandacaru_buffer_cache_guard.GetInitValue());
	mandacaru_null_page_absorber = parser.get("mandacaru_null_page_absorber", mandacaru_null_page_absorber.GetInitValue());
	mandacaru_invalid_access_absorber = parser.get("mandacaru_invalid_access_absorber", mandacaru_invalid_access_absorber.GetInitValue());
	mandacaru_precompile_all = parser.get("mandacaru_precompile_all", mandacaru_precompile_all.GetInitValue());
	mandacaru_debug_view = parser.get("mandacaru_debug_view", mandacaru_debug_view.GetInitValue());
	mandacaru_turnip_full_ext = parser.get("mandacaru_turnip_full_ext", mandacaru_turnip_full_ext.GetInitValue());
	mandacaru_pipeline_nonblocking = parser.get("mandacaru_pipeline_nonblocking", mandacaru_pipeline_nonblocking.GetInitValue());
	mandacaru_pipeline_slow_last = parser.get("mandacaru_pipeline_slow_last", mandacaru_pipeline_slow_last.GetInitValue());
	mandacaru_compile_low_priority = parser.get("mandacaru_compile_low_priority", mandacaru_compile_low_priority.GetInitValue());
	mandacaru_jit_memory_brake = parser.get("mandacaru_jit_memory_brake", mandacaru_jit_memory_brake.GetInitValue());
	mandacaru_jit_brake_mb = parser.get("mandacaru_jit_brake_mb", mandacaru_jit_brake_mb.GetInitValue());
	mandacaru_smart_quarantine = parser.get("mandacaru_smart_quarantine", mandacaru_smart_quarantine.GetInitValue());
	mandacaru_extra_diagnostics = parser.get("mandacaru_extra_diagnostics", mandacaru_extra_diagnostics.GetInitValue());
	mandacaru_fix_mutex_inherit = parser.get("mandacaru_fix_mutex_inherit", mandacaru_fix_mutex_inherit.GetInitValue());
	mandacaru_fix_cp_recheck_wait = parser.get("mandacaru_fix_cp_recheck_wait", mandacaru_fix_cp_recheck_wait.GetInitValue());
	mandacaru_fix_jit_psq_indexed = parser.get("mandacaru_fix_jit_psq_indexed", mandacaru_fix_jit_psq_indexed.GetInitValue());
	mandacaru_fix_jit_fsel_ps1 = parser.get("mandacaru_fix_jit_fsel_ps1", mandacaru_fix_jit_fsel_ps1.GetInitValue());
	mandacaru_fix_title_fixes = parser.get("mandacaru_fix_title_fixes", mandacaru_fix_title_fixes.GetInitValue());
	mandacaru_fix_query_idle_poll = parser.get("mandacaru_fix_query_idle_poll", mandacaru_fix_query_idle_poll.GetInitValue());
	mandacaru_fix_swap_keep_image = parser.get("mandacaru_fix_swap_keep_image", mandacaru_fix_swap_keep_image.GetInitValue());
	mandacaru_fix_ghs_guest_mutex = parser.get("mandacaru_fix_ghs_guest_mutex", mandacaru_fix_ghs_guest_mutex.GetInitValue());
	mandacaru_fix_drop_broken_update = parser.get("mandacaru_fix_drop_broken_update", mandacaru_fix_drop_broken_update.GetInitValue());
	mandacaru_streamout_readback = parser.get("mandacaru_streamout_readback_v2", mandacaru_streamout_readback.GetInitValue());
	mandacaru_preload_ram_limit = parser.get("mandacaru_preload_ram_limit", mandacaru_preload_ram_limit.GetInitValue());
	mandacaru_fix_nan_clamp = parser.get("mandacaru_fix_nan_clamp", mandacaru_fix_nan_clamp.GetInitValue());
	mandacaru_fix_relwrite_switch = parser.get("mandacaru_fix_relwrite_switch", mandacaru_fix_relwrite_switch.GetInitValue());
	mandacaru_fix_vs_semantic_hash = parser.get("mandacaru_fix_vs_semantic_hash", mandacaru_fix_vs_semantic_hash.GetInitValue());
	mandacaru_mali_no_sem_chain = parser.get("mandacaru_mali_no_sem_chain", mandacaru_mali_no_sem_chain.GetInitValue());
	mandacaru_copy_discard_load = parser.get("mandacaru_copy_discard_load", mandacaru_copy_discard_load.GetInitValue());
	mandacaru_prologue_upload = parser.get("mandacaru_prologue_upload", mandacaru_prologue_upload.GetInitValue());
	mandacaru_prologue_copy = parser.get("mandacaru_prologue_copy", mandacaru_prologue_copy.GetInitValue());
	mandacaru_loop_limit = parser.get("mandacaru_loop_limit", mandacaru_loop_limit.GetInitValue());
	mandacaru_streamout_new = parser.get("mandacaru_streamout_new", mandacaru_streamout_new.GetInitValue());
	mandacaru_rects_no_cull = parser.get("mandacaru_rects_no_cull", mandacaru_rects_no_cull.GetInitValue());
	mandacaru_occlusion_cpu_visible = parser.get("mandacaru_occlusion_cpu_visible", mandacaru_occlusion_cpu_visible.GetInitValue());
	mandacaru_precompile_from_cache = parser.get("mandacaru_precompile_from_cache", mandacaru_precompile_from_cache.GetInitValue());
	mandacaru_turnip_sysmem = parser.get("mandacaru_turnip_sysmem", mandacaru_turnip_sysmem.GetInitValue());
	mandacaru_turnip_pass_barrier = parser.get("mandacaru_turnip_pass_barrier", mandacaru_turnip_pass_barrier.GetInitValue());
	mandacaru_driver_guard = parser.get("mandacaru_driver_guard", mandacaru_driver_guard.GetInitValue());
	mandacaru_jit_bit_imm = parser.get("mandacaru_jit_bit_imm", mandacaru_jit_bit_imm.GetInitValue());
	mandacaru_jit_cmp_reuse = parser.get("mandacaru_jit_cmp_reuse", mandacaru_jit_cmp_reuse.GetInitValue());
	mandacaru_jit_function_limit = parser.get("mandacaru_jit_function_limit", mandacaru_jit_function_limit.GetInitValue());
	mandacaru_jit_rotate_shift = parser.get("mandacaru_jit_rotate_shift", mandacaru_jit_rotate_shift.GetInitValue());
	mandacaru_streamout_keep_unwritten = parser.get("mandacaru_streamout_keep_unwritten", mandacaru_streamout_keep_unwritten.GetInitValue());
	mandacaru_turnip_log = parser.get("mandacaru_turnip_log", mandacaru_turnip_log.GetInitValue());
	mandacaru_lowram_texture_cleanup = parser.get("mandacaru_lowram_texture_cleanup", mandacaru_lowram_texture_cleanup.GetInitValue());
	mandacaru_buffer_hash_crc = parser.get("mandacaru_buffer_hash_crc", mandacaru_buffer_hash_crc.GetInitValue());
	mandacaru_frag_only_barriers = parser.get("mandacaru_frag_only_barriers", mandacaru_frag_only_barriers.GetInitValue());
	enable_recompiler_aot_cache = parser.get("enable_recompiler_aot_cache_v2", enable_recompiler_aot_cache.GetInitValue());
	limit_shader_compiler_threads = parser.get("limit_shader_compiler_threads", limit_shader_compiler_threads.GetInitValue());
	limit_to_half_fps = parser.get("limit_to_half_fps", limit_to_half_fps.GetInitValue());
	skip_depth_only_draws = parser.get("skip_depth_only_draws", skip_depth_only_draws.GetInitValue());
	emulation_speed_percent = parser.get("emulation_speed_percent", emulation_speed_percent.GetInitValue());
	fsr3_frame_gen = parser.get("fsr3_frame_gen", fsr3_frame_gen.GetInitValue());
	fsr3_fg_multiplier = parser.get("fsr3_fg_multiplier", fsr3_fg_multiplier.GetInitValue());
	fsr3_fg_flow_scale = parser.get("fsr3_fg_flow_scale", fsr3_fg_flow_scale.GetInitValue());
	fsr3_fg_pyramid = parser.get("fsr3_fg_pyramid", fsr3_fg_pyramid.GetInitValue());
	fsr3_fg_performance_mode = parser.get("fsr3_fg_performance_mode", fsr3_fg_performance_mode.GetInitValue());
	fsr3_fg_base_fps_limit = parser.get("fsr3_fg_base_fps_limit", fsr3_fg_base_fps_limit.GetInitValue());
	fsr3_upscale = parser.get("fsr3_upscale", fsr3_upscale.GetInitValue());
	fsr3_ov_show = parser.get("fsr3_ov_show", fsr3_ov_show.GetInitValue());
	fsr3_ov_decimals = parser.get("fsr3_ov_decimals", fsr3_ov_decimals.GetInitValue());
	fsr3_ov_style = parser.get("fsr3_ov_style", fsr3_ov_style.GetInitValue());
	fsr3_ov_gpu_ms = parser.get("fsr3_ov_gpu_ms", fsr3_ov_gpu_ms.GetInitValue());

	const char* mlc = parser.get("mlc_path", "");
	mlc_path = mlc;

	permanent_storage = parser.get("permanent_storage", permanent_storage);

	proxy_server = parser.get("proxy_server", "");
	custom_driver_path = parser.get("custom_driver_path", "");
	disable_screensaver = parser.get("disable_screensaver", disable_screensaver);
	play_boot_sound = parser.get("play_boot_sound", play_boot_sound);
	rtc_use_system_time = parser.get("rtc_use_system_time", rtc_use_system_time);
	rtc_custom_timestamp = parser.get("rtc_custom_timestamp", rtc_custom_timestamp);
	qol_quick_screenshot_enabled = parser.get("qol_quick_screenshot_enabled", qol_quick_screenshot_enabled);
	qol_quick_controller_profile_switcher_enabled = parser.get("qol_quick_controller_profile_switcher_enabled", qol_quick_controller_profile_switcher_enabled);
	qol_in_game_cheats_enabled = parser.get("qol_in_game_cheats_enabled", qol_in_game_cheats_enabled);
	console_language = parser.get("console_language", console_language.GetInitValue());

	game_paths.clear();
	auto game_path_parser = parser.get("GamePaths");
	for (auto element = game_path_parser.get("Entry"); element.valid(); element = game_path_parser.get("Entry", element))
	{
		const std::string path = element.value("");
		if (path.empty())
			continue;
		try
		{
			game_paths.emplace_back(path);
		}
		catch (const std::exception&)
		{
			cemuLog_log(LogType::Force, "config load error: can't load game path: {}", path);
		}
	}

	std::unique_lock _lock(game_cache_entries_mutex);
	game_cache_entries.clear();
	auto game_cache_parser = parser.get("GameCache");
	for (auto element = game_cache_parser.get("Entry"); element.valid(); element = game_cache_parser.get("Entry", element))
	{
		const char* rpx = element.get("path", "");
		try
		{
			GameEntry entry{};
			entry.rpx_file = boost::nowide::widen(rpx);
			entry.title_id = element.get<decltype(entry.title_id)>("title_id");
			entry.legacy_name = boost::nowide::widen(element.get("name", ""));
			entry.custom_name = element.get("custom_name", "");
			entry.legacy_region = element.get("region", 0);
			entry.legacy_version = element.get("version", 0);
			entry.legacy_update_version = element.get("version", 0);
			entry.legacy_dlc_version = element.get("dlc_version", 0);
			entry.legacy_time_played = element.get<decltype(entry.legacy_time_played)>("time_played");
			entry.legacy_last_played = element.get<decltype(entry.legacy_last_played)>("last_played");
			entry.favorite = element.get("favorite", false);
			game_cache_entries.emplace_back(entry);

			if (entry.title_id != 0)
			{
				if (entry.favorite)
					game_cache_favorites.emplace(entry.title_id);
				else
					game_cache_favorites.erase(entry.title_id);
			}
		}
		catch (const std::exception&)
		{
			cemuLog_log(LogType::Force, "config load error: can't load game cache entry: {}", rpx);
		}
	}
	_lock.unlock();

	graphic_pack_entries.clear();
	auto graphic_pack_parser = parser.get("GraphicPack");
	for (auto element = graphic_pack_parser.get("Entry"); element.valid(); element = graphic_pack_parser.get("Entry", element))
	{
		std::string filename = element.get_attribute("filename", "");
		if(filename.empty()) // legacy loading
		{
			filename = element.get("filename", "");
			fs::path path = fs::path(filename).lexically_normal();
			graphic_pack_entries.try_emplace(path);
			const std::string category = element.get("category", "");
			const std::string preset = element.get("preset", "");
			graphic_pack_entries[filename].try_emplace(category, preset);
		}
		else
		{
			fs::path path = fs::path(filename).lexically_normal();
			graphic_pack_entries.try_emplace(path);

			const bool disabled = element.get_attribute("disabled", false);
			if (disabled)
			{
				graphic_pack_entries[path].try_emplace("_disabled", "true");
			}

			for (auto preset = element.get("Preset"); preset.valid(); preset = element.get("Preset", preset))
			{
				const std::string category = preset.get("category", "");
				const std::string active_preset = preset.get("preset", "");
				graphic_pack_entries[path].try_emplace(category, active_preset);
			}
		}

	}

	// graphics
	auto graphic = parser.get("Graphic");
	graphic_api = graphic.get("api", kDefaultGraphicsAPI);
	graphic.get("device", legacy_graphic_device_uuid);
	if (graphic.get("vkDevice").valid())
		graphic.get("vkDevice", vk_graphic_device_uuid);
	else
		vk_graphic_device_uuid = legacy_graphic_device_uuid;
	mtl_graphic_device_uuid = graphic.get("mtlDevice", 0);
	android_renderer_mode = graphic.get("AndroidRendererMode", (sint32)kAndroidRendererAuto);
	vsync = graphic.get("VSync", 0);
	overrideAppGammaPreference = graphic.get("OverrideAppGammaPreference", false);
	overrideGammaValue = graphic.get("OverrideGammaValue", 2.2f);
	if(overrideGammaValue < 0)
		overrideGammaValue = 2.2f;
	userDisplayGamma = graphic.get("UserDisplayGamma", 2.2f);
	if(userDisplayGamma < 0)
		userDisplayGamma = 2.2f;
	gx2drawdone_sync = graphic.get("GX2DrawdoneSync_v2", false);
	upscale_filter = graphic.get("UpscaleFilter", kBicubicHermiteFilter);
	downscale_filter = graphic.get("DownscaleFilter", kLinearFilter);
	fsr_sharpness = graphic.get("FSRSharpness", 0.2f);
	fullscreen_scaling = graphic.get("FullscreenScaling", kKeepAspectRatio);
	async_compile = graphic.get("AsyncCompile", async_compile);
	vk_accurate_barriers = graphic.get("vkAccurateBarriers", true); // this used to be "VulkanAccurateBarriers" but because we changed the default to true in 1.27.1 the option name had to be changed
	texture_compression_bc1 = graphic.get("TextureCompressionBC1", false);
	texture_compression_bc2 = graphic.get("TextureCompressionBC2", false);
	texture_compression_bc3 = graphic.get("TextureCompressionBC3", false);
	texture_compression_bc4 = graphic.get("TextureCompressionBC4", false);
	texture_compression_bc5 = graphic.get("TextureCompressionBC5", false);
#ifdef ENABLE_METAL
	force_mesh_shaders = graphic.get("ForceMeshShaders", false);
#endif

	auto overlay_node = graphic.get("Overlay");
	if(overlay_node.valid())
	{
		overlay.position = overlay_node.get("Position", ScreenPosition::kDisabled);
		overlay.text_color = overlay_node.get("TextColor", 0xFFFFFFFF);
		overlay.text_scale = overlay_node.get("TextScale", 100);
		overlay.fps = overlay_node.get("FPS", true);
		overlay.drawcalls = overlay_node.get("DrawCalls", false);
		overlay.cpu_usage = overlay_node.get("CPUUsage", false);
		overlay.cpu_per_core_usage = overlay_node.get("CPUPerCoreUsage", false);
		overlay.ram_usage = overlay_node.get("RAMUsage", false);
		overlay.vram_usage = overlay_node.get("VRAMUsage", false);
		overlay.debug = overlay_node.get("Debug", false);
		overlay.frame_time = overlay_node.get("FrameTime", false);
		overlay.device_thermal_status = overlay_node.get("DeviceThermalStatus", false);
		overlay.horizontal_layout = overlay_node.get("HorizontalLayout", false);
		overlay.background_opacity = overlay_node.get("BackgroundOpacity", 0.65f);

		notification.controller_profiles = overlay_node.get("ControllerProfiles", true);
		notification.controller_battery = overlay_node.get("ControllerBattery", true);
		notification.shader_compiling = overlay_node.get("ShaderCompiling", true);
	}
	else
	{
		// legacy support
		overlay.position = graphic.get("OverlayPosition", ScreenPosition::kDisabled);
		overlay.text_color = graphic.get("OverlayTextColor", 0xFFFFFFFF);
		overlay.fps = graphic.get("OverlayFPS", true);
		overlay.drawcalls = graphic.get("OverlayDrawCalls", false);
		overlay.cpu_usage = graphic.get("OverlayCPUUsage", false);
		overlay.cpu_per_core_usage = graphic.get("OverlayCPUPerCoreUsage", false);
		overlay.ram_usage = graphic.get("OverlayRAMUsage", false);

		notification.controller_profiles = graphic.get("OverlayControllerProfiles", true);
		notification.controller_battery = graphic.get("OverlayControllerBattery", true);
		notification.shader_compiling = graphic.get("ShaderCompiling", true);
	}

	auto notification_node = graphic.get("Notification");
	if (notification_node.valid())
	{
		notification.position = notification_node.get("Position", ScreenPosition::kTopLeft);
		notification.text_color = notification_node.get("TextColor", 0xFFFFFFFF);
		notification.text_scale = notification_node.get("TextScale", 100);
		notification.controller_profiles = notification_node.get("ControllerProfiles", true);
		notification.controller_battery = notification_node.get("ControllerBattery", false);
		notification.shader_compiling = notification_node.get("ShaderCompiling", true);
		notification.friends = notification_node.get("FriendService", true);
	}

	// audio
	auto audio = parser.get("Audio");
	audio_api = audio.get("api", 0);
	audio_delay = audio.get("delay", 2);
	audio_video_sync = audio.get("AVSync", audio_video_sync.GetInitValue());
	tv_channels = audio.get("TVChannels", kStereo);
	pad_channels = audio.get("PadChannels", kStereo);
	input_channels = audio.get("InputChannels", kMono);
	tv_volume = audio.get("TVVolume", 20);
	pad_volume = audio.get("PadVolume", 0);
	input_volume = audio.get("InputVolume", 20);
	portal_volume = audio.get("PortalVolume", 20);
	fast_audio_resampling = audio.get("FastResampling", fast_audio_resampling.GetInitValue());
	force_audio_downmix = audio.get("ForceAudioDownmix", force_audio_downmix.GetInitValue());
	audio_buffer_sync = audio.get("BufferSync", audio_buffer_sync.GetInitValue());

	const auto tv = audio.get("TVDevice", "");
	try
	{
		tv_device = boost::nowide::widen(tv);
	}
	catch (const std::exception&)
	{
		cemuLog_log(LogType::Force, "config load error: can't load tv device: {}", tv);
	}

	const auto pad = audio.get("PadDevice", "");
	try
	{
		pad_device = boost::nowide::widen(pad);
	}
	catch (const std::exception&)
	{
		cemuLog_log(LogType::Force, "config load error: can't load pad device: {}", pad);
	}

	const auto input_device_name = audio.get("InputDevice", "");
	try
	{
		input_device = boost::nowide::widen(input_device_name);
	}
	catch (const std::exception&)
	{
		cemuLog_log(LogType::Force, "config load error: can't load input device: {}", input_device_name);
	}

	const auto portal_device_name = audio.get("PortalDevice", "");
	try
	{
		portal_device = boost::nowide::widen(portal_device_name);
	}
	catch (const std::exception&)
	{
		cemuLog_log(LogType::Force, "config load error: can't load input device: {}", portal_device_name);
	}

	// account
	auto acc = parser.get("Account");
	account.m_persistent_id = acc.get("PersistentId", account.m_persistent_id);
	// legacy online settings, we only parse these for upgrading purposes
	account.legacy_online_enabled = acc.get("OnlineEnabled", account.legacy_online_enabled);
	account.legacy_active_service = acc.get("ActiveService",account.legacy_active_service);
	// per-account online setting
	auto accService = parser.get("AccountService");
	account.service_select.clear();
	for (auto element = accService.get("SelectedService"); element.valid(); element = accService.get("SelectedService", element))
	{
		uint32 persistentId = element.get_attribute<uint32>("PersistentId", 0);
		sint32 serviceIndex = element.get_attribute<sint32>("Service", 0);
		NetworkService networkService = static_cast<NetworkService>(serviceIndex);
		if (persistentId < Account::kMinPersistendId)
			continue;
		if(networkService == NetworkService::Offline || networkService == NetworkService::Nintendo || networkService == NetworkService::Pretendo || networkService == NetworkService::Custom)
			account.service_select.emplace(persistentId, networkService);
	}
	// debug
	auto debug = parser.get("Debug");
#if BOOST_OS_WINDOWS
	crash_dump = debug.get("CrashDumpWindows", crash_dump);
#elif BOOST_OS_UNIX
	crash_dump = debug.get("CrashDumpUnix", crash_dump);
#endif
	gdb_port = debug.get("GDBPort", 1337);
#ifdef ENABLE_METAL
	gpu_capture_dir = debug.get("GPUCaptureDir", "");
	framebuffer_fetch = debug.get("FramebufferFetch", true);
#endif

	// input
	auto input = parser.get("Input");
	auto dsuc = input.get("DSUC");
	dsu_client.host = dsuc.get_attribute("host", dsu_client.host);
	dsu_client.port = dsuc.get_attribute("port", dsu_client.port);

	// emulatedusbdevices
	auto usbdevices = parser.get("EmulatedUsbDevices");
	emulated_usb_devices.emulate_skylander_portal = usbdevices.get("EmulateSkylanderPortal", emulated_usb_devices.emulate_skylander_portal);
	emulated_usb_devices.emulate_infinity_base = usbdevices.get("EmulateInfinityBase", emulated_usb_devices.emulate_infinity_base);
	emulated_usb_devices.emulate_dimensions_toypad = usbdevices.get("EmulateDimensionsToypad", emulated_usb_devices.emulate_dimensions_toypad);

	return parser;
}

XMLConfigParser CemuConfig::Save(XMLConfigParser& parser)
{
	auto config = parser.set("content");
	// general settings
	config.set("logflag", log_flag.GetValue());
	config.set("advanced_ppc_logging", advanced_ppc_logging.GetValue());
	config.set("advanced_iml_optimizations", advanced_iml_optimizations.GetValue());
	config.set("memory_usage_brake", memory_usage_brake.GetValue());
	config.set("memory_ceiling_mb", memory_ceiling_mb.GetValue());
	config.set("mandacaru_soft_assert", mandacaru_soft_assert.GetValue());
	config.set("mandacaru_buffer_cache_guard", mandacaru_buffer_cache_guard.GetValue());
	config.set("mandacaru_null_page_absorber", mandacaru_null_page_absorber.GetValue());
	config.set("mandacaru_invalid_access_absorber", mandacaru_invalid_access_absorber.GetValue());
	config.set("mandacaru_precompile_all", mandacaru_precompile_all.GetValue());
	config.set("mandacaru_debug_view", mandacaru_debug_view.GetValue());
	config.set("mandacaru_turnip_full_ext", mandacaru_turnip_full_ext.GetValue());
	config.set("mandacaru_pipeline_nonblocking", mandacaru_pipeline_nonblocking.GetValue());
	config.set("mandacaru_pipeline_slow_last", mandacaru_pipeline_slow_last.GetValue());
	config.set("mandacaru_compile_low_priority", mandacaru_compile_low_priority.GetValue());
	config.set("mandacaru_jit_memory_brake", mandacaru_jit_memory_brake.GetValue());
	config.set("mandacaru_jit_brake_mb", mandacaru_jit_brake_mb.GetValue());
	config.set("mandacaru_smart_quarantine", mandacaru_smart_quarantine.GetValue());
	config.set("mandacaru_extra_diagnostics", mandacaru_extra_diagnostics.GetValue());
	config.set("mandacaru_fix_mutex_inherit", mandacaru_fix_mutex_inherit.GetValue());
	config.set("mandacaru_fix_cp_recheck_wait", mandacaru_fix_cp_recheck_wait.GetValue());
	config.set("mandacaru_fix_jit_psq_indexed", mandacaru_fix_jit_psq_indexed.GetValue());
	config.set("mandacaru_fix_jit_fsel_ps1", mandacaru_fix_jit_fsel_ps1.GetValue());
	config.set("mandacaru_fix_title_fixes", mandacaru_fix_title_fixes.GetValue());
	config.set("mandacaru_fix_query_idle_poll", mandacaru_fix_query_idle_poll.GetValue());
	config.set("mandacaru_fix_swap_keep_image", mandacaru_fix_swap_keep_image.GetValue());
	config.set("mandacaru_fix_ghs_guest_mutex", mandacaru_fix_ghs_guest_mutex.GetValue());
	config.set("mandacaru_fix_drop_broken_update", mandacaru_fix_drop_broken_update.GetValue());
	config.set("mandacaru_streamout_readback_v2", mandacaru_streamout_readback.GetValue());
	config.set("mandacaru_preload_ram_limit", mandacaru_preload_ram_limit.GetValue());
	config.set("mandacaru_fix_nan_clamp", mandacaru_fix_nan_clamp.GetValue());
	config.set("mandacaru_fix_relwrite_switch", mandacaru_fix_relwrite_switch.GetValue());
	config.set("mandacaru_fix_vs_semantic_hash", mandacaru_fix_vs_semantic_hash.GetValue());
	config.set("mandacaru_mali_no_sem_chain", mandacaru_mali_no_sem_chain.GetValue());
	config.set("mandacaru_copy_discard_load", mandacaru_copy_discard_load.GetValue());
	config.set("mandacaru_prologue_upload", mandacaru_prologue_upload.GetValue());
	config.set("mandacaru_prologue_copy", mandacaru_prologue_copy.GetValue());
	config.set("mandacaru_loop_limit", mandacaru_loop_limit.GetValue());
	config.set("mandacaru_streamout_new", mandacaru_streamout_new.GetValue());
	config.set("mandacaru_rects_no_cull", mandacaru_rects_no_cull.GetValue());
	config.set("mandacaru_occlusion_cpu_visible", mandacaru_occlusion_cpu_visible.GetValue());
	config.set("mandacaru_precompile_from_cache", mandacaru_precompile_from_cache.GetValue());
	config.set("mandacaru_turnip_sysmem", mandacaru_turnip_sysmem.GetValue());
	config.set("mandacaru_turnip_pass_barrier", mandacaru_turnip_pass_barrier.GetValue());
	config.set("mandacaru_driver_guard", mandacaru_driver_guard.GetValue());
	config.set("mandacaru_jit_bit_imm", mandacaru_jit_bit_imm.GetValue());
	config.set("mandacaru_jit_cmp_reuse", mandacaru_jit_cmp_reuse.GetValue());
	config.set("mandacaru_jit_function_limit", mandacaru_jit_function_limit.GetValue());
	config.set("mandacaru_jit_rotate_shift", mandacaru_jit_rotate_shift.GetValue());
	config.set("mandacaru_streamout_keep_unwritten", mandacaru_streamout_keep_unwritten.GetValue());
	config.set("mandacaru_turnip_log", mandacaru_turnip_log.GetValue());
	config.set("mandacaru_lowram_texture_cleanup", mandacaru_lowram_texture_cleanup.GetValue());
	config.set("mandacaru_buffer_hash_crc", mandacaru_buffer_hash_crc.GetValue());
	config.set("mandacaru_frag_only_barriers", mandacaru_frag_only_barriers.GetValue());
	config.set("enable_recompiler_aot_cache_v2", enable_recompiler_aot_cache.GetValue());
	config.set("limit_shader_compiler_threads", limit_shader_compiler_threads.GetValue());
	config.set("limit_to_half_fps", limit_to_half_fps.GetValue());
	config.set("skip_depth_only_draws", skip_depth_only_draws.GetValue());
	config.set("emulation_speed_percent", emulation_speed_percent.GetValue());
	config.set("fsr3_frame_gen", fsr3_frame_gen.GetValue());
	config.set("fsr3_fg_multiplier", fsr3_fg_multiplier.GetValue());
	config.set("fsr3_fg_flow_scale", fsr3_fg_flow_scale.GetValue());
	config.set("fsr3_fg_pyramid", fsr3_fg_pyramid.GetValue());
	config.set("fsr3_fg_performance_mode", fsr3_fg_performance_mode.GetValue());
	config.set("fsr3_fg_base_fps_limit", fsr3_fg_base_fps_limit.GetValue());
	config.set("fsr3_upscale", fsr3_upscale.GetValue());
	config.set("fsr3_ov_show", fsr3_ov_show.GetValue());
	config.set("fsr3_ov_decimals", fsr3_ov_decimals.GetValue());
	config.set("fsr3_ov_style", fsr3_ov_style.GetValue());
	config.set("fsr3_ov_gpu_ms", fsr3_ov_gpu_ms.GetValue());
	config.set("mlc_path", mlc_path.GetValue().c_str());
	config.set<bool>("permanent_storage", permanent_storage);
	config.set("proxy_server", proxy_server.GetValue().c_str());
	config.set("custom_driver_path", custom_driver_path.GetValue().c_str());
	config.set<bool>("play_boot_sound", play_boot_sound);
	config.set<bool>("rtc_use_system_time", rtc_use_system_time);
	config.set<sint64>("rtc_custom_timestamp", rtc_custom_timestamp);
	config.set<bool>("qol_quick_screenshot_enabled", qol_quick_screenshot_enabled);
	config.set<bool>("qol_quick_controller_profile_switcher_enabled", qol_quick_controller_profile_switcher_enabled);
	config.set<bool>("qol_in_game_cheats_enabled", qol_in_game_cheats_enabled);

	// config.set("cpu_mode", cpu_mode.GetValue());
	//config.set("console_region", console_region.GetValue());
	config.set("console_language", console_language.GetValue());

	// game paths
	auto game_path_parser = config.set("GamePaths");
	for (const auto& entry : game_paths)
	{
		game_path_parser.set("Entry", entry.c_str());
	}

	// game list cache
	std::unique_lock _lock(game_cache_entries_mutex);
	auto game_cache_parser = config.set("GameCache");
	for (const auto& game : game_cache_entries)
	{
		auto entry = game_cache_parser.set("Entry");

		entry.set("title_id", (sint64)game.title_id);
		entry.set("name", boost::nowide::narrow(game.legacy_name).c_str());
		entry.set("custom_name", game.custom_name.c_str());
		entry.set("region", (sint32)game.legacy_region);
		entry.set("version", (sint32)game.legacy_update_version);
		entry.set("dlc_version", (sint32)game.legacy_dlc_version);
		entry.set("path", boost::nowide::narrow(game.rpx_file).c_str());
		entry.set("time_played", game.legacy_time_played);
		entry.set("last_played", game.legacy_last_played);
		entry.set("favorite", game.favorite);
	}
	_lock.unlock();

	auto graphic_pack_parser = config.set("GraphicPack");
	for (const auto& game : graphic_pack_entries)
	{
		auto entry = graphic_pack_parser.set("Entry");
		entry.set_attribute("filename",_pathToUtf8(game.first).c_str());
		for(const auto& kv : game.second)
		{
			// TODO: less hacky pls
			if(boost::iequals(kv.first, "_disabled"))
			{
				entry.set_attribute("disabled", true);
				continue;
			}

			auto preset = entry.set("Preset");
			if(!kv.first.empty())
				preset.set("category", kv.first.c_str());

			preset.set("preset", kv.second.c_str());
		}
	}

	// graphics
	auto graphic = config.set("Graphic");
	graphic.set("api", graphic_api);
	graphic.set("device", legacy_graphic_device_uuid);
	graphic.set("vkDevice", vk_graphic_device_uuid);
	graphic.set("mtlDevice", mtl_graphic_device_uuid);
	graphic.set("AndroidRendererMode", android_renderer_mode.GetValue());
	graphic.set("VSync", vsync);
	graphic.set("OverrideAppGammaPreference", overrideAppGammaPreference);
	graphic.set("OverrideGammaValue", overrideGammaValue);
	graphic.set("UserDisplayGamma", userDisplayGamma);
	graphic.set("GX2DrawdoneSync_v2", gx2drawdone_sync);
#ifdef ENABLE_METAL
	graphic.set("ForceMeshShaders", force_mesh_shaders);
#endif
	//graphic.set("PrecompiledShaders", precompiled_shaders.GetValue());
	graphic.set("UpscaleFilter", upscale_filter);
	graphic.set("DownscaleFilter", downscale_filter);
	graphic.set("FSRSharpness", fsr_sharpness.GetValue());
	graphic.set("FullscreenScaling", fullscreen_scaling);
	graphic.set("AsyncCompile", async_compile.GetValue());
	graphic.set("vkAccurateBarriers", vk_accurate_barriers);
	graphic.set("TextureCompressionBC1", texture_compression_bc1);
	graphic.set("TextureCompressionBC2", texture_compression_bc2);
	graphic.set("TextureCompressionBC3", texture_compression_bc3);
	graphic.set("TextureCompressionBC4", texture_compression_bc4);
	graphic.set("TextureCompressionBC5", texture_compression_bc5);

	auto overlay_node = graphic.set("Overlay");
	overlay_node.set("Position", overlay.position);
	overlay_node.set("TextColor", overlay.text_color);
	overlay_node.set("TextScale", overlay.text_scale);
	overlay_node.set("FPS", overlay.fps);
	overlay_node.set("DrawCalls", overlay.drawcalls);
	overlay_node.set("CPUUsage", overlay.cpu_usage);
	overlay_node.set("CPUPerCoreUsage", overlay.cpu_per_core_usage);
	overlay_node.set("RAMUsage", overlay.ram_usage);
	overlay_node.set("VRAMUsage", overlay.vram_usage);
	overlay_node.set("Debug", overlay.debug);
	overlay_node.set("FrameTime", overlay.frame_time);
	overlay_node.set("DeviceThermalStatus", overlay.device_thermal_status);
	overlay_node.set("HorizontalLayout", overlay.horizontal_layout);
	overlay_node.set("BackgroundOpacity", overlay.background_opacity);

	auto notification_node = graphic.set("Notification");
	notification_node.set("Position", notification.position);
	notification_node.set("TextColor", notification.text_color);
	notification_node.set("TextScale", notification.text_scale);
	notification_node.set("ControllerProfiles", notification.controller_profiles);
	notification_node.set("ControllerBattery", notification.controller_battery);
	notification_node.set("ShaderCompiling", notification.shader_compiling);
	notification_node.set("FriendService", notification.friends);

	// audio
	auto audio = config.set("Audio");
	audio.set("api", audio_api);
	audio.set("delay", audio_delay);
	audio.set("AVSync", audio_video_sync.GetValue());
	audio.set("TVChannels", tv_channels);
	audio.set("PadChannels", pad_channels);
	audio.set("InputChannels", input_channels);
	audio.set("TVVolume", tv_volume);
	audio.set("PadVolume", pad_volume);
	audio.set("InputVolume", input_volume);
	audio.set("PortalVolume", portal_volume);
	audio.set("FastResampling", fast_audio_resampling.GetValue());
	audio.set("ForceAudioDownmix", force_audio_downmix.GetValue());
	audio.set("BufferSync", audio_buffer_sync.GetValue());
	audio.set("TVDevice", boost::nowide::narrow(tv_device).c_str());
	audio.set("PadDevice", boost::nowide::narrow(pad_device).c_str());
	audio.set("InputDevice", boost::nowide::narrow(input_device).c_str());
	audio.set("PortalDevice", boost::nowide::narrow(portal_device).c_str());

	// account
	auto acc = config.set("Account");
	acc.set("PersistentId", account.m_persistent_id.GetValue());
	// legacy online mode setting
	acc.set("OnlineEnabled", account.legacy_online_enabled.GetValue());
	acc.set("ActiveService",account.legacy_active_service.GetValue());
	// per-account online setting
	auto accService = config.set("AccountService");
	for(auto& it : account.service_select)
	{
		auto entry = accService.set("SelectedService");
		entry.set_attribute("PersistentId", it.first);
		entry.set_attribute("Service", static_cast<sint32>(it.second));
	}
	// debug
	auto debug = config.set("Debug");
#if BOOST_OS_WINDOWS
	debug.set("CrashDumpWindows", crash_dump.GetValue());
#elif BOOST_OS_UNIX
	debug.set("CrashDumpUnix", crash_dump.GetValue());
#endif
	debug.set("GDBPort", gdb_port);
#ifdef ENABLE_METAL
	debug.set("GPUCaptureDir", gpu_capture_dir);
	debug.set("FramebufferFetch", framebuffer_fetch);
#endif

	// input
	auto input = config.set("Input");
	auto dsuc = input.set("DSUC");
	dsuc.set_attribute("host", dsu_client.host);
	dsuc.set_attribute("port", dsu_client.port);

	// emulated usb devices
	auto usbdevices = config.set("EmulatedUsbDevices");
	usbdevices.set("EmulateSkylanderPortal", emulated_usb_devices.emulate_skylander_portal.GetValue());
	usbdevices.set("EmulateInfinityBase", emulated_usb_devices.emulate_infinity_base.GetValue());
	usbdevices.set("EmulateDimensionsToypad", emulated_usb_devices.emulate_dimensions_toypad.GetValue());

	return config;
}

GameEntry* CemuConfig::GetGameEntryByTitleId(uint64 titleId)
{
	// assumes game_cache_entries_mutex is already held
	for (auto& it : game_cache_entries)
	{
		if (it.title_id == titleId)
			return &it;
	}
	return nullptr;
}

GameEntry* CemuConfig::CreateGameEntry(uint64 titleId)
{
	// assumes game_cache_entries_mutex is already held
	GameEntry gameEntry;
	gameEntry.title_id = titleId;
	game_cache_entries.emplace_back(gameEntry);
	return &game_cache_entries.back();
}

bool CemuConfig::IsGameListFavorite(uint64 titleId)
{
	std::unique_lock _lock(game_cache_entries_mutex);
	return game_cache_favorites.find(titleId) != game_cache_favorites.end();
}

void CemuConfig::SetGameListFavorite(uint64 titleId, bool isFavorite)
{
	std::unique_lock _lock(game_cache_entries_mutex);
	GameEntry* gameEntry = GetGameEntryByTitleId(titleId);
	if (!gameEntry)
		gameEntry = CreateGameEntry(titleId);
	gameEntry->favorite = isFavorite;
	if (isFavorite)
		game_cache_favorites.emplace(titleId);
	else
		game_cache_favorites.erase(titleId);
}

bool CemuConfig::GetGameListCustomName(uint64 titleId, std::string& customName)
{
	std::unique_lock _lock(game_cache_entries_mutex);
	GameEntry* gameEntry = GetGameEntryByTitleId(titleId);
	if (gameEntry && !gameEntry->custom_name.empty())
	{
		customName = gameEntry->custom_name;
		return true;
	}
	return false;
}

void CemuConfig::SetGameListCustomName(uint64 titleId, std::string customName)
{
	std::unique_lock _lock(game_cache_entries_mutex);
	GameEntry* gameEntry = GetGameEntryByTitleId(titleId);
	if (!gameEntry)
	{
		if (customName.empty())
			return;
		gameEntry = CreateGameEntry(titleId);
	}
	gameEntry->custom_name = std::move(customName);
}

NetworkService CemuConfig::GetAccountNetworkService(uint32 persistentId)
{
	auto it = account.service_select.find(persistentId);
	if (it != account.service_select.end())
	{
		NetworkService serviceIndex = it->second;
		// make sure the returned service is valid
		if (serviceIndex != NetworkService::Offline &&
			serviceIndex != NetworkService::Nintendo &&
			serviceIndex != NetworkService::Pretendo &&
			serviceIndex != NetworkService::Custom)
			return NetworkService::Offline;
		if( static_cast<NetworkService>(serviceIndex) == NetworkService::Custom && !NetworkConfig::XMLExists() )
			return NetworkService::Offline; // custom is selected but no custom config exists
		return serviceIndex;
	}
	// if not found, return the legacy value
	if(!account.legacy_online_enabled)
		return NetworkService::Offline;
	return static_cast<NetworkService>(account.legacy_active_service.GetValue() + 1); // +1 because "Offline" now takes index 0
}

void CemuConfig::SetAccountSelectedService(uint32 persistentId, NetworkService serviceIndex)
{
	account.service_select[persistentId] = serviceIndex;
}
