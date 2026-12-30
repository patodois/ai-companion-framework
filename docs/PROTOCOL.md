# The link between a game and the framework

Everything the framework knows about a game arrives through this link. Any program that can open a named pipe can use it, in any language. This page is version **1**.

You do not have to use code from this repository to speak it. `common/protocol.h` is the same thing in C++, and `examples/talk.py` in Python.

## Starting

The game starts the program and keeps it open while it runs:

    AICompanionFramework.exe /run <pid> /data <folder> /logs <folder> /characters <folder> /engine <folder>

| Argument | What it is | If left out |
|---|---|---|
| `/run` | The process id of the game. The program closes when that process ends. | required |
| `/data` | The player's folder: `memory`, `voices`, `engine` and `settings.ini`. | `%LOCALAPPDATA%\AICompanionFramework` |
| `/logs` | Where the log and the cost record go. | the data folder |
| `/characters` | One folder per character, each with a `profile.txt`. | `characters` beside the program |
| `/engine` | The voice engine and the voice the game brought: `audiocpp_server.exe` and `voice.gguf`. Files in the player's own `engine` folder are used first. `/window` takes it too. | `engine` beside the program |

`AICompanionFramework.exe /window <section> /data <folder> /settings "<setting=value, one per line>"` opens the window of the program at one section. If it is already open, it only changes section, so there is never a second one.

| Section | What it is for |
|---|---|
| `key` | First on the page of the AI services. Saving and testing the key of the service in `Model.url`. It goes to the Windows Credential Manager. It never travels over this link, and the game never sees it. |
| `plan` | On the same page, below the key. Signing in with a ChatGPT plan, seeing its usage, signing out. |
| `account` | On the same page, below the plan. Signing in with an account by confirming a code on the page of the service, seeing how many replies are left, disconnecting. Only when `Account.url` is not empty. |
| `microphone` | Picking the microphone and testing it: the volume as they speak, what was understood, and the sound played back. The sound stays in memory. |
| `service` | The page of the AI services, at the one that the settings need: `plan` when `Model.kind` is `chatgpt`, `account` when it is `account`, else `key`. |

Send the `Model.*` and `Microphone.*` settings, so the window talks about the same service and hears as the game does. These change how it looks:

| Key | Default | What it does |
|---|---|---|
| `Window.title` | `AI Companion Framework` | The name of your mod. |
| `Window.color` | teal | Red, green and blue, as in `18,255,21`. |

The program opens two pipes. The game connects to both, `in` first:

    \\.\pipe\AICompanionFramework-<pid>-in      game to framework
    \\.\pipe\AICompanionFramework-<pid>-out     framework to game

They are local: another computer cannot connect.

## Messages

Every message is five little-endian 32-bit numbers, then two blocks of bytes:

| Number | Meaning |
|---|---|
| mark | always `0x43414946` |
| type | see below |
| id | which line it belongs to |
| text size | up to 64 KB |
| extra size | up to 16 MB |

Then `text` and `extra`, with exactly those sizes. Text is UTF-8. Ignore a type you do not know: new types may appear without a new version.

The game chooses the `id` of each line and never repeats one while it runs. A new line cancels the one before it. Throw away anything that comes back with an older id.

## Hello, and the version

The first message must be type 21, with the version in `id`:

| Field | From the game | From the framework |
|---|---|---|
| id | `1` | the version of the framework |
| text | the name of your program, for the log | `AI Companion Framework` |
| extra | what never changes while the game runs, as `key=value` lines | empty, or why it will not work |

If the versions differ, or the first message is something else, the framework answers with the reason in `extra` and closes. The version changes only when an older side would misunderstand a newer one.

Keys for this message. All are optional, and without them the framework speaks of "a game" and nothing more:

| Key | What it is |
|---|---|
| `World.name` | The name of the game, as in "the world of the game *name*". |
| `World.feelings` | What `<feel:X>` accepts, such as `nice, mean`. Without it, the model is not told of `<feel>`. |
| `World.languageNote` | One sentence added when the character does not speak English. |
| `World.pictureNote` | What a picture of your game does not show well, so the model does not misread it. |
| `World.nobodyKnows` | What nobody in the world of your game knows, as a rule for the character, in one line. Say that the thing is unknown, never the answer. |
| `World.memoryExample` | One example for the memory notes: `fact \|\| the words that prove it` (without the backslashes). |
| `Words.<language>` | Common words of a language, separated by spaces, used to tell which language a short line is in. One line per language, in order of preference. If you send any, they replace the framework's own small lists. |

## From the game

