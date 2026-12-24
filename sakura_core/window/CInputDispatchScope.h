/*! @file
 * Input dispatch state and latency mitigation settings.
 * SPDX-License-Identifier: Zlib
 */
#pragma once

#include <windows.h>

inline bool InputLatencyMitigationsEnabled() noexcept
{
	wchar_t value[2]{};
	static const bool disabled = ::GetEnvironmentVariableW(
		L"SAKURA_DISABLE_INPUT_LATENCY_MITIGATIONS", value, 2) == 1 && value[0] == L'1';
	return !disabled;
}

class CInputDispatchScope final {
public:
	explicit CInputDispatchScope(UINT message) noexcept
		: m_previous(s_active)
	{
		s_active = message == WM_KEYDOWN || message == WM_SYSKEYDOWN
			|| message == WM_CHAR || message == WM_IME_COMPOSITION;
	}

	~CInputDispatchScope() noexcept { s_active = m_previous; }
	CInputDispatchScope(const CInputDispatchScope&) = delete;
	CInputDispatchScope& operator=(const CInputDispatchScope&) = delete;

	static bool IsActive() noexcept { return s_active; }

private:
	inline static thread_local bool s_active = false;
	bool m_previous;
};
