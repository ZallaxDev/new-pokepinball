# AI use disclosure

AI tools were used throughout this project. Most of the port's code, scripts, shaders and
documentation were written with AI coding agents (Anthropic's Claude Code and OpenAI's Codex),
directed by the maintainer, who reviewed and tested the result. This repository's history starts
from an export of the development repository, which is not published, so its commits do not
record which change was made with which tool.

Some art was made with image generators. The first two below are of OpenAI's gpt-image, as the C2PA
record inside each file says, and have their prompt beside them:

- `switch_port/assets/terrain.png` (`terrain.prompt.txt`): an original texture, from a text prompt.
- The bonus boards' textures in `3ds_port/tools/board/blender/` (the `.md` beside each): remasters
  made with the game's own background layers as input image (`PROVENANCE.md`).
- The Game Boy tables' patterns and grounds in `switch_port/art/gb_blue/` and `gb_bonus/` (the
  `README.md` beside them), by OpenAI's GPT 6.3 Astra: new drawings after a description and a
  capture of the old boards.

The remastered songs in `switch_port/assets/music/` were made by the maintainer with Suno, an AI
music generator (`PROVENANCE.md`).

The game's texts and the Pokédex descriptions in languages other than English were translated with
Claude.

Changes made with AI are reviewed and tested by the maintainer before they are merged: the
recorded games on every board, the GBA build's byte-for-byte match, and the game run and compared
with the original. The repository does not include prompts, transcripts or agent state, other
than the image prompts above, which record where those files come from.

Bug reports and contributions are judged on their technical quality, whether or not AI tools
were used.