| Type | Name | text | extra |
|---|---|---|---|
| 4 | Settings | `key=value` lines; each message replaces the last one | |
| 3 | Prepare | the character the player is about to talk to; starts the voice | `0` = the game keeps running, anything else = it is paused, so there is time to prepare more recordings |
| 1 | Line | what the player said | see *A line* |
| 6 | Remark | what just happened, then byte `1F`, then the line your game would have said (may be empty) | the size of the recording, a line break, the recording as WAV (size `0` for none), then the same as a line |
| 7 | Picture | `width height` | the pixels, blue, green, red, from the top, without padding; empty = no picture |
| 24 | Measure | | the first two lines of *A line*: how much of the context this character uses. Answered with Context use; nothing goes to the model |
| 2 | Forget | | the player loaded another save: stop what is going on |
| 5 | Microphone | `1` record one line, `0` done speaking, `x` cancel; `2` stay open and send every line heard, `-` cover the ears, `+` uncover them; `id` is the number of this recording | names that may be spoken, one per line, so a misheard one is written right. First who is being talked to, then whoever is near, then an empty line and all the others: the closer, the easier a word becomes that name. `Name = word, two words` lists what must never become it; rarely needed. With `2`, the first line says who can be called, as in `Ann, Old Bob`, and lines that name nobody come back as an empty Dictation. An empty first line sends everything, and the names start on the second |

### A line

    <character>
    <load>\t<playthrough>\t<memory item>\t<when>
    \x01<something heard since the last line>
    \x01<another one>
    <the situation>

- `character`: the name of its folder. Only `a-z`, `0-9`, `-` and `_`, up to 40.
- `load`: a number that changes each time the player loads a save.
- `playthrough`: a name for this playthrough, with the same letters. Memory is kept apart by it.
- `memory item`: the last number received in a Memory message for this character, or `0`. Keep it in the save: that is how an older save goes back to what the character knew then.
- `when`: date and place, as the character would put it in their notes.
- Lines that start with byte `01`: what was said (`Name: words`) or happened (in parentheses) near the character.
- Everything else is the situation: where they are, what is around them, a numbered list of what they can see. Free text. It is sent to the model as it is.
- After a byte `02` at the end of the situation (optional): how the reply should be said now, such as `a whisper of a few words`. The model reads it last, after the player's line, in place of the usual length.

A remark is a line nobody asked for: something happened, and the character may speak. The model never sees the line your game would have said. It goes only to the voice engine on the same PC, with its recording, as a guide for the intonation.

## From the framework

| Type | Name | text | extra |
|---|---|---|---|
| 11 | Speech | one sentence, for the subtitle | the voice as WAV, 16 bits, one channel; empty = subtitle only |
| 22 | Speech piece | the sentence, for the subtitle, in its first piece only | a piece of the voice, as WAV; empty = the sentence is complete |
| 17 | Gesture | `look player`, `look 3`, `emote yes`, `face sad`, `come player` | where in the next Speech it belongs, from `0` to `1` |
| 14 | Action | `do follow`, `do attack 3`, `feel nice`, `expect reply` (they asked something; if the player stays silent, send a Remark that says so) | |
| 19 | Look | `player`, `ahead`, `self`, `up`, `down`, `left`, `right` or `behind`: answer with a Picture with the same id within three seconds | |
| 12 | End | the answer to this id is complete | |
| 18 | No remark | this remark will not come; your game may say its own line | |
| 13 | Notice | a short message for the player | |
| 23 | Engine | `loading` when the voice engine starts to open, then `ready`, or `off` if it did not open. Opening it is heavy: tell the player, so that a slow moment has an explanation. | |
| 25 | Context use | the character; `id` is `load` | `tokens`, a tab, the most the service or the loaded model takes (`0` = only the size chosen in the settings), a tab, `1` if the chosen size does not count, a tab, `1` if the service counted the tokens or `0` if they are an estimate. It also comes by itself after each answer |
| 15 | Memory | the character; `id` is `load` | the number to keep in the save |
| 16 | Dictation | what the player said to the microphone | why it failed, if it did |
| 20 | Level | microphone volume from `0` to `100`; `-` = stopped listening, writing it down | |

Speech pieces come instead of Speech when your game sends `Voice.stream=1` and the voice engine can work that way. Each one is ready to play as it arrives. Keep about a second in hand before you start: the voice is made only a little faster than it is spoken. If the player says something else, the rest never comes: stop the voice when you send a new line. A sentence without a voice still comes as Speech.

**Actions and gestures come from a language model. Check them.** Accept only what is on your list, and let your game's own rules decide whether it can happen.

## Settings

