# For coding agents

Read this before changing anything. It is written so that you can start without reading the whole repository.

- What the project is: `README.md`
- How a game talks to it: `docs/PROTOCOL.md`
- How to build it: `docs/BUILDING.md`

## The idea in five lines

1. A game starts `AICompanionFramework.exe` and connects to its two pipes.
2. The game sends a hello (its name, its actions, its feelings), then the player's settings, then one message per line the player says, with the scene.
3. The program builds the request: fixed rules, character, notes, recent talk, scene. It sends that to the model the player chose.
4. The answer arrives as a stream. It is cut into sentences and tags. Sentences go to the voice and back to the game; tags go back as actions and gestures.
5. The exchange is written to that character's memory file, and the game stores its number in the save.

## Where things are

| Path | What it holds |
|---|---|
| `programa/main.cpp` | The conversation, the rules sent to the model, the voice, the pipes |
| `programa/memoria.h` | Memory: the file, what was known at each save, the summaries and their proof |
| `programa/texto.h` | JSON, the stream, cutting sentences, reading tags |
| `programa/contexto.h` | How much context a local model was loaded with |
| `programa/lingua.h`, `palavras.h` | Which language the player wrote in |
| `programa/ditado.h` | The microphone, when to stop, speech recognition |
| `programa/formato.h` | The three formats a service may speak, and why it refused |
| `programa/chatgpt.h` | Signing in with a ChatGPT plan: the address, the proof, the file that keeps it |
| `programa/janela.h` | The only window: key, plan, account and microphone are sections of it |
| `programa/janela_microfone.h` | The microphone section |
| `programa/conta.h` | The optional account service. Only in a build with `account` |
| `programa/timbre.h` | Correcting the timbre of the voice |
| `programa/visao.h` | The picture, into JPEG |
| `programa/custo.h` | Tokens and prices |
| `programa/testes.cpp` | The tests |
| `comum/protocolo.h` | The link, shared with games |
| `comum/pecas.h` | WAV files and safe names, shared with games |
| `package/` | The defaults that ship with the program |
| `examples/talk.py` | The smallest possible game |

Comments and names in the code are in Portuguese for now. Everything a player or another developer reads is in English.

## Rules

1. **No game here.** No name of a game, place, character, file format or menu, tests included. If the program needs to know something about a game, it is a key of the hello or of the settings, with a neutral default.
2. **The link is a promise.** Add a key or a message type freely. Change the meaning of an existing one only with a new version, in `protocolo.h` and in `docs/PROTOCOL.md` together.
3. **Never commit** keys, recordings, voice samples or paths of your own PC. Nothing the player says goes into a log.
4. **The key only travels encrypted**, and only to the address the player chose. A model on the same PC is the one exception. Never print the key, not even in part.
5. **Text for the model:** state facts and let it decide. Do not force length, questions or mood, and do not give sample lines. The rules come first and stay identical between lines, so the provider can cache them; what changes goes last. Changing one character of the fixed text changes every game that uses it.
6. **Everything that comes from outside is untrusted**: what the model writes, tags included, and what the player types. `SemSinais` keeps typed text from passing for a tag or for one of our notes.
7. **The program must never bother the game.** If the voice, the model or the network fails, the player gets a short notice and the game goes on.
8. **Two files are under the MIT license**, `comum/protocolo.h` and `examples/talk.py`. Everything else is under the GPL. Never move code from the rest of the repository into those two.

## Common changes

- **A new setting:** read it with `Ini`, give it a neutral default, and add it to the settings in `docs/PROTOCOL.md`.
- **A new tag the model can write:** a rule that explains it, sent only when the game offers it; its case where the stream is read; its message in `docs/PROTOCOL.md`.
- **A new thing a game can tell:** a `World.` or `Game.` key, so that nothing changes for games that do not send it.
- **A new error the player can see:** `Explica`, in one plain sentence that says what to do.

## Before you say it works

1. `test.bat` ends in `TESTS OK`.
2. `examples/talk.py` holds a conversation with a local model.
3. If you did not mean to change the text sent to the model, compare the requests from before and after: they must be identical, byte for byte.

Say what you ran and what you could not. One subject per commit, with the message in English.
