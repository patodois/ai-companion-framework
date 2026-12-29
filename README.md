# AI Companion Framework

**Give the characters of a game a mind, a voice and a memory.**

This is a program that runs quietly beside a game. The game tells it what is going on and what the player said. It answers with what the character says and does.

It belongs to no game in particular. Any game or mod can use it.

> **Still in development.** Windows only. If you just want to play, you do not need this page: a mod that uses the framework already brings it along.

## What it gives a character

- **Conversation.** The player says anything, in any language, and the character answers in their own way, sentence by sentence, without a long wait.
- **Memory.** Each playthrough has its own. Older talks become short notes, and going back to an older save takes the character back to what they knew then.
- **A voice.** Optional, and made on the player's PC from recordings that are already there. None are included.
- **Ears.** Optional. The player can speak instead of typing. The sound stays on the PC and is never saved.
- **Eyes.** When a question needs it, the character asks the game for one small picture and answers from what it shows.
- **Hands.** The character can choose from the actions, feelings and gestures the game offers. The game always has the last word.

## Which AI it uses

The player chooses:

- **Online, with a key:** DeepSeek, OpenRouter, OpenAI or Claude, paid from the player's own account there.
- **Online, with a plan:** the ChatGPT plan the player already has. They sign in on OpenAI's own page.
- **On the PC:** Ollama or LM Studio, with no key.
- **Any other** service that speaks the OpenAI chat, OpenAI Responses or Anthropic Messages format.

## What happens to the player's data

- An online model receives the player's words, the scene as the game described it, and the character's notes. With a model on the PC, nothing leaves it.
- A picture is sent only when the character looks, and the game can turn that off.
- The key stays in the Windows Credential Manager. The ChatGPT connection stays in one file, encrypted for the player's Windows user. Neither ever goes into a log.
- There is one window for the key, the plan and the microphone. The game opens it at the right section, and can give it its own colours.
- Memories, voices and recordings stay on the PC, in files the player can open and delete.
- There are limits per minute and per session, and a record of what each request used, without a word of the talks.

## See it work

You need Windows, Python 3, the free Visual Studio 2022 Build Tools, and a model in Ollama. In this folder, from the *x64 Native Tools Command Prompt for VS 2022*:

    build.bat
    python examples/talk.py http://127.0.0.1:11434/v1/chat/completions <model name>

You will be talking in text to Ana, who keeps a lighthouse. That example is a whole game in one short file, and a good place to start your own.

---

## For developers

- **Using it in your game or mod:** the game starts the program and talks to it over two Windows pipes. [docs/PROTOCOL.md](docs/PROTOCOL.md) has every message and setting, and [`examples/talk.py`](examples/talk.py) is the smallest working use. A game sends a hello with its own name, actions and feelings, then one message per line the player says.
- **Building:** [docs/BUILDING.md](docs/BUILDING.md). No library has to be downloaded.
- **Coding agents:** start with [AGENTS.md](AGENTS.md).
- **Voice and speech recognition:** the player downloads [audio.cpp](https://github.com/0xShug0/audio.cpp) and its models, each under its own license. [docs/MODELS.md](docs/MODELS.md) says which files, where they go, and how to use a different voice or speech model.
- **Cost record:** `AICompanionFramework-calls.csv` gets one line per request: when, what kind, tokens and price.

## License

Copyright (C) 2026 patodois. Free software under the [GNU General Public License, version 3](LICENSE), with an [additional permission](EXCEPTIONS.md) to be combined with a game and its mods. It comes with no warranty.

Two files are different: [`common/protocol.h`](common/protocol.h), the link itself, and [`examples/talk.py`](examples/talk.py), the small example, are under the [MIT license](EXCEPTIONS.md#two-files-under-the-mit-license), so you can copy them into your own game or mod without the GPL reaching your code.

A program that only starts this one and talks to it over the link is a separate program, and in general keeps its own license. A program that compiles any other code from this repository into itself is a combined work and has to follow the GPL.