Send them right after the hello, and again when the player changes something. What is missing falls back to `settings.ini` in the data folder, then to `AICompanionFramework.ini` beside the program, then to the default.

| Key | Default | What it does |
|---|---|---|
| `Model.kind` | `chat` | `chat` = a service with a key, or a model on the PC. `chatgpt` = the player's ChatGPT plan. `account` = the player's account, at `Account.url`. |
| `Model.url`, `Model.model` | DeepSeek | The end of the address says the format: `/responses` is OpenAI Responses, `/messages` is Anthropic Messages, anything else is OpenAI chat. With `account`, leave both out: the service chooses the model and the size of the context. With `chatgpt`, leave the address out; the model `auto` picks a fast one the plan offers. |
| `Account.url`, `Account.name`, `Account.about` | in `AICompanionFramework.ini` | The service with an account, and what the window says about it. |
| `Account.device` | `AI Companion Framework` | The name of this connection, which the player sees in the page of their account. Use the name of your mod. |
| `Model.language` | empty | The language the character speaks. Empty = the one the player writes in. |
| `Model.temperature` | `1.0` | Only for the OpenAI chat format. The others do not take it. |
| `Model.context` | `8000` | The most tokens one request may use. With a local model, the framework asks Ollama, LM Studio or llama.cpp how much the model was loaded with, never sends more than that, and tells the player once when it is less than this. |
| `Model.costLog` | `1` | One line of numbers per request, on this PC. |
| `Limits.perMinute`, `Limits.perSession` | `12`, `300` | Requests to the model. |
| `Memory.enabled`, `Memory.aboutPlayer` | `1` | Memory, and the short summary of who the player is. |
| `Game.actions` | `1` | Whether `<do:X>` exists. It also needs `Game.actionList`. |
| `Game.actionList` | empty | What `<do:X>` accepts now, each with a short explanation, separated by commas. `{N}` stands for a number of the situation's list. |
| `Game.actionNotes` | empty | What the player's words may mean for those actions. |
| `Game.feelings` | `1` | Whether `<feel:X>` exists. It also needs `World.feelings`. |
| `Game.nobodyKnows` | `1` | Whether the rule in `World.nobodyKnows` counts for this character. Send `0` for someone who does know. With an account it is not sent: the server does not take it yet. |
| `Game.sight` | `1` | Whether the character may ask to look. |
| `Model.shortReplies` | `1` | Ordinary replies of one short sentence; longer when the player asks for a story or an explanation. |
| `Game.mirror`, `Game.lookAround` | `1` | Looking at themselves; up, down and to the sides. |
| `Body.expect` | `0` | The character may mark a question they want answered, with the action `expect reply`. |
| `Body.look`, `Body.come` | `0` | Glances, and walking up to the player. |
| `Body.speech` | `1` | `0` = an animal: short rules of its own, no voice, no subtitles, no summaries. It answers only with emotes, looks and orders. Leave `Game.actionList` to what such a body can do. |
| `Body.emotes`, `Body.faces` | empty | The gestures and expressions this body has, separated by commas. |
| `Voice.device` | `gpu` | `gpu` or `cpu`. |
| `Voice.gpu` | `0` | Priority on the graphics card: `0` only when idle, `1` below the game, `2` the same as the game. |
| `Voice.temperature`, `Voice.maxSeconds` | `1.8`, `60` | |
| `Voice.stream` | `0` | `1` = send the voice in pieces while the rest is still being made. Your game must know message 22. |
| `Voice.body` | empty | A folder inside the character's voice folder, for a character whose voice changes. |
| `Microphone.enabled` | `0` | Off means it is never opened. |
| `Microphone.input` | empty | The input, by its Windows id. The microphone window writes it to the player's `settings.ini`; empty = the Windows default. |
| `Microphone.engine`, `Microphone.device` | `best`, `cpu` | Which speech model, of those the player has: see [MODELS.md](MODELS.md). |
| `Microphone.words` | empty | A text file with the everyday words of English as people say them in your game, one per line, in lower case, without its names. A word that is not there is more likely to be a misheard name. Without it, only what was written with a capital letter can be one. |
| `Microphone.silence`, `Microphone.giveUp`, `Microphone.longest`, `Microphone.sensitivity` | `0`, `8`, `30`, `5` | Seconds of silence that end the recording (`0` = never), seconds before giving up when nobody speaks, the longest recording, and how loud speech must be. |

What the model reads comes in this order: the fixed rules, built from the hello and the settings; the character's profile; the notes; the conversation; the situation. Change the settings only when something really changed: providers charge less for a beginning that stays the same.
