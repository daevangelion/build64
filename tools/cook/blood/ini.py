# SPDX-License-Identifier: MIT
"""Blood game definition INI (blood.ini, CRYPTIC.INI): syntax and the
episode and map tables (docs/formats/src-ini.md)."""
from dataclasses import dataclass
import re

from ..strict import SourceError, need

MAX_EPISODES, MAX_MAPS, MAX_MESSAGES = 7, 16, 32
EPISODE_KEYS = {"title", "bloodbathonly", "cutscenealevel", "cutscenea", "cutwava", "cutsceneb", "cutwavb"}
MAP_KEYS = {"title", "author", "song", "track", "endinga", "endingb", "fog", "weather"}
# Present in the data and never read by the game (src-ini.md 3.1, 3.3).
UNREAD_KEYS = {"sourcedir", "authors", "lockmessage"}
_INT = re.compile(r"\s*([+-]?)(0[xX][0-9a-fA-F]+|0[0-7]*|[1-9][0-9]*)")


def strtol0(text):
    """C strtol(text, 0, 0): 0 when no number starts the text."""
    m = _INT.match(text)
    if not m:
        return 0
    digits = m.group(2)
    value = int(digits, 16) if digits[:2].lower() == "0x" else int(digits, 8) if digits[0] == "0" else int(digits)
    return -value if m.group(1) == "-" else value


class Ini:
    """Sections in file order; each holds its key lines in order."""

    def __init__(self, data, label="ini"):
        self.label = label
        try:
            text = bytes(data).decode("ascii")
        except UnicodeDecodeError as error:
            raise SourceError(f"{label}: not ASCII: {error}") from None
        self.sections = {}      # lower name -> (name, [(key, value)]); the last of a repeated name wins
        self.counts = dict(lines=0, comments=0, sections=0, keys=0, empty=0, bare=0)
        current = None
        for line in re.split(r"\r\n|\r|\n", text):
            self.counts["lines"] += 1
            line = line.strip()
            if not line:
                self.counts["empty"] += 1
            elif line[0] in ";#":
                self.counts["comments"] += 1
            elif line[0] == "[" and line.find("]") > 0:
                name = line[1:line.index("]")].strip()
                current = []
                self.sections[name.lower()] = (name, current)
                self.counts["sections"] += 1
            else:
                need(current is not None, f"{label}: key line before any section", line)
                if line.find("=") > 0:
                    key, value = line.split("=", 1)
                    current.append((key.strip(), value.strip()))
                    self.counts["keys"] += 1
                else:
                    current.append((line, line))
                    self.counts["bare"] += 1
        if text.endswith(("\r", "\n")):
            self.counts["lines"] -= 1   # the split's empty tail is not a line
            self.counts["empty"] -= 1

    def has(self, section):
        return section.lower() in self.sections

    def keys(self, section):
        return [k for k, _ in self.sections[section.lower()][1]]

    def get(self, section, key, default=None):
        """First matching key of the section; names compare case-insensitively."""
        found = self.sections.get(section.lower())
        if found:
            for k, v in found[1]:
                if k.lower() == key.lower():
                    return v
        return default

    def get_int(self, section, key, default):
        value = self.get(section, key)
        return default if value is None else strtol0(value)


@dataclass(frozen=True)
class Level:
    name: str           # section name as written; also the map resource name
    title: str
    author: str
    song: str           # MID resource name, '' = none
    track: int          # CD track, -1 = none
    ending_a: int       # 1-based map number in the episode, -1 = episode ends
    ending_b: int
    fog: int
    weather: int
    messages: dict      # number -> text, present keys only


@dataclass(frozen=True)
class Episode:
    number: int
    title: str
    bloodbath_only: bool
    cutscene_a_level: int   # 0-based level the opening video plays before
    cutscene_a: str
    cut_wav_a: object       # int resource id, str path, or -1
    cutscene_b: str
    cut_wav_b: object
    levels: tuple


def _cut_wav(ini, section, key):
    value = ini.get(section, key)
    if value is None:
        return -1
    return strtol0(value) or value


def _explain(ini, section, known, numbered=None):
    """numbered: (prefix, highest) for keys like Map1..Map16."""
    for key in ini.keys(section):
        low = key.lower()
        m = re.fullmatch(numbered[0] + r"(\d+)", low) if numbered else None
        ok = low in known or low in UNREAD_KEYS or (m and 1 <= int(m.group(1)) <= numbered[1])
        need(ok, f"{ini.label}: [{section}] has a key the specification does not explain", key)


def game_table(ini):
    """Episodes and maps as the game reads them (src-ini.md section 3)."""
    episodes, used = [], {"install"}
    for n in range(1, MAX_EPISODES + 1):
        section = f"Episode{n}"
        if not ini.has(section):
            break
        used.add(section.lower())
        _explain(ini, section, EPISODE_KEYS, ("map", MAX_MAPS))
        levels = []
        for m in range(1, MAX_MAPS + 1):
            name = ini.get(section, f"Map{m}")
            if name is None:
                break
            need(ini.has(name), f"{ini.label}: Section [{name}] expected")
            used.add(name.lower())
            _explain(ini, name, MAP_KEYS, ("message", MAX_MESSAGES))
            messages = {i: ini.get(name, f"Message{i}")[:63] for i in range(1, MAX_MESSAGES + 1)
                        if ini.get(name, f"Message{i}") is not None}
            levels.append(Level(name, ini.get(name, "Title", name)[:31], ini.get(name, "Author", "")[:31],
                                ini.get(name, "Song", ""), ini.get_int(name, "Track", -1),
                                ini.get_int(name, "EndingA", -1), ini.get_int(name, "EndingB", -1),
                                ini.get_int(name, "Fog", 0), ini.get_int(name, "Weather", 0), messages))
        level_a = ini.get_int(section, "CutSceneALevel", 0)
        episodes.append(Episode(n, ini.get(section, "Title", section)[:31],
                                ini.get_int(section, "BloodBathOnly", 0) != 0, level_a - 1 if level_a > 0 else 0,
                                ini.get(section, "CutSceneA", ""), _cut_wav(ini, section, "CutWavA"),
                                ini.get(section, "CutSceneB", ""), _cut_wav(ini, section, "CutWavB"),
                                tuple(levels)))
    if ini.has("install"):
        _explain(ini, "install", set())
    unused = sorted(name for low, (name, _) in ini.sections.items() if low not in used)
    return tuple(episodes), tuple(unused)
