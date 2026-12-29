# SPDX-License-Identifier: MIT
#
# This file is under the MIT license, like common/protocol.h. The rest of the repository is under the GPL-3.0.
#
# MIT License
#
# Copyright (c) 2026 patodois
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

# The smallest possible game: one character, text only.
# usage: python examples/talk.py <address> <model>
import os, pathlib, struct, subprocess, sys, tempfile, time

if len(sys.argv) != 3:
    raise SystemExit("usage: python examples/talk.py <address> <model>")
here = pathlib.Path(__file__).resolve().parent.parent
data = pathlib.Path(tempfile.mkdtemp(prefix="aicompanion-"))
(data / "characters" / "ana").mkdir(parents=True)
(data / "characters" / "ana" / "profile.txt").write_text("You are Ana, the keeper of a lighthouse. Calm, curious, a little ironic.", encoding="utf-8")
program = subprocess.Popen([here / "build" / "AICompanionFramework.exe", "/run", str(os.getpid()), "/data", data, "/characters", data / "characters"])


def pipe(side, mode):
    for _ in range(100):
        try:
            return open(rf"\\.\pipe\AICompanionFramework-{os.getpid()}-{side}", mode, 0)
        except OSError:
            time.sleep(0.05)
    raise SystemExit("the program did not answer")


to, back = pipe("in", "wb"), pipe("out", "rb")


def send(kind, number, text="", extra=""):
    text, extra = text.encode(), extra.encode()
    to.write(struct.pack("<5I", 0x43414946, kind, number, len(text), len(extra)) + text + extra)


def read(size):
    data = b""
    while len(data) < size:
        part = back.read(size - len(data))
        if not part:
            raise SystemExit("the program closed")
        data += part
    return data


def receive():
    _, kind, number, text, extra = struct.unpack("<5I", read(20))
    return kind, number, read(text).decode(), read(extra)


send(21, 1, "talk.py", "World.name=The Lighthouse\n")
_, version, _, problem = receive()
if problem:
    raise SystemExit(problem.decode())
send(4, 0, f"Model.url={sys.argv[1]}\nModel.model={sys.argv[2]}\nGame.sight=0\nGame.actionList=light the lamp, put out the lamp\n")
item, turn = 0, 0
print("Write to Ana. An empty line ends the talk.")
while line := input("> ").strip():
    turn += 1
    send(1, turn, line, f"ana\n1\texample\t{item}\tDay 1, the lighthouse\nPlace: the lighthouse, indoors. Night. The lamp is off.")
    while True:
        kind, number, text, extra = receive()
        if kind == 15:
            item = int(extra)
        elif number == turn and kind == 11:
            print("Ana:", text)
        elif number == turn and kind == 14:
            print("  (" + text + ")")
        elif number == turn and kind == 13:
            print("  !", text)
        elif number == turn and kind == 12:
            break
