# The voice and the ears: which models, and how to change them

This repository holds no model. Both are optional: without a voice the character speaks in subtitles, and without speech recognition the player types.

Everything goes in the `engine` folder, inside the player's folder. That is `%LOCALAPPDATA%\AICompanionFramework`, unless the game chose another one: see `/data` in [PROTOCOL.md](PROTOCOL.md).

    engine\audiocpp_server.exe     the engine, with the other files of its zip beside it
    engine\voice.gguf              the voice
    engine\speech\                 speech recognition, one or more .gguf files

A game can also bring the engine and the voice, in a folder `engine` beside the program or in the one it names with `/engine`. What is in the player's folder is used first.

## The engine

Download [audio.cpp](https://github.com/0xShug0/audio.cpp/releases) for Windows. The `vulkan` zip works on AMD, NVIDIA and Intel cards. Unzip all of it into `engine`.

## The voice

**The approved model**, the one this program was tuned and tested with:

| | |
|---|---|
| Model | [Audio8 TTS Realistic 0.6B](https://huggingface.co/audio-cpp/Audio8-TTS-Realistic-0.6b-GGUF), made by [Edge0](https://huggingface.co/Edge0/Audio8-TTS-Realistic-0.6b) |
| File | [`audio8-tts-realistic-0.6b-bf16.gguf`](https://huggingface.co/audio-cpp/Audio8-TTS-Realistic-0.6b-GGUF/blob/main/audio8-tts-realistic-0.6b-bf16.gguf), 1.9 GB |
| License | Apache 2.0 |
| SHA-256 | `77b1025faec0ef371d2c332f25bf1df5fae9f5c51f3b342f99cdf197e71a1394` |
| Engine | [audio.cpp 0.9.9](https://github.com/0xShug0/audio.cpp/releases/tag/v0.9.9), the Windows `vulkan` zip |

Download the file and rename it to `voice.gguf`. It was only tested in English. It copies the recordings in the character's voice folder, and nothing is uploaded.

**To use another one**, write it in `settings.ini`, in the player's folder:

    [Voice]
    model=C:\path\to\another-voice.gguf
    family=longcat_audiodit2

`family` is the name audio.cpp gives to that kind of model: the name of its file in `engine\model_specs`, without `.json`. The model has to be able to clone a voice from a recording. Only Audio8 uses several recordings of the same feeling and speaks while it is still generating. Others use one recording and are heard when the sentence is ready.

`audio8_tts` and `longcat_audiodit2` have been tried here. Others may work.

## Speech recognition

Put one or both of these in `engine\speech`, without changing the start of the name:

| File | Size | Languages | License | `Microphone.engine` |
|---|---|---|---|---|
| [`fluid-speech-pro-q8_0.gguf`](https://huggingface.co/Etherll/Fluid-Speech-Pro-GGUF) | 0.9 GB | English, Portuguese, Spanish, French, German, Italian, Polish, Russian | CC BY 4.0 | `fluid_speech` |
| [`cohere-transcribe-2.0-nano-q8_0.gguf`](https://huggingface.co/audio-cpp/audio.cpp-gguf/tree/main) | 0.5 GB | English, Portuguese, Spanish, French, German, Italian, Polish, Chinese, Japanese, Korean | Apache 2.0 | `cohere_asr2` |

The game can send the names of its world with each recording. Words that come out a letter or two away from one of them are corrected. Cohere Transcribe also gets the list before it listens, which only newer versions of audio.cpp use.

**To change between them**, the game sends `Microphone.engine`. `best` takes the first of the table that is in the folder and knows the player's language. `windows` uses the one that comes with Windows, which makes far more mistakes.

**To give speech recognition an engine of its own**, put another `audiocpp_server.exe`, with its files, in `engine\speech`, or write its path in `settings.ini`, under `[Microphone]`, as `runtime=`. The voice keeps the one it has.

**To use any other model of audio.cpp**, write it in `settings.ini`. It is used instead of the others, whatever the game asked for:

    [Microphone]
    model=C:\path\to\another-model.gguf
    family=granite5asr

Then open the microphone window and press **Test**. It shows what was understood, and says so when the model did not start: the `family` is probably wrong, or your audio.cpp is older than the model.

## The tone of the voice

Optional: a second model that hears whispering, laughter, shouting, sighs and moods. It goes in `engine\speech` with a name that starts with `kitten-asr-small`, and `Microphone.tone` turns it on.

| | |
|---|---|
| Model | [Kitten ASR Small Enhanced](https://huggingface.co/KittenML/kitten-asr-small-enhanced), Apache 2.0 |
| Family in audio.cpp | `qwen3_asr` |
| Tested with | audio.cpp 0.9.9 and 0.9.10 |

There is no ready-made file. To convert it, with `audiocpp_gguf.exe` from the audio.cpp 0.9.10 zip:

1. Download the whole model into a folder, here `kitten`.
2. In its `config.json`, change `kitten_asr` to `qwen3_asr` and `KittenASR` to `Qwen3ASR`.
3. In the folder of audio.cpp, run:

       audiocpp_gguf.exe --input kitten\model.safetensors --root kitten --family qwen3_asr --model-spec model_specs\qwen3_asr.json --type q8_0 --output kitten-asr-small-q8_0.gguf

## If it does not work

`AICompanionFramework-program.log` says which file is missing, or that the engine closed. Take the lines out of `settings.ini` to go back to the usual models. The game has to be started again after a change.
