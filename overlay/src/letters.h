#pragma once
// The letters the window's own fonts don't have (Arabic, Chinese, Japanese, Korean...): taken from the fonts that come
// with Windows, with Arabic's letters joined, its lines put right to left, and the places a line of each may break.
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// Whether a text has a letter our own fonts don't cover. Text without one goes nowhere near the rest of this.
bool HasLetters(std::string_view text);
bool HasRtl(std::string_view text);

// The next character of UTF-8 text, moving i past it
uint32_t NextLetter(std::string_view text, size_t& i);
void PutLetter(std::string& out, uint32_t c);

// Arabic with its letters joined, still in reading order. Joined already (as most of
// the game's own is) comes out the same, and what isn't Arabic is left as it is.
std::string LettersJoined(std::string_view text);
// One line, joined, in the order it's drawn from left to right
std::string LettersDrawn(std::string_view line);
// The order the words of a right to left line are drawn in, from the left
std::vector<int> LettersWordOrder(const std::vector<std::string>& words);
// Whether a line may break between these two, where there's no space
bool LettersBreak(uint32_t before, uint32_t after);

// The game's language (cn, zh, jp, kr, ar...): the same Chinese character is written differently in each
void LettersLanguage(const std::string& code);

struct LetterShape
{
	int w = 0, h = 0, x0 = 0, y0 = 0;   // the picture, from the pen on the baseline
	float advance = 0.f;
	std::vector<uint8_t> coverage;
};
// A letter from Windows' fonts, sized to stand beside our fonts' text of this height. False if no font has it.
bool LetterPicture(uint32_t c, float textPx, LetterShape& out, bool picture = true);

// Every letter met that our fonts lack, as joined: what the window's font picture needs in it
void LettersMeet(std::string_view text);

// Pictures of all of them, at two heights: for small text, and for headings. Made on a thread of their own, so this is
// the newest there is, or nothing yet. A letter in none of Windows' fonts has no picture, with a width of nothing.
struct LetterSheet
{
	float smallPx = 0.f, largePx = 0.f;
	std::string language;
	struct Pair { bool found = false; LetterShape little, big; };
	std::map<uint32_t, Pair> letters;
};
std::shared_ptr<const LetterSheet> LettersSheet(float smallPx, float largePx);
