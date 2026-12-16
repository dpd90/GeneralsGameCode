# scb_tool – SkirmishScripts.scb ⇄ text

Turns `SkirmishScripts.scb` (or `MultiplayerScripts.scb` / WorldBuilder script exports) into an
INI-style text file you can read and edit, and turns it back into an `.scb`.

```
python scb_tool.py decode  SkirmishScripts.scb  MyScripts
   ... edit the files in MyScripts\ ...
python scb_tool.py encode  MyScripts  SkirmishScripts.scb
```

`decode` into a folder gives:

| file | contents |
|---|---|
| `01_<Player>.txt`, `02_<Player>.txt` ... | one per AI player: a contents list at the top (script groups, teams with priority and units), then that player's scripts, then the teams it owns |
| `_index.txt` | player order, the order teams are stored in, and map data skirmish scripts don't normally use |
| `_other_teams.txt` | only appears if some team's owner isn't one of the players |

- **Add a team:** put a `Team` block in the owner's player file, inside its `ScriptTeams` block.
- **Remove a team:** delete its `Team` block.
- If `encode` would overwrite an existing `.scb`, it first saves the old one as `.scb.bak`. It only does
  this once, so the `.bak` stays your original.
- If you want everything in one file, give `decode` an output name ending in `.txt`.

Other commands:

| command | what it does |
|---|---|
| `verify X.scb` | decode → encode and compare with the original. Run this once on your file first. |
| `check X.txt` (or `.scb`) | lists broken references: missing scripts/subroutines/teams, team owners that aren't players, wrong parameter lists, min > max |
| `reference` | rewrites `scb_reference.txt`: every condition/action with its parameters, plus all team keys |
| `gendb` | rebuilds `scb_templates.json` from the engine source. Run it again after adding script conditions/actions to the engine |

## Files
- `scb_tool.py` – the converter (Python 3, no extra packages)
- `scb_templates.json` – condition/action names, ids, parameter types and sentences, generated from
  `GeneralsMD/.../ScriptEngine/ScriptEngine.cpp`, `Scripts.h` and `WellKnownKeys.h`
- `scb_reference.txt` – the readable list to use when writing new scripts

## Text format in short
```
Script "Build tank team"
  Hard = Yes
  EvaluateEvery = 5                ; seconds between checks
  If                               ; all conditions in one If must be true
    Condition TEAM_HAS_UNITS
      TEAM = "AmericaTankTeam"
    End
  End
  If                               ; ... OR this one
    ...
  End
  Action TEAM_HUNT
    TEAM = "AmericaTankTeam"
  End
  ElseAction NO_OP                 ; runs when the conditions are false
  End
End

ScriptTeams
  Team
    teamName = "AmericaTankTeam"
    teamOwner = "SkirmishAmerica"       ; must match a Player block name
    teamUnitType1 = "AmericaTankCrusader"
    teamUnitMinCount1 = 2               ; Int  (no '.')
    teamProductionPriority = 10
    teamProductionCondition = "Build tank team"
  End
End
```
- `;` starts a comment. The sentences scb_tool writes next to conditions/actions are only comments.
- Parameters go one per line as `TYPE = value`, in the order `scb_reference.txt` lists them.
- In Team blocks, `Yes/No` = Bool, `5` = Int, `5.0` = Real, `"x"` = string, `U"x"` = Unicode string.
  Keep each key's original type.
- Anything the tool doesn't understand is kept as a `RawChunk` and written back unchanged.
- `encode` always writes an uncompressed file. The game reads both compressed and uncompressed.

Keep a backup of the original `.scb`, and open the result in WorldBuilder (Scripts → Import)
before testing in game.
