# Story interpreter and game rules

Behaviour of the story in Coffee Talk, written down from the game data and
from observing how the game uses it. Implementation: `src/story/`.
Headless check: `pocketteaspeech --story-test --baked baked --strategy best,worst,random --runs 300 --playthroughs 2`.

## Flowcharts and blocks

- One flowchart per day (`Day1` … `Day14`), plus `EndDay`, `EndGame` and
  `AfterCredits`. A flowchart is a set of named blocks; a block is a list of
  commands run top to bottom.
- Only one block runs at a time. Every `Call` in the game uses mode *Stop*: the
  current block ends and the target block starts at its first command. The
  target is referenced by object id and may be in another flowchart
  (`EndDay`, `EndingCutscene`).
- Branch targets of brewing and custom branching are block **names**, looked
  up in the flowchart that issued the command.

## Day flow

| Step | What happens |
|---|---|
| Day 1 | block `Chapter1` of `Day1` |
| Day 2–14 | block `Newspaper` (shows the paper and waits); when it is closed, `Chapter<N>-1` |
| End of day | a block calls `EndDay` → `TG_EndDay` → next day |
| Day 14 | the story calls `EndingCutscene` → `TG_EndGame` → ending scene, then `AfterCredits` of the `AfterCredits` flowchart |
| After the ending | `gameCleared` is set; it unlocks the secret branches of the next playthrough |

At the start of every day the affection "bound key" is reset to
`BIGININGDAY` (spelling as in the data).

## Commands

| Command | Behaviour |
|---|---|
| `Say` | shows one line and waits for the player. Text: key `SAY.<flowchart localization id>.<itemId>.<speaker's dialogueNameId or None>`, fallback the English `storyText`. `{$barista_name}` is replaced by the player's name |
| `Call` | see above |
| `If` / `ElseIf` / `Else` / `End` | integer or string comparison of a flowchart variable (`affection`, `barista_name`). Operators: ==, !=, <, >, <=, >=. A false condition continues at the next `ElseIf`/`Else`/`End` with the same indent; reaching an `ElseIf`/`Else` from a branch that ran skips to its `End` |
| `TG_BrewingCommand` | opens the brewing screen for a brew event; the block does not continue – the served drink chooses the next block (brewing.md) |
| `TG_CustomBranchingCommand` | evaluates a custom branch event and continues in its target block |
| `TG_ReadAffectionCommand` | stores the character's current affection in the variable `affection` |
| `TG_StoryArcFlagCommand` | sets a story arc to NORMAL or GOOD |
| `TG_EndDay`, `TG_EndGame`, `TG_ShowEndingNotifCommand` | end of day, start of the ending, back to the menu after the epilogue |
| `TG_ToggleBlockSmartPhoneCommand` | arms (or disarms) a block that runs when the player opens the phone now (only `AngryGala` on day 11) |
| `PortraitSpine`, camera, sound, fades, newspaper, comic, unlocks, autosave, `Wait` | presentation and bookkeeping; no influence on the story path |

## Affection

- Points are stored per character, per day and per brew event. Serving the
  same brew event again replaces its points.
- Current affection = all points of earlier days + the points of today
  (only once a drink has been served today) + the character's base points
  (Freya 3, Gala 3, Jorji 5, all others 0).

## Coverage of the story graph (build 1.61)

All 269 blocks except 4 are reached by the headless runs. The 4:

| Block | Why |
|---|---|
| `EndGame/AfterCredits` | dead duplicate of the real `AfterCredits` block |
| `Day11/AngryGala` | only when the player opens the phone at that moment (needs the phone UI) |
| `Day2/CorrectOrder2-1` | unreachable in the original data: needs coffee base, sweetness ≥ 1, no milk and no honey; with the allowed ingredients only honey adds sweetness, which matches the earlier branch |
| `Day8/NotSoCorrectOrder8-2` | unreachable in the original data: needs tea base with warmth tier < 2, but tea alone gives warmth 4 |
