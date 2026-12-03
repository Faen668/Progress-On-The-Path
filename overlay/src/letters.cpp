#include "letters.h"

#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "log.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <imstb_truetype.h>

namespace
{
	// What the window's fonts are baked with: see UiLoadFonts
	bool Ours(uint32_t c) { return c < 0x530 || (c >= 0x2013 && c <= 0x2026); }

	bool IsMark(uint32_t c) { return (c >= 0x64B && c <= 0x65F) || c == 0x670 || (c >= 0x6D6 && c <= 0x6DC) || (c >= 0x6DF && c <= 0x6E4) || (c >= 0xFC5E && c <= 0xFC63); }
	// Marks for a program laying text out, never drawn: joiners, and which way text runs
	bool IsUnseen(uint32_t c) { return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) || c == 0xFEFF; }
	bool IsJoinedForm(uint32_t c) { return (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC); }
	bool IsArabicDigit(uint32_t c) { return (c >= 0x660 && c <= 0x669) || (c >= 0x6F0 && c <= 0x6F9); }
	bool IsArabicLetter(uint32_t c) { return (c >= 0x620 && c <= 0x6D5 && !IsArabicDigit(c) && c != 0x66A && c != 0x66B && c != 0x66C && c != 0x6D4) || IsMark(c) || IsJoinedForm(c); }
	bool IsRtl(uint32_t c) { return (c >= 0x590 && c <= 0x8FF && !IsArabicDigit(c)) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC); }

	struct Forms { uint32_t alone = 0, end = 0, start = 0, middle = 0; };

	const std::map<uint32_t, Forms>& ArabicForms()
	{
		static const std::map<uint32_t, Forms> table = {
#define X(letter, alone, end, start, middle) { letter, { alone, end, start, middle } },
#define L(alef, alone, end)
#include "arabic_table.inc"
#undef X
#undef L
		};
		return table;
	}

	const std::map<uint32_t, Forms>& LamAlef()
	{
		static const std::map<uint32_t, Forms> table = {
#define X(letter, alone, end, start, middle)
#define L(alef, alone, end) { alef, { alone, end, 0, 0 } },
#include "arabic_table.inc"
#undef X
#undef L
		};
		return table;
	}

	std::vector<uint32_t> Letters(std::string_view text)
	{
		std::vector<uint32_t> out;
		out.reserve(text.size());
		for (size_t i = 0; i < text.size();)
			out.push_back(NextLetter(text, i));
		return out;
	}

	std::string Utf8(const std::vector<uint32_t>& letters)
	{
		std::string out;
		out.reserve(letters.size() * 3);
		for (const uint32_t c : letters)
			PutLetter(out, c);
		return out;
	}

	// A joined form's letters as they're typed
	const std::map<uint32_t, std::pair<uint32_t, uint32_t>>& Typed()
	{
		static const auto table = []
		{
			std::map<uint32_t, std::pair<uint32_t, uint32_t>> out;
			for (const auto& [letter, f] : ArabicForms())
				for (const uint32_t form : { f.alone, f.end, f.start, f.middle })
					if (form)
						out[form] = { letter, 0 };
			for (const auto& [alef, f] : LamAlef())
				out[f.alone] = out[f.end] = { 0x644, alef };
			return out;
		}();
		return table;
	}

	// One word's letters, as typed
	void JoinWord(const std::vector<uint32_t>& word, std::vector<uint32_t>& out)
	{
		const auto& forms = ArabicForms();
		constexpr uint32_t kTatweel = 0x640;
		const auto joinsOn = [&](uint32_t c) { const auto f = forms.find(c); return c == kTatweel || (f != forms.end() && f->second.start); };     // to the one after it
		const auto joinsBack = [&](uint32_t c) { const auto f = forms.find(c); return c == kTatweel || (f != forms.end() && f->second.end); };     // to the one before it
		bool open = false;   // the letter before this one joins on to it
		for (size_t i = 0; i < word.size(); ++i)
		{
			const uint32_t c = word[i];
			if (IsMark(c))
			{
				out.push_back(c);
				continue;
			}
			if (c == 0x644 && i + 1 < word.size())
			{
				const auto pair = LamAlef().find(word[i + 1]);
				if (pair != LamAlef().end())
				{
					out.push_back(open ? pair->second.end : pair->second.alone);
					open = false;
					++i;
					continue;
				}
			}
			size_t next = i + 1;
			while (next < word.size() && IsMark(word[next]))
				++next;
			const bool back = open && joinsBack(c), on = joinsOn(c) && next < word.size() && joinsBack(word[next]);
			const auto f = forms.find(c);
			uint32_t form = c;
			if (f != forms.end())
			{
				const uint32_t wanted = back && on ? f->second.middle : back ? f->second.end : on ? f->second.start : f->second.alone;
				form = wanted ? wanted : c;
			}
			out.push_back(form);
			open = on;
		}
	}

	uint32_t Mirrored(uint32_t c)
	{
		static const std::map<uint32_t, uint32_t> pairs = { { '(', ')' }, { ')', '(' }, { '[', ']' }, { ']', '[' }, { '{', '}' }, { '}', '{' }, { '<', '>' }, { '>', '<' }, { 0xAB, 0xBB }, { 0xBB, 0xAB } };
		const auto found = pairs.find(c);
		return found != pairs.end() ? found->second : c;
	}

	// ------------------------------------------------------------------------------------------
	// Windows' fonts
	// ------------------------------------------------------------------------------------------

	struct SystemFont
	{
		const wchar_t* file;
		float size;      // its body against our text's height, so the two look the same size side by side
		bool tried = false, ok = false;
		stbtt_fontinfo info{};
	};

	enum { kYaHei, kJhengHei, kYuMedium, kYuRegular, kMeiryo, kMsGothic, kMalgun, kTimes, kTahoma, kSegoe, kArial, kSymbol, kFontCount };
	SystemFont g_fonts[kFontCount] = {
		{ L"msyh.ttc", 0.81f }, { L"msjh.ttc", 0.81f }, { L"YuGothM.ttc", 0.82f }, { L"YuGothR.ttc", 0.82f }, { L"meiryo.ttc", 0.78f }, { L"msgothic.ttc", 0.84f },
		{ L"malgun.ttf", 0.82f }, { L"times.ttf", 0.98f }, { L"tahoma.ttf", 0.84f }, { L"segoeui.ttf", 0.8f }, { L"arial.ttf", 0.9f }, { L"seguisym.ttf", 0.74f } };
	std::mutex g_fontMutex;
	std::atomic<int> g_first{ kYaHei };   // whose Chinese characters
	std::string g_language;               // under g_metMutex

	bool Open(SystemFont& f)
	{
		if (f.tried)
			return f.ok;
		f.tried = true;
		wchar_t path[MAX_PATH] = L"";
		if (GetWindowsDirectoryW(path, MAX_PATH) == 0)
			return false;
		wcscat_s(path, L"\\Fonts\\");
		wcscat_s(path, f.file);
		const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
		if (file == INVALID_HANDLE_VALUE)
		{
			Log("letters: %ls isn't on this computer", f.file);
			return false;
		}
		// Mapped, not read: they're up to 20 MB, and only the letters used are ever touched
		const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
		CloseHandle(file);
		const auto* data = mapping ? static_cast<const unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) : nullptr;
		if (mapping)
			CloseHandle(mapping);
		const int offset = data ? stbtt_GetFontOffsetForIndex(data, 0) : -1;
		f.ok = offset >= 0 && stbtt_InitFont(&f.info, data, offset) != 0;
		Log("letters: %ls %s", f.file, f.ok ? "opened" : "can't be read");
		return f.ok;
	}

	SystemFont* FontWith(uint32_t c, int& glyph)
	{
		std::array<int, kFontCount + 1> order{};
		size_t n = 0;
		const auto add = [&](std::initializer_list<int> fonts) { for (const int f : fonts) if (n < order.size() && std::find(order.begin(), order.begin() + n, f) == order.begin() + n) order[n++] = f; };
		if (IsArabicLetter(c) || IsArabicDigit(c) || (c >= 0x590 && c <= 0x8FF))
			add({ kTimes, kTahoma, kSegoe, kArial });
		else if ((c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) || (c >= 0xAC00 && c <= 0xD7AF))
			add({ kMalgun });
		else if (c >= 0x3040 && c <= 0x30FF)
			add({ kYuMedium, kYuRegular, kMeiryo, kMsGothic });
		else if (c < 0x2E80)
			add({ kSegoe, kSymbol });
		add({ g_first.load() });
		if (g_first == kYuMedium)
			add({ kYuRegular, kMeiryo, kMsGothic });
		add({ kYaHei, kJhengHei, kYuMedium, kYuRegular, kMeiryo, kMsGothic, kMalgun, kSegoe, kTahoma, kArial, kSymbol, kTimes });
		for (size_t i = 0; i < n; ++i)
		{
			SystemFont& f = g_fonts[order[i]];
			if (Open(f) && (glyph = stbtt_FindGlyphIndex(&f.info, static_cast<int>(c))) != 0)
				return &f;
		}
		return nullptr;
	}

	std::mutex g_metMutex;
	std::set<uint32_t> g_met;
	std::atomic<size_t> g_metCount{ 0 };
}

