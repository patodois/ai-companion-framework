// The microphone section: choose, test, see the volume live, read the text understood and hear the sound back. Included inside window.h.
// The microphone only opens with the Test button, and closes by itself. The sound stays in memory until the window closes or another test starts.
	std::vector<dictation::Input> g_inputs;
	std::shared_ptr<std::atomic<bool>> g_testing;  // null = stopped
	std::atomic<int> g_test{ 0 };                  // what arrives from an old test does not count
	std::string g_testSound;                       // WAV, to play back
	struct Result
	{
		int test;
		std::string sound;
		std::wstring stateOf, text;
	};

	void TryMicrophone(HWND a_w, int a_isThere, std::shared_ptr<std::atomic<bool>> a_holding, UINT a_input)
	{
		const auto r = new Result{ a_isThere, {}, {}, {} };
		const auto language = dictation::Brief(U8(IniValue(L"Model", L"language", L"")));
		const auto scribe = WhichScribe(language);
		std::thread warm([scribe] {
			if (!scribe.model.empty()) {
				StartScribe(scribe);
			}
		});
		WarmTone();
		auto like = ListenSettings();
		like.silence = like.silence > 0 ? like.silence : 1.5F;  // there is no button to hold here
		dictation::Voice voice(like.sensitivity);
		bool has = false;
		const auto proof = TestRecording();
		const auto sound = dictation::Record(*a_holding, has, like, voice, [&](int a_n) { PostMessageW(a_w, WM_MIC_LEVEL, a_isThere, a_n); }, a_input, proof ? &proof->samples : nullptr);
		PostMessageW(a_w, WM_MIC_LEVEL, a_isThere, -1);
		int peak = 0;
		std::size_t cutOffs = 0;
		for (const auto a : sound) {
			const int f = std::abs(static_cast<int>(a));
			peak = std::max(peak, f);
			cutOffs += f >= 32700;
		}
		if (!has) {
			r->stateOf = L"This microphone did not open. Windows may be blocking it: see Settings, Privacy, Microphone.";
		} else {
			r->stateOf = dictation::Volume(peak, cutOffs);
			if (peak >= 200 && !voice.Spoke()) {
				r->stateOf = L"I heard sound but no voice. Speak louder, or raise the sensitivity in the menu.";
			} else if (peak >= 200) {
				const auto speech = voice.Cut(sound);
				util::Wav w;
				w.rate = dictation::RATE;
				w.samples = speech;
				r->sound = util::MakeWav(w);
				warm.join();
				std::string text, errorText;
				WriteDown(scribe, speech, language, {}, text, errorText);
				if (!scribe.model.empty() && !StartScribe(scribe)) {
					r->stateOf += L" Your speech model did not start, so Windows wrote this down.";
				}
				if (const auto t = WhichTone(); !t.model.empty()) {
					StartTone(t);  // here it may take its time
				}
				const auto tone = ToneOf(voice.Cut(sound, dictation::EARLY), text);
				r->text = !text.empty() ? L"\u201C" + W(text) + L"\u201D" + (tone.empty() ? L"" : L" [" + W(tone) + L"]") : W(errorText.empty() ? "No words were understood." : errorText);
			}
		}
		if (warm.joinable()) {
			warm.join();
		}
		if (!PostMessageW(a_w, WM_HEARD, 0, reinterpret_cast<LPARAM>(r))) {
			delete r;
		}
	}

	void ForTesting(bool a_forget)
	{
		if (g_testing) {
			*g_testing = false;
		}
		if (a_forget) {
			++g_test;
			g_testing.reset();
			SendMessageW(g_barLevel, PBM_SETPOS, 0, 0);
			SetWindowTextW(g_part[kMicrophone].one, L"Test");
			TurnOn(g_part[kMicrophone].one, true);
		}
	}

	void MicrophoneNow()
	{
		const auto& p = g_part[kMicrophone];
		g_inputs = dictation::Inputs();
		SendMessageW(p.field, CB_RESETCONTENT, 0, 0);
		SendMessageW(p.field, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Windows default"));
		int isThere = 0;
		const auto saved = IniValue(L"Microphone", L"input", L"");
		for (std::size_t i = 0; i < g_inputs.size(); ++i) {
			SendMessageW(p.field, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(g_inputs[i].name.c_str()));
			isThere = !saved.empty() && g_inputs[i].id == saved ? static_cast<int>(i) + 1 : isThere;
		}
		SendMessageW(p.field, CB_SETCURSEL, static_cast<WPARAM>(isThere), 0);
		WriteDown(g_iHeard, L"");
		TurnOn(p.one, !g_inputs.empty());
		TurnOn(p.two, !g_testSound.empty());
		Say(kMicrophone, g_inputs.empty() ? L"Windows found no microphone. Connect one and open this window again." : !saved.empty() && !isThere ? L"The microphone you chose is not connected, so the game uses the Windows default." : L"Press Test and say a sentence.");
	}

	void PressMicrophone(HWND a_w, int a_n, int a_notice)
	{
		const auto& p = g_part[kMicrophone];
		const auto i = SendMessageW(p.field, CB_GETCURSEL, 0, 0);
		const auto* which = i > 0 && static_cast<std::size_t>(i) <= g_inputs.size() ? &g_inputs[static_cast<std::size_t>(i) - 1] : nullptr;
		if (a_n == FIELD && a_notice == CBN_SELCHANGE) {
			ForTesting(true);
			const bool ok = WritePrivateProfileStringW(L"Microphone", L"input", which ? which->id.c_str() : nullptr, (g_personal / "settings.ini").c_str());
			Say(kMicrophone, ok ? L"Saved. The game uses it from now on. Press Test to try it." : L"I could not save this choice.");
			WriteDown(g_iHeard, L"");
		} else if (a_n == ONE) {
			if (g_testing) {  // I am done
				ForTesting(false);
				TurnOn(p.one, false);
				return;
			}
			PlaySoundW(nullptr, nullptr, 0);
			g_testing = std::make_shared<std::atomic<bool>>(true);
			SetWindowTextW(p.one, L"Stop");
			TurnOn(p.two, false);
			WriteDown(g_iHeard, L"");
			Say(kMicrophone, L"Listening. Say a sentence, then stay quiet.");
			std::thread(TryMicrophone, a_w, ++g_test, g_testing, which ? which->number : WAVE_MAPPER).detach();
		} else if (a_n == TWO && !g_testSound.empty()) {
			PlaySoundA(g_testSound.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
		} else if (a_n == THREE) {
			ShellExecuteW(nullptr, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
		}
	}

	void MicrophoneLevel(int a_test, int a_n)
	{
		if (a_test != g_test) {
			return;
		}
		SendMessageW(g_barLevel, PBM_SETPOS, static_cast<WPARAM>(std::max(a_n, 0)), 0);
		if (a_n < 0) {
			TurnOn(g_part[kMicrophone].one, false);
			Say(kMicrophone, L"Writing down what you said...");
		}
	}

	void HeardThis(std::unique_ptr<Result> a_r)
	{
		if (a_r->test != g_test) {
			return;
		}
		ForTesting(true);
		PlaySoundW(nullptr, nullptr, 0);  // never replaces the sound while it plays
		g_testSound = std::move(a_r->sound);
		TurnOn(g_part[kMicrophone].two, !g_testSound.empty());
		Say(kMicrophone, a_r->stateOf);
		WriteDown(g_iHeard, a_r->text.c_str());
	}
