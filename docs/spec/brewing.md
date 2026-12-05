# Brewing and branch rules

## Making a drink

- 3 slots. Slot 1 takes a base ingredient (coffee, tea, green tea, chocolate,
  milk). Slots 2 and 3 take a mix ingredient (milk, mint, ginger, cinnamon,
  lemon, honey) **or the base ingredient again** (espresso = coffee ×3).
- A brew event can disable ingredients for that order.
- Each ingredient has warmth, coolness, sweetness and bitterness values for
  slot 1, 2 and 3 (data: `TG_ScriptableIngredient`). The drink's values are
  the sums.
- Tier of a value: 0 → 0, 1–3 → 1, 4–5 → 2, 6 and more → 3.
- Latte art is a flag on the drink.

## Brew event → next block

A brew event has an ordered list of branches; each branch has conditions,
a target block, a character and affection points. The **first** branch whose
conditions all hold wins; if none does, the last branch is used.

Conditions are checked in their order against a working copy of the
ingredient list (slot order):

| Condition | Holds when |
|---|---|
| must contain X | X is in the list – and **one X is removed** from the working copy |
| must contain base X | the first remaining entry is X – it is removed too |
| must not contain X | X is not in the remaining list |
| specific drink | the remaining list equals the predefined drink's three ingredients **in order** (so it only works as the first condition) |
| specific stat | the drink's tier is at least the required one – **only the first set stat** (warmth, then coolness, sweetness, bitterness) is checked |
| latte art | the latte-art flag equals the required one |
| previous order | the drink equals (ingredients in order and latte flag) the one served for an earlier brew event; holds if that event was never served |
| no rule | always |

After serving: the brew is stored under the event id, the branch's points
are added for its character, the target block starts.

## Custom branch events

Ordered branches, the first that holds wins (else the last). A branch can
require a first playthrough (`gameCleared` false) or a cleared game. Rules:

| Rule | Holds when |
|---|---|
| affection | character's affection compared with a number (==, !=, >=, >, <=, <); affection ≤ −100 never holds |
| drink | the drink served for the given brew event satisfies a list of drink conditions (as above) |
| story arc | the arc has the given status (NORMAL / GOOD) |
| no rule | holds and ends the check of this branch |