uint32_t NextLetter(std::string_view s, size_t& i)
{
	const unsigned char c = static_cast<unsigned char>(s[i++]);
	uint32_t out = c;
	int more = 0;
	if (c >= 0xF0) { out = c & 0x07; more = 3; }
	else if (c >= 0xE0) { out = c & 0x0F; more = 2; }
	else if (c >= 0xC0) { out = c & 0x1F; more = 1; }
	for (; more > 0 && i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80; --more, ++i)
		out = (out << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);
	return more > 0 ? 0xFFFD : out;   // cut off in the middle
}

void PutLetter(std::string& out, uint32_t c)
{
	if (c < 0x80)
		out += static_cast<char>(c);
	else if (c < 0x800)
	{
		out += static_cast<char>(0xC0 | (c >> 6));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
	else if (c < 0x10000)
	{
		out += static_cast<char>(0xE0 | (c >> 12));
		out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
	else
	{
		out += static_cast<char>(0xF0 | (c >> 18));
		out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
		out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
		out += static_cast<char>(0x80 | (c & 0x3F));
	}
}

bool HasLetters(std::string_view text)
{
	for (size_t i = 0; i < text.size();)
	{
		if (static_cast<unsigned char>(text[i]) < 0xD4)   // everything below U+0500
		{
			++i;
			continue;
		}
		const uint32_t c = NextLetter(text, i);
		if (!Ours(c) && c != 0xFFFD)
			return true;
	}
	return false;
}

bool HasRtl(std::string_view text)
{
	for (size_t i = 0; i < text.size();)
	{
		if (static_cast<unsigned char>(text[i]) < 0xD6)
		{
			++i;
			continue;
		}
		if (IsRtl(NextLetter(text, i)))
			return true;
	}
	return false;
}

std::string LettersJoined(std::string_view text)
{
	if (!HasRtl(text))
		return std::string(text);
	const std::vector<uint32_t> in = Letters(text);
	std::vector<uint32_t> out;
	out.reserve(in.size());
	for (size_t i = 0; i < in.size();)
	{
		if (!IsArabicLetter(in[i]))
		{
			out.push_back(in[i++]);
			continue;
		}
		// The game's own text comes joined, but not all of each word: it's taken apart and joined again
		size_t end = i;
		std::vector<uint32_t> word;
		for (; end < in.size() && IsArabicLetter(in[end]); ++end)
		{
			const auto typed = Typed().find(in[end]);
			word.push_back(typed != Typed().end() ? typed->second.first : in[end]);
			if (typed != Typed().end() && typed->second.second)
				word.push_back(typed->second.second);
		}
		JoinWord(word, out);
		i = end;
	}
	return Utf8(out);
}

// Unicode's bidirectional rules, as far as a line of the window's text needs them: the line runs right to left, with
// each run of Latin words or of digits inside it left to right
std::string LettersDrawn(std::string_view line)
{
	if (!HasRtl(line))
		return std::string(line);
	const std::vector<uint32_t> c = Letters(LettersJoined(line));
	const size_t n = c.size();
	enum Kind : uint8_t { kRight, kLeft, kDigit, kSign, kOther };
	std::vector<Kind> kind(n);
	for (size_t i = 0; i < n; ++i)
	{
		const uint32_t x = c[i];
		if (IsRtl(x))
			kind[i] = kRight;
		else if ((x >= '0' && x <= '9') || IsArabicDigit(x))
			kind[i] = kDigit;
		else if (x == '.' || x == ',' || x == ':' || x == '/' || x == '+' || x == '-' || x == '%' || x == 0x66A || x == 0x66B || x == 0x66C)
			kind[i] = kSign;
		else if (x <= ' ' || x == 0xA0 || (x < 0xC0 && !((x >= 'A' && x <= 'Z') || (x >= 'a' && x <= 'z'))) || (x >= 0x2000 && x <= 0x2BFF) || (x >= 0x3000 && x <= 0x303F))
			kind[i] = kOther;
		else
			kind[i] = kLeft;
	}
	// A number keeps the signs inside it, and the one a percentage or a minus puts against it
	for (size_t i = 0; i < n; ++i)
		if (kind[i] == kSign)
		{
			const bool before = i > 0 && kind[i - 1] == kDigit, after = i + 1 < n && kind[i + 1] == kDigit;
			const bool against = c[i] == '%' || c[i] == '+' || c[i] == '-' || c[i] == 0x66A;
			kind[i] = (before && after) || (against && (before || after)) ? kDigit : kOther;
		}
	// Digits that follow Latin words belong to them, and what's between two pieces of Latin does too
	Kind last = kRight;
	for (size_t i = 0; i < n; ++i)
		if (kind[i] == kDigit && last == kLeft)
			kind[i] = kLeft;
		else if (kind[i] == kRight || kind[i] == kLeft)
			last = kind[i];
	for (size_t i = 0; i < n;)
	{
		if (kind[i] != kOther)
		{
			++i;
			continue;
		}
		size_t end = i;
		while (end < n && kind[end] == kOther)
			++end;
		const bool latin = i > 0 && end < n && kind[i - 1] == kLeft && kind[end] == kLeft;
		std::fill(kind.begin() + static_cast<ptrdiff_t>(i), kind.begin() + static_cast<ptrdiff_t>(end), latin ? kLeft : kRight);
		i = end;
	}
	std::vector<uint32_t> out;
	out.reserve(n);
	for (size_t end = n; end > 0;)
	{
		if (kind[end - 1] == kRight)
		{
			out.push_back(Mirrored(c[--end]));
			continue;
		}
		size_t from = end;
		while (from > 0 && kind[from - 1] == kind[end - 1])
			--from;
		out.insert(out.end(), c.begin() + static_cast<ptrdiff_t>(from), c.begin() + static_cast<ptrdiff_t>(end));
		end = from;
	}
	return Utf8(out);
}

std::vector<int> LettersWordOrder(const std::vector<std::string>& words)
{
	const auto latin = [&](int i)
	{
		if (HasRtl(words[i]))
			return false;
		return std::any_of(words[i].begin(), words[i].end(), [](char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); });
	};
	std::vector<int> order;
	for (int i = static_cast<int>(words.size()) - 1; i >= 0;)
	{
		int from = i;
		if (latin(i))
			while (from > 0 && latin(from - 1))
				--from;
		for (int w = from; w <= i; ++w)
			order.push_back(w);
		i = from - 1;
	}
	return order;
}

bool LettersBreak(uint32_t a, uint32_t b)
{
	// Chinese and Japanese break anywhere but before what ends a phrase and after what starts one. Korean and Arabic
	// break at their spaces, as our own letters do.
	const auto wide = [](uint32_t c) { return (c >= 0x2E80 && c <= 0x9FFF && !(c >= 0x3130 && c <= 0x318F)) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF01 && c <= 0xFF9F); };
	if (!wide(a) && !wide(b))
		return false;
	static const std::set<uint32_t> noStart = {
		'.', ',', '!', '?', ')', ']', '}', ':', ';', '%', ' ', '\n', 0x2019, 0x201D, 0x2026, 0x2014, 0x3001, 0x3002, 0x3005, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011, 0x3015, 0x3017, 0x301C, 0x301F,
		0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E, 0x309B, 0x309C, 0x309D, 0x309E,
		0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, 0x30F5, 0x30F6, 0x30FB, 0x30FC, 0x30FD, 0x30FE,
		0xFF01, 0xFF05, 0xFF09, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D, 0xFF5E, 0xFF60 };
	static const std::set<uint32_t> noEnd = { '(', '[', '{', 0x2018, 0x201C, 0x3008, 0x300A, 0x300C, 0x300E, 0x3010, 0x3014, 0x3016, 0x301D, 0xFF08, 0xFF3B, 0xFF5B, 0xFF5F };
	return noStart.count(b) == 0 && noEnd.count(a) == 0;
}

