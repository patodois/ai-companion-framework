# AI Companion Framework

![AI Companion Framework](docs/cover.jpg)

**Give the characters of a game a mind, a voice and a memory.**

This is a program that runs quietly beside a game. The game tells it what is going on and what the player said. It answers with what the character says and does.

It belongs to no game in particular. Any game or mod can use it.

> **Still in development.** It works, but it is not finished, and things may change from one day to the next. There is no download yet: [build it](docs/BUILDING.md), it takes one command.

| You are | You need |
|---|---|
| **A player** | Nothing from here. A mod that uses the framework already brings it along |
| **Making a game or a mod** | This program, and [the smallest example](#see-it-work) to start from |

## What it gives a character

| | |
|---|---|
| **Conversation** | The player says anything, in any language, and the character answers in their own way, without a long wait |
| **Memory** | One for each playthrough. Going back to an older save takes the character back to what they knew then |
| **A voice** | Optional. Made on the player's PC from recordings that are already there. None are included |
| **Ears** | Optional. The player can speak instead of typing. The sound stays on the PC and is never saved |
| **Eyes** | When a question needs it, the character asks the game for one small picture and answers from what it shows |
| **Hands** | The character chooses from the actions, feelings and gestures the game offers. The game has the last word |

## How quick it is

Times we measured, with the game open:

| What | On | Time |
|---|---|---|
| **Understanding the player**, a sentence of 2.9 seconds | Core i5-13400F | **0.2 seconds** |
| **First word of the answer** | DeepSeek, online | **0.6 to 0.8 seconds** |
| **Voice**, 4.8 seconds of speech | Radeon RX 6700 XT | **4.2 seconds** |

The voice starts to play while the rest of the line is still being made, so nobody waits for the whole of it.

## Which AI it uses

The player chooses:

| | |
|---|---|
| **Online, with a key** | DeepSeek, OpenRouter, OpenAI or Claude, paid from the player's own account there |
| **Online, with a plan** | The ChatGPT plan the player already has. A Fiandra account will be another way in, but it is not open yet |
| **On the PC** | Ollama or LM Studio, with no key |
| **Any other** | A service that speaks the OpenAI chat, OpenAI Responses or Anthropic Messages format |

The player connects it in one window, which takes the name and the color of your game:

| AI service | Microphone |
|---|---|
| ![The AI service tab](docs/window-service.png) | ![The microphone tab](docs/window-microphone.png) |

## What happens to the player's data

| | |
|---|---|
| **An online model receives** | The player's words, the scene as the game described it, and the character's notes |
| **With a model on the PC** | Nothing leaves it |
| **Pictures** | Sent only when the character looks, and the game can turn that off |
| **The key and the sign-ins** | Protected by Windows, for that player only. Never in a log |
| **Memories and voices** | On the PC, in files the player can open and delete |
| **Spending** | Limits per minute and per session, and a record of what each request used, without a word of the talks |

## See it work

| What you need | |
|---|---|
| **Windows** | 10 or 11, 64 bits |
| **To build it** | The free Visual Studio 2022 Build Tools |
| **To run the example** | Python 3, and a model in Ollama |

In this folder, from the *x64 Native Tools Command Prompt for VS 2022*:

    build.bat
    python examples/talk.py http://127.0.0.1:11434/v1/chat/completions <model name>

You will be talking in text to Ana, who keeps a lighthouse. That example is a whole game in one short file, and a good place to start your own.

---

## For developers

| | |
|---|---|
| **Using it in your game or mod** | The game starts the program and talks to it over two Windows pipes: [docs/PROTOCOL.md](docs/PROTOCOL.md) has every message and setting |
| **The smallest example** | [`examples/talk.py`](examples/talk.py) |
| **Building** | [docs/BUILDING.md](docs/BUILDING.md). No library has to be downloaded |
| **Coding agents** | [AGENTS.md](AGENTS.md) |
| **Voice and speech recognition** | [docs/MODELS.md](docs/MODELS.md): which files, where they go, and how to change the models |
| **Cost record** | `AICompanionFramework-calls.csv`, one line per request: when, what kind, tokens and price |

## License

Copyright (C) 2026 patodois. Free software under the [GNU General Public License, version 3](LICENSE), with an [additional permission](EXCEPTIONS.md) to be combined with a game and its mods. It comes with no warranty.

Two files are different: [`common/protocol.h`](common/protocol.h), the link itself, and [`examples/talk.py`](examples/talk.py), the small example, are under the [MIT license](EXCEPTIONS.md#two-files-under-the-mit-license), so you can copy them into your own game or mod without the GPL reaching your code.

A program that only starts this one and talks to it over the link is a separate program, and in general keeps its own license. A program that compiles any other code from this repository into itself is a combined work and has to follow the GPL.
