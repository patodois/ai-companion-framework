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
| File | [`audio8-tts-realistic-0.6b-q8_0.gguf`](https://huggingface.co/audio-cpp/Audio8-TTS-Realistic-0.6b-GGUF/blob/main/audio8-tts-realistic-0.6b-q8_0.gguf), 1.4 GB |
| License | Apache 2.0 |
| SHA-256 | `e8a2402b50341b12316f94e78afd8b69d38010c5d3ba3878d64ca8f9ea90a930` |
| Engine | [audio.cpp 0.9.9](https://github.com/0xShug0/audio.cpp/releases/tag/v0.9.9), the Windows `vulkan` zip |

Download the file and rename it to `voice.gguf`. It speaks English best. It copies the recordings in the character's voice folder, and nothing is uploaded.

**To use another one**, write it in `settings.ini`, in the player's folder:

    [Voice]
    model=C:\path\to\another-voice.gguf
    family=longcat_audiodit2

`family` is the name audio.cpp gives to that kind of model: the name of its file in `engine\model_specs`, without `.json`. The model has to be able to clone a voice from a recording. Only Audio8 uses several recordings of the same feeling and speaks while it is still generating. Others use one recording and are heard when the sentence is ready.

`audio8_tts` and `longcat_audiodit2` have been tried here. Others may work.

## Speech recognition

Put one or more of these in `engine\speech`, without changing the start of the name. All are on [this page](https://huggingface.co/audio-cpp/audio.cpp-gguf/tree/main):

| File | Size | Languages | License | `Microphone.engine` |
|---|---|---|---|---|
| `cohere-transcribe-2.0-nano-q8_0.gguf` | 0.5 GB | English, Portuguese, Spanish, French, German, Italian, Polish, Chinese, Japanese, Korean | Apache 2.0 | `cohere_asr2` |
| `parakeet-tdt-0.6b-v3-q8_0.gguf` | 0.9 GB | English, Portuguese, Spanish, French, German, Italian, Polish, Russian | CC BY 4.0 | `parakeet_tdt` |
| `moonshine-streaming-small-q8_0.gguf` | 0.3 GB | English | MIT | `moonshine_asr` |

The game can send the names of its world with each recording. Words that come out a letter or two away from one of them are corrected. Cohere Transcribe also gets the list before it listens, which only newer versions of audio.cpp use.

**To change between them**, the game sends `Microphone.engine`. `best` takes the first of the table that is in the folder and knows the player's language. `windows` uses the one that comes with Windows, which makes far more mistakes.

**To give speech recognition an engine of its own**, put another `audiocpp_server.exe`, with its files, in `engine\speech`, or write its path in `settings.ini`, under `[Microphone]`, as `runtime=`. The voice keeps the one it has.

**To use any other model of audio.cpp**, write it in `settings.ini`. It is used instead of the others, whatever the game asked for:

    [Microphone]
    model=C:\path\to\another-model.gguf
    family=granite5asr

Then open the microphone window and press **Test**. It shows what was understood, and says so when the model did not start: the `family` is probably wrong, or your audio.cpp is older than the model.

## If it does not work

`AICompanionFramework-program.log` says which file is missing, or that the engine closed. Take the lines out of `settings.ini` to go back to the usual models. The game has to be started again after a change.