void LettersLanguage(const std::string& code)
{
	std::lock_guard<std::mutex> hold(g_metMutex);
	if (g_language == code)
		return;
	g_language = code;
	const int first = code == "zh" ? kJhengHei : code == "jp" ? kYuMedium : code == "kr" ? kMalgun : kYaHei;
	g_first = first;
}

bool LetterPicture(uint32_t c, float textPx, LetterShape& out, bool picture)
{
	out = LetterShape{};
	if (IsUnseen(c))
		return true;
	std::lock_guard<std::mutex> hold(g_fontMutex);
	int glyph = 0;
	SystemFont* f = FontWith(c, glyph);
	if (!f)
		return false;
	const float scale = stbtt_ScaleForMappingEmToPixels(&f->info, textPx * f->size);
	int advance = 0, bearing = 0;
	stbtt_GetGlyphHMetrics(&f->info, glyph, &advance, &bearing);
	out.advance = IsMark(c) ? 0.f : advance * scale;
	if (!picture)
		return true;
	if (unsigned char* bits = stbtt_GetGlyphBitmap(&f->info, scale, scale, glyph, &out.w, &out.h, &out.x0, &out.y0))
	{
		out.coverage.assign(bits, bits + static_cast<size_t>(out.w) * out.h);
		stbtt_FreeBitmap(bits, nullptr);
	}
	return true;
}

