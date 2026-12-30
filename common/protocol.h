// SPDX-License-Identifier: MIT
//
// This file is under the MIT license, like examples/talk.py. The rest of the repository is under the GPL-3.0.
//
// MIT License
//
// Copyright (c) 2026 patodois
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once
// The link between a game and this program. Two local pipes: one there, one back. Explained in docs/PROTOCOL.md.
#include <cstdint>
#include <string>
#include <Windows.h>

namespace channel
{
	// Changes when an old side would stop understanding the other. A new kind of message, which the other side may ignore, does not change it.
	constexpr std::uint32_t VERSION = 1;

	enum Kind : std::uint32_t
	{
		kHello = 21,       // there, always the first: id = VERSION; text = who is calling; extra = key=value lines of what does not change until the game closes
		                 // back: id = VERSION of the program; extra = empty, or why it is not going to work
		kLine = 1,      // there: text = what the player said; extra = id of the character \n load \t session \t item of the memory \t when \n situation
		kForget = 2,    // there: another session, or another point of it, was loaded
		kPrepare = 3,    // there: text = id of the character the player is about to talk to; starts their voice while the player writes
		kPreferences = 4,    // there: text = key=value lines of what the player chose; valid until the next one
		kMicrophone = 5,  // there: id = number of the listening; text = 1 one line, 2 stays open, - and + cover and uncover the ears of the open one, 0 I am done, x closes; extra = names that may come up in the line, one per line (with 2, the first line says who can be called)
		kComment = 6, // there: text = what just happened \x1F the line the game would say; extra = size of the recording \n the recording (WAV), and the same as kLine
		kView = 7,      // there: what the character saw; text = "width height", extra = BGR with no padding (empty = it did not work)
		kSpeech = 11,      // back: text = subtitle; extra = whole WAV file, 16 bits, one channel (empty = subtitle only)
		kChunk = 22,    // back, in place of kSpeech, only if the game sent Voice.stream=1: extra = a piece of the voice (WAV); text = subtitle, only in the first; empty extra = the sentence is over
		kFinishAt = 12,       // back: the answer with this id is over
		kAction = 14,      // back: text = what the character decided to do, for example "do attack 3" or "feel nice"
		kNotice = 13,     // back: a short sentence for the corner of the screen
		kEngine = 23,     // back: text = "loading" when the voice engine starts to open, then "ready", or "off" if it did not open
		kDictation = 16,    // back: id = number of the listening; text = what the player said into the microphone; extra = why it did not work, if it did not
		kGesture = 17,     // back: before the line it belongs to; text = "look player", "emote scan high"; extra = at what point of the line, from 0 to 1
		kFailed = 18,    // back: the remark with this id is not coming; the game says its own
		kLook = 19,      // back: they want to see; text = "player", "ahead", "self" (themselves, from the front), "up", "down", "left", "right" or "behind"
		kLevelOf = 20,     // back: id = number of the listening; text = volume of the voice, from 0 to 100, ten times a second; "-" = stopped listening and is writing
		kMemory = 15,   // back: id = load (changes with every session loaded); text = id of the character; extra = number of the last item of their memory
		kMeasure = 24,  // there: how much of the context does this character use? extra = the same as kLine; answered with kUse, and nothing is sent to the model
		kUse = 25,      // back: id = load; text = id of the character; extra = tokens \t limit (0 = only the chosen size) \t 1 if the chosen size does not count \t 1 if measured, 0 if estimated
	};

	struct HeadOf
	{
		std::uint32_t mark{ 0x43414946 };  // FIAC
		std::uint32_t kind{ 0 };
		std::uint32_t id{ 0 };
		std::uint32_t textLength{ 0 };
		std::uint32_t extraLength{ 0 };
	};

	struct Packet
	{
		std::uint32_t kind{ 0 };
		std::uint32_t id{ 0 };
		std::string text;
		std::string extra;
	};

	constexpr std::uint32_t MAX_TEXT = 64 * 1024;
	constexpr std::uint32_t MAX_EXTRA = 16 * 1024 * 1024;

	inline std::wstring Name(std::uint32_t a_game, bool a_outbound)
	{
		return L"\\\\.\\pipe\\AICompanionFramework-" + std::to_wstring(a_game) + (a_outbound ? L"-in" : L"-out");
	}

	inline bool Everything(HANDLE a_h, void* a_p, std::size_t a_n, bool a_writeDown)
	{
		auto p = static_cast<char*>(a_p);
		while (a_n) {
			DWORD f = 0;
			const auto q = static_cast<DWORD>(a_n < 65536 ? a_n : 65536);
			if (!(a_writeDown ? WriteFile(a_h, p, q, &f, nullptr) : ReadFile(a_h, p, q, &f, nullptr)) || !f) {
				return false;
			}
			p += f;
			a_n -= f;
		}
		return true;
	}

	inline bool SendTo(HANDLE a_h, const Packet& a_q)
	{
		if (a_q.text.size() > MAX_TEXT || a_q.extra.size() > MAX_EXTRA) {
			return false;
		}
		HeadOf c;
		c.kind = a_q.kind;
		c.id = a_q.id;
		c.textLength = static_cast<std::uint32_t>(a_q.text.size());
		c.extraLength = static_cast<std::uint32_t>(a_q.extra.size());
		std::string b(reinterpret_cast<const char*>(&c), sizeof(c));
		b += a_q.text;
		b += a_q.extra;
		return Everything(a_h, b.data(), b.size(), true);
	}

	inline bool Receive(HANDLE a_h, Packet& a_q)
	{
		HeadOf c;
		if (!Everything(a_h, &c, sizeof(c), false) || c.mark != HeadOf{}.mark || c.textLength > MAX_TEXT || c.extraLength > MAX_EXTRA) {
			return false;
		}
		a_q.kind = c.kind;
		a_q.id = c.id;
		a_q.text.resize(c.textLength);
		a_q.extra.resize(c.extraLength);
		return Everything(a_h, a_q.text.data(), c.textLength, false) && Everything(a_h, a_q.extra.data(), c.extraLength, false);
	}
}
