/*! @file */
/*
	Copyright (C) 2026, Sakura Editor Organization

	SPDX-License-Identifier: Zlib
*/
#ifndef SAKURA_CCPPIFSTATE_H_
#define SAKURA_CCPPIFSTATE_H_
#pragma once

#include <cstdint>
#include <cwchar>

// C/C++ の #if 数値定数による無効領域を軽量に追跡する。
// 数値定数と判定できない条件は、if/else の両方を有効として扱う。
struct CCppIfState {
	uint32_t m_inactiveBits = 0;
	uint32_t m_unknownBits = 0;
	uint8_t m_depth = 0;
	uint16_t m_overflowDepth = 0;

	bool IsInactive() const noexcept { return m_inactiveBits != 0; }

	bool operator==(const CCppIfState& rhs) const noexcept
	{
		return m_inactiveBits == rhs.m_inactiveBits
			&& m_unknownBits == rhs.m_unknownBits
			&& m_depth == rhs.m_depth
			&& m_overflowDepth == rhs.m_overflowDepth;
	}
	bool operator!=(const CCppIfState& rhs) const noexcept { return !(*this == rhs); }

	void ScanLine(const wchar_t* text, int length) noexcept
	{
		if (!text || length <= 0) return;

		int pos = 0;
		SkipSpace(text, length, &pos);
		if (pos >= length || text[pos] != L'#') return;
		++pos;
		SkipSpace(text, length, &pos);

		if (MatchWord(text, length, &pos, L"ifdef") || MatchWord(text, length, &pos, L"ifndef")) {
			PushUnknown();
			return;
		}
		if (MatchWord(text, length, &pos, L"if")) {
			bool nonzero = false;
			if (ParseIntegerCondition(text, length, pos, &nonzero)) {
				PushKnown(nonzero);
			} else {
				PushUnknown();
			}
			return;
		}
		if (MatchWord(text, length, &pos, L"elif")) {
			// 不明条件と同様に、この枝と後続の else をともに有効とする。
			SetTopUnknown();
			return;
		}
		if (MatchWord(text, length, &pos, L"else")) {
			ToggleTopUnlessUnknown();
			return;
		}
		if (MatchWord(text, length, &pos, L"endif")) {
			Pop();
		}
	}

private:
	static bool IsSpace(wchar_t ch) noexcept
	{
		return ch == L' ' || ch == L'\t' || ch == L'\v' || ch == L'\f';
	}

	static void SkipSpace(const wchar_t* text, int length, int* pos) noexcept
	{
		while (*pos < length && IsSpace(text[*pos])) ++*pos;
	}

	static bool IsIdentChar(wchar_t ch) noexcept
	{
		return (L'a' <= ch && ch <= L'z') || (L'A' <= ch && ch <= L'Z')
			|| (L'0' <= ch && ch <= L'9') || ch == L'_';
	}

	static bool MatchWord(const wchar_t* text, int length, int* pos, const wchar_t* word) noexcept
	{
		const int wordLength = static_cast<int>(std::wcslen(word));
		if (*pos + wordLength > length || std::wmemcmp(text + *pos, word, wordLength) != 0) return false;
		if (*pos + wordLength < length && IsIdentChar(text[*pos + wordLength])) return false;
		*pos += wordLength;
		return true;
	}

	static int DigitValue(wchar_t ch) noexcept
	{
		if (L'0' <= ch && ch <= L'9') return ch - L'0';
		if (L'a' <= ch && ch <= L'f') return ch - L'a' + 10;
		if (L'A' <= ch && ch <= L'F') return ch - L'A' + 10;
		return -1;
	}

	static bool ParseIntegerCondition(const wchar_t* text, int length, int pos, bool* nonzero) noexcept
	{
		SkipSpace(text, length, &pos);
		int parenDepth = 0;
		while (pos < length && text[pos] == L'(') {
			++parenDepth;
			++pos;
			SkipSpace(text, length, &pos);
		}
		if (pos < length && (text[pos] == L'+' || text[pos] == L'-')) ++pos;

		int base = 10;
		if (pos + 1 < length && text[pos] == L'0' && (text[pos + 1] == L'x' || text[pos + 1] == L'X')) {
			base = 16;
			pos += 2;
		}
		const int digitBegin = pos;
		bool valueIsNonzero = false;
		while (pos < length) {
			const int digit = DigitValue(text[pos]);
			if (digit < 0 || digit >= base) break;
			valueIsNonzero = valueIsNonzero || digit != 0;
			++pos;
		}
		if (pos == digitBegin) return false;

		while (pos < length && (text[pos] == L'u' || text[pos] == L'U' || text[pos] == L'l' || text[pos] == L'L')) ++pos;
		SkipSpace(text, length, &pos);
		while (parenDepth > 0 && pos < length && text[pos] == L')') {
			--parenDepth;
			++pos;
			SkipSpace(text, length, &pos);
		}
		if (parenDepth != 0) return false;
		if (pos < length && text[pos] != L'\r' && text[pos] != L'\n'
			&& !(text[pos] == L'/' && pos + 1 < length && (text[pos + 1] == L'/' || text[pos + 1] == L'*'))) {
			return false;
		}
		*nonzero = valueIsNonzero;
		return true;
	}

	void PushKnown(bool active) noexcept
	{
		if (m_depth >= 32) {
			++m_overflowDepth;
			return;
		}
		const uint32_t bit = uint32_t{1} << m_depth++;
		if (!active) m_inactiveBits |= bit;
	}

	void PushUnknown() noexcept
	{
		if (m_depth >= 32) {
			++m_overflowDepth;
			return;
		}
		const uint32_t bit = uint32_t{1} << m_depth++;
		m_unknownBits |= bit;
	}

	void SetTopUnknown() noexcept
	{
		if (m_overflowDepth != 0) return;
		if (m_depth == 0) return;
		const uint32_t bit = uint32_t{1} << (m_depth - 1);
		m_inactiveBits &= ~bit;
		m_unknownBits |= bit;
	}

	void ToggleTopUnlessUnknown() noexcept
	{
		if (m_overflowDepth != 0) return;
		if (m_depth == 0) return;
		const uint32_t bit = uint32_t{1} << (m_depth - 1);
		if ((m_unknownBits & bit) == 0) m_inactiveBits ^= bit;
	}

	void Pop() noexcept
	{
		if (m_overflowDepth != 0) {
			--m_overflowDepth;
			return;
		}
		if (m_depth == 0) return;
		const uint32_t bit = uint32_t{1} << --m_depth;
		m_inactiveBits &= ~bit;
		m_unknownBits &= ~bit;
	}
};

template<class BlockCommentRule>
inline bool IsCppIf0CommentRule(const BlockCommentRule& rule) noexcept
{
	return std::wcscmp(rule.getBlockCommentFrom(), L"#if 0") == 0
		&& std::wcscmp(rule.getBlockCommentTo(), L"#endif") == 0;
}

#endif // SAKURA_CCPPIFSTATE_H_