void LettersMeet(std::string_view text)
{
	if (!HasLetters(text))
		return;
	const std::vector<uint32_t> letters = Letters(LettersJoined(text));
	std::lock_guard<std::mutex> hold(g_metMutex);
	for (const uint32_t c : letters)
		if (!Ours(c) && c != 0xFFFD && c < 0x10000)
			g_met.insert(c);
	g_metCount = g_met.size();
}

std::shared_ptr<const LetterSheet> LettersSheet(float smallPx, float largePx)
{
	if (g_metCount == 0)
		return nullptr;
	static std::shared_ptr<const LetterSheet> sheet;   // all under g_metMutex
	static bool working = false;
	std::lock_guard<std::mutex> hold(g_metMutex);
	const bool same = sheet && sheet->smallPx == smallPx && sheet->largePx == largePx && sheet->language == g_language;
	if (!working && (!same || sheet->letters.size() != g_met.size()))
	{
		working = true;
		std::thread([smallPx, largePx]
		{
			// Text comes in pieces, a frame after one another: wait for the last, to make one sheet of it all
			for (size_t seen = 0; seen != g_metCount;)
			{
				seen = g_metCount;
				Sleep(120);
			}
			auto made = std::make_shared<LetterSheet>();
			std::set<uint32_t> wanted;
			{
				std::lock_guard<std::mutex> lock(g_metMutex);
				wanted = g_met;
				if (sheet && sheet->smallPx == smallPx && sheet->largePx == largePx && sheet->language == g_language)
					*made = *sheet;
				made->smallPx = smallPx;
				made->largePx = largePx;
				made->language = g_language;
			}
			int missing = 0;
			for (const uint32_t c : wanted)
			{
				const auto [entry, added] = made->letters.try_emplace(c);
				if (!added)
					continue;
				LetterSheet::Pair& p = entry->second;
				p.found = LetterPicture(c, smallPx, p.little) && LetterPicture(c, largePx, p.big);
				if (!p.found && missing++ < 5)
					Log("letters: no font has U+%04X", c);
			}
			Log("letters: %zu ready at %.0f and %.0f pixels", made->letters.size(), smallPx, largePx);
			std::lock_guard<std::mutex> lock(g_metMutex);
			sheet = std::move(made);
			working = false;
		}).detach();
	}
	return same ? sheet : nullptr;
}
