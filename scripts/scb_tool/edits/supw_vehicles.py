"""SupW AI update for SkirmishScripts.scb: vehicle roster, unit abilities, ranger traps, attack/superweapon balance, Burton drone driving, upgrades, cliff spotters, EMP Blast superweapon, general powers, power planning, transport riders, trap Rangers, extra Strategy Centers, Aurora / Stealth Fighter targets.
Usage: python supw_vehicles.py <decoded original folder> <output folder> <output.scb>
Needs the engine aliases "[Skirmish]MyDefensivePath", "[Skirmish]MyVantagePoint" and "[Skirmish]Drive ... with ..." (ScriptActions.cpp / AISkirmishPlayer.cpp)."""
import sys, os, copy
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import scb_tool as T
T.DB = T.TemplateDB.load(T.DB_PATH)

OWNER = 'SkirmishAmericaSuperWeaponGeneral'
SUPP, ION, SUBD = 'SupW_AmericaTankCrusader', 'SupW_AmericaTankPaladin', 'SupW_AmericaTankSubduer'
AEGIS, NEXUS, DRONE = 'SupW_Defender', 'SupW_Nexus', 'SupW_AmericaVehicleAssaultDrone'
HUMVEE, MICRO = 'SupW_AmericaVehicleHumvee', 'SupW_AmericaTankMicrowave'

f = T.from_folder(sys.argv[1])
tm = [c for c in f.chunks if isinstance(c, T.Teams)][0]
by_name = {T.team_name(d): d for d in tm.teams}

def setkey(d, key, t, v):
    for i, (k, tt, vv) in enumerate(d):
        if k == key:
            d[i] = (k, tt, v)
            return
    d.append((key, t, v))

def set_slot(d, slot, unit, mn, mx):
    setkey(d, 'teamUnitType%d' % slot, T.D_ASCII, unit)
    setkey(d, 'teamUnitMinCount%d' % slot, T.D_INT, mn)
    setkey(d, 'teamUnitMaxCount%d' % slot, T.D_INT, mx)

def team(name):
    d = by_name[name]
    assert T.team_get(d, 'teamOwner') == OWNER, name
    return d

def slot_unit(d, slot):
    return T.team_get(d, 'teamUnitType%d' % slot)

changes = []

def edit(name, slot, unit, mn, mx, expect_old=None):
    d = team(name)
    old = slot_unit(d, slot)
    if expect_old is not None and old != expect_old:
        raise SystemExit('team %s slot %d is %r, expected %r' % (name, slot, old, expect_old))
    set_slot(d, slot, unit, mn, mx)
    changes.append('%s: slot %d %s -> %d-%d %s' % (name, slot, old or '(empty)', mn, mx, unit))

def new_team(template, name, cond, prio, maxinst, units, oncreate, hooks, desc):
    d = copy.deepcopy(team(template))
    setkey(d, 'teamName', T.D_ASCII, name)
    setkey(d, 'teamProductionCondition', T.D_ASCII, cond)
    setkey(d, 'teamProductionPriority', T.D_INT, prio)
    setkey(d, 'teamMaxInstances', T.D_INT, maxinst)
    setkey(d, 'teamOnCreateScript', T.D_ASCII, oncreate)
    setkey(d, 'teamDescription', T.D_ASCII, desc)
    for s in range(1, 8):
        u = units[s - 1] if s <= len(units) else ('', 0, 0)
        set_slot(d, s, *u)
    d[:] = [x for x in d if not x[0].startswith('teamGenericScriptHook')]
    for i, h in enumerate(hooks):
        d.append(('teamGenericScriptHook%d' % i, T.D_ASCII, h))
    assert name not in by_name, name
    tm.teams.append(d)
    by_name[name] = d
    changes.append('NEW %s [%s, prio %d] %s' % (name, cond, prio,
                   ', '.join('%d-%d %s' % (mn, mx, u) for u, mn, mx in units if u)))

ATTACK_TEMPLATE = 'USA H 5TH Wave Artillery C. 3'   # guard outer perimeter, attack on wave launch, absorb CT
GUARD_TEMPLATE = 'USA H 1W Guard Combat Zone. 3'    # guard the combat zone, respond to base alerts
ATT = lambda seq: ['USA Attack Sequence ' + seq, 'USA CT - Join My Team']
GUARD_HOOKS = ['USA Guard Base Invasion Alert Response', 'USA Guard Combat Zone Resume']

# ---------------------------------------------------------------- new armor teams (Normal/Hard)
new_team(GUARD_TEMPLATE, 'SW 1W Assault Drones', '_USA_1ST_WAVE_H', 95, 1,
         [(DRONE, 2, 3), (HUMVEE, 0, 1)], 'USA Guard Combat Zone', GUARD_HOOKS,
         'Early fast drones (Missile Defender riders) holding the combat zone')
new_team(ATTACK_TEMPLATE, 'SW 2W Suppressors', '_USA_2ND_WAVE_H', 115, 1,
         [(SUPP, 3, 4), (HUMVEE, 0, 1)], 'USA Guard Base Outer', ATT('Flank'),
         'First tank push: Suppressors via the flank path')
new_team(ATTACK_TEMPLATE, 'SW 3W Ion Assault', '_USA_3RD_WAVE_H', 125, 1,
         [(ION, 2, 3), (SUPP, 2, 3), (AEGIS, 1, 1), (HUMVEE, 0, 1)], 'USA Guard Base Outer', ATT('Center'),
         'Ion + Suppressor push with an Aegis shielding them from missiles')
new_team(ATTACK_TEMPLATE, 'SW 4W Armor Center', '_USA_4TH_WAVE_H', 135, 1,
         [(SUBD, 1, 1), (ION, 2, 3), (SUPP, 2, 3), (AEGIS, 1, 1), (NEXUS, 1, 1), (HUMVEE, 0, 2)],
         'USA Guard Base Outer', ATT('Center'),
         'Main armor group led by a Subduer; Nexus handles infantry and charges the tanks')
new_team(ATTACK_TEMPLATE, 'SW 4W Drone Raid', '_USA_4TH_WAVE_H', 128, 1,
         [(DRONE, 3, 4), (HUMVEE, 1, 2), (NEXUS, 0, 1)], 'USA Guard Base Outer', ATT('Back'),
         'Fast raid through the back door path')
new_team(ATTACK_TEMPLATE, 'SW 5W Heavy Armor', '_USA_5TH_WAVE_H', 145, 2,
         [(SUBD, 2, 2), (ION, 2, 4), (SUPP, 2, 4), (AEGIS, 1, 2), (NEXUS, 1, 1), (MICRO, 0, 1), (HUMVEE, 0, 2)],
         'USA Guard Base Outer', ATT('Center'),
         'Late-game heavy armor; Microwave clears garrisons')
new_team(ATTACK_TEMPLATE, 'SW 5W Armor Flank', '_USA_5TH_WAVE_H', 140, 1,
         [(SUPP, 3, 5), (ION, 1, 2), (AEGIS, 1, 1), (DRONE, 2, 3)], 'USA Guard Base Outer', ATT('Flank'),
         'Second late-game group hitting the flank at the same time')

# ---------------------------------------------------------------- Aegis escorts for artillery
edit('USA H 4TH Wave Artillery F. 3', 1, AEGIS, 1, 1, HUMVEE)          # was 0-0 Humvee
edit('USA H 4TH Wave Artillery B. 3', 2, AEGIS, 1, 1, HUMVEE)          # was 0-0 Humvee
edit('USA H 5TH Wave Artillery C. 3', 6, AEGIS, 1, 1, None)
edit('USA H 5TH Wave Artillery F. 3', 6, AEGIS, 1, 1, None)
edit('USA H 5TH Wave Artillery B. 3', 7, AEGIS, 1, 1, None)

# ---------------------------------------------------------------- Easy waves get tanks (0-0 placeholders replaced)
edit('USA E 2ND Wave Humvee. 3', 2, SUPP, 1, 1, 'AmericaTankCrusader')
edit('USA E 3RD Wave Humvee. 3', 2, SUPP, 1, 2, 'AmericaTankCrusader')
edit('USA E 3RD Wave Crusaders. 3', 1, SUPP, 2, 2, 'AmericaInfantryMissileDefender')
edit('USA E 3RD Wave Crusaders. 3', 3, ION, 0, 1, 'AmericaVehicleHumvee')

# ---------------------------------------------------------------- counter teams (built against what the enemy has)
edit('USA CT - Tank 3. 3', 3, ION, 1, 2, 'AmericaInfantryRanger')          # vs enemy tanks: Ion EMP
edit('USA CT - Infantry 1. 3', 2, NEXUS, 0, 1, 'SupW_AmericaInfantryPathfinder')  # vs infantry: Nexus
edit('USA CT - Air 1. 3', 1, DRONE, 0, 2, 'AmericaTankAvenger')           # vs air: drones w/ Missile Defenders
edit('USA CT - Air 2. 3', 2, HUMVEE, 0, 2, 'SupW_AmericaInfantryMissileDefender')
edit('USA CT - Base Def 1. 3', 4, AEGIS, 0, 1, None)                     # vs base defences: shield the artillery


# ================================================================ unit abilities
ps = [c for c in f.chunks if isinstance(c, T.PlayerScripts)][0]
spn = [c for c in f.chunks if isinstance(c, T.ScriptsPlayers)][0]
sl = ps.lists[spn.names.index(OWNER)]
PT = T.DB.ptype_id
ME, ENEMY, TEAM = '<This Player>', "<This Player's Enemy>", '<This Team>'

def prm(ptype, s='', i=0):
    return T.Param(PT(ptype), i, 0.0, s)

def cond(name, *params):
    t = T.DB.conditions[name]
    assert [T.DB.ptype_name(p.ptype) for p in params] == t['params'], name
    return T.Cond('Condition', 4, t['id'], name, list(params))

def act(name, *params):
    t = T.DB.actions[name]
    assert [T.DB.ptype_name(p.ptype) for p in params] == t['params'], name
    return T.Cond('ScriptAction', 2, t['id'], name, list(params))

def script(name, comment, ors, actions, oneshot=0):
    s = T.Script()
    s.name, s.comment, s.subroutine, s.oneshot = name, comment, 1, oneshot
    s.items = [T.OrCond(1, list(o)) for o in ors] + list(actions)
    return s

ready = lambda button: cond('SKIRMISH_COMMAND_BUTTON_READY_PARTIAL', prm('SIDE', ME), prm('TEAM', TEAM),
                            prm('COMMANDBUTTON_ALL_ABILITIES', button))
attacked = lambda: cond('TEAM_ATTACKED_BY_PLAYER', prm('TEAM', TEAM), prm('SIDE', ENEMY))
status_some = lambda st: cond('TEAM_SOME_HAVE_OBJECT_STATUS', prm('TEAM', TEAM), prm('OBJECT_STATUS', st))
status_all = lambda st: cond('TEAM_ALL_HAS_OBJECT_STATUS', prm('TEAM', TEAM), prm('OBJECT_STATUS', st))
# PLAYER_BUILT_UPGRADE is an EVENT: ScriptEngine::isUpgradeComplete(..., removeFromList = TRUE) consumes the
# 'upgrade completed' notice the first time any script sees it, so it is true exactly once. Each upgrade the
# scripts care about is latched into a flag by one 'SW Upgrade Done' script (the only reader of the event).
LATCHED = {}
def upgraded(up):
    LATCHED.setdefault(up, '_SW_DONE_' + up)
    return cond('FLAG', prm('FLAG', LATCHED[up]), prm('BOOLEAN', i=1))
use = lambda button: act('TEAM_USE_COMMANDBUTTON_ABILITY', prm('TEAM', TEAM), prm('COMMANDBUTTON_ALL_ABILITIES', button))

BURTON_SHIELD, BURTON_RUN = 'SupW_Command_ColonelBurtonActivateShield', 'SupW_Command_ColonelBurtonRun'
SUBD_SHIELD, TRAP = 'SupW_Command_SubduerActivateShield', 'SupW_Command_RangerSetTrap'
MD_EMP = 'SupW_Command_MissileDefenderSwitchToEMPShells'

g = T.Group()
g.name, g.active, g.subroutine = 'SW Unit Abilities', 1, 0
g.items = [
    script('SW Burton Shield',
           'Team hook: shield up when Burton is taking fire (in combat or revealed) and the shield is off cooldown',
           [[attacked(), ready(BURTON_SHIELD), status_some('IS_ATTACKING')],
            [attacked(), ready(BURTON_SHIELD), status_some('DETECTED')]],
           [use(BURTON_SHIELD)]),
    script('SW Burton Sprint',
           'Team hook: sprint whenever it is ready and Burton is not shooting (still stealthed = not firing)',
           [[ready(BURTON_RUN), status_all('STEALTHED')]],
           [use(BURTON_RUN)]),
    script('SW Subduer Shield',
           'Team hook: Subduer shield when the team is fighting and being hit',
           [[attacked(), ready(SUBD_SHIELD), status_some('IS_ATTACKING')]],
           [use(SUBD_SHIELD)]),
    script('SW Missile Defender EMP Shells',
           'Team hook (anti-tank teams): switch Missile Defenders to EMP shells once the upgrade is done',
           [[upgraded('Upgrade_Supw_MissileDefenderEMPShells'), cond('TEAM_HAS_UNITS', prm('TEAM', TEAM))]],
           [use(MD_EMP)], oneshot=1),
]
sl.items.append(g)
changes.append('NEW script group SW Unit Abilities: ' + ', '.join(s.name for s in g.items))

def add_hook(team_name, script_name):
    d = team(team_name)
    used = [int(k[len('teamGenericScriptHook'):]) for k, t, v in d if k.startswith('teamGenericScriptHook') and v]
    n = 0
    while n in used:
        n += 1
    assert n < 16
    setkey(d, 'teamGenericScriptHook%d' % n, T.D_ASCII, script_name)
    changes.append('%s: + hook %s' % (team_name, script_name))

for t_ in ('USA H 4TH Wave Burton. 3', 'USA H 5TH Wave Burton. 3'):
    add_hook(t_, 'SW Burton Shield')
    add_hook(t_, 'SW Burton Sprint')
for t_ in ('SW 4W Armor Center', 'SW 5W Heavy Armor'):
    add_hook(t_, 'SW Subduer Shield')
for t_ in ('USA Alert Invasion Tanks. 3', 'USA CT - Tank 1. 3'):
    add_hook(t_, 'SW Missile Defender EMP Shells')

# Rangers lay their EMP trap as soon as they spawn, at the base edge on one of our approach paths
# ("[Skirmish]MyDefensivePath" is resolved by the engine - see AISkirmishPlayer::computeDefensivePathPosition),
# then carry on with the team's normal OnCreate orders.  Only once Upgrade_SupW_RangerTrap is done.
RANGER = 'SupW_AmericaInfantryRanger'
SKIP = ('Abandoned',)   # capture teams too (09/12): trap on the way out, then the capture
wrapped = {}
trap_group = T.Group()
trap_group.name, trap_group.active, trap_group.subroutine = 'SW Ranger Traps On Spawn', 1, 0
for d in tm.teams:
    name = T.team_name(d)
    if T.team_get(d, 'teamOwner') != OWNER or any(x in name for x in SKIP):
        continue
    if not any(T.team_get(d, 'teamUnitType%d' % i) == RANGER and (T.team_get(d, 'teamUnitMaxCount%d' % i) or 0) > 0
               for i in range(1, 8)):
        continue
    orig = T.team_get(d, 'teamOnCreateScript') or ''
    if orig not in wrapped:
        tag = orig.strip() or 'no orders'
        seq_name, start_name = 'SW Trap Then - ' + tag, 'SW Trap Start - ' + tag
        seq = script(seq_name, 'Sequential: each Ranger lays his trap on a defensive path, then the team continues with '
                     + (repr(orig) if orig else 'nothing'), [],
                     [act('TEAM_USE_COMMANDBUTTON_ABILITY_AT_WAYPOINT', prm('TEAM', TEAM),
                          prm('COMMANDBUTTON_ALL_ABILITIES', TRAP), prm('WAYPOINT', '[Skirmish]MyDefensivePath'))]
                     + ([act('CALL_SUBROUTINE', prm('SCRIPT_SUBROUTINE', orig))] if orig else []))
        start = script(start_name, 'OnCreate wrapper: trap first if the upgrade is done, otherwise the original orders',
                       [[upgraded('Upgrade_SupW_RangerTrap'), ready(TRAP)]],
                       [act('TEAM_EXECUTE_SEQUENTIAL_SCRIPT', prm('TEAM', TEAM), prm('SCRIPT', seq_name))])
        if orig:
            el = act('CALL_SUBROUTINE', prm('SCRIPT_SUBROUTINE', orig))
            el.chunk = 'ScriptActionFalse'
            start.items.append(el)
        trap_group.items += [start, seq]
        wrapped[orig] = start_name
    setkey(d, 'teamOnCreateScript', T.D_ASCII, wrapped[orig])
    changes.append('%s: OnCreate %r -> %r' % (name, orig, wrapped[orig]))
sl.items.append(trap_group)
changes.append('NEW script group %s: %d scripts' % (trap_group.name, len(trap_group.items)))

# Burton raid scripts hunted with the old demo-charge button (SupW Burton no longer has it): plain hunt instead
def find_script(items, name):
    for it in items:
        if isinstance(it, T.Group):
            r = find_script(it.items, name)
            if r:
                return r
        elif isinstance(it, T.Script) and it.name == name:
            return it
for sname in ('USA Commando Raid Sequence', 'USA Commando Orders'):
    s_ = find_script(sl.items, sname)
    for j, it in enumerate(s_.items):
        if isinstance(it, T.Cond) and it.name == 'TEAM_HUNT_WITH_COMMAND_BUTTON':
            hunt = act('TEAM_HUNT', prm('TEAM', TEAM))
            hunt.chunk = it.chunk
            s_.items[j] = hunt
            changes.append('%s: hunt-with-demo-charge -> plain hunt' % sname)


# ================================================================ balance: steady attacks, max 3 superweapons
# Armor groups get their own build windows (instead of "only while _ATTACK_WAVE == n") and lower money gates,
# so they keep coming; older groups retire as heavier ones arrive.  Normal/Hard only, like the originals.
bal = T.Group()
bal.name, bal.active, bal.subroutine = 'SW Build Conditions - Armor', 1, 0

def wave_cond(name, lo, hi, credits):
    c_ = [cond('COUNTER', prm('COUNTER', '_ATTACK_WAVE'), prm('COMPARISON', i=3), prm('INT', i=lo))]
    if hi is not None:
        c_.append(cond('COUNTER', prm('COUNTER', '_ATTACK_WAVE'), prm('COMPARISON', i=1), prm('INT', i=hi)))
    c_ += [cond('PLAYER_HAS_CREDITS', prm('INT', i=credits), prm('COMPARISON', i=0), prm('SIDE', ME)),
           cond('FLAG', prm('FLAG', '_ALLOW_BUILD'), prm('BOOLEAN', i=1))]
    s_ = script(name, 'Production condition: attack wave %d%s and more than %d credits'
                % (lo, ('-%d' % hi) if hi is not None else '+', credits), [c_],
                [act('TEAM_GUARD', prm('TEAM', TEAM))])
    s_.easy = 0
    bal.items.append(s_)
    return name

windows = [  # team, first wave, last wave (None = rest of game), credits
    ('SW 1W Assault Drones', 1, 3, 800),
    ('SW 2W Suppressors',    2, 4, 1500),
    ('SW 3W Ion Assault',    3, 4, 2000),
    ('SW 4W Armor Center',   4, None, 2500),
    ('SW 4W Drone Raid',     4, 4, 2000),
    ('SW 5W Heavy Armor',    5, None, 3000),
    ('SW 5W Armor Flank',    5, None, 2500),
]
for tname, lo, hi, credits in windows:
    cname = wave_cond('_SW_%s' % tname[3:].upper().replace(' ', '_'), lo, hi, credits)
    setkey(team(tname), 'teamProductionCondition', T.D_ASCII, cname)
    changes.append('%s: production %s (waves %d-%s, credits > %d)' % (tname, cname, lo, hi or 'end', credits))
setkey(team('SW 5W Heavy Armor'), 'teamMaxInstances', T.D_INT, 1)
changes.append('SW 5W Heavy Armor: max instances 2 -> 1')
sl.items.append(bal)

# Superweapons: at most 3 Particle Cannon Uplinks on Normal/Hard.
UPLINK = 'SupW_AmericaParticleCannonUplink'
for sname in ('USA Particle Cannon Uplink - H', 'USA Particle Cannon Uplink 2 - H', 'USA Particle Cannon Uplink 3 - H'):
    s_ = find_script(sl.items, sname)
    for it in s_.items:
        if isinstance(it, T.OrCond):
            it.conds.append(cond('PLAYER_HAS_OBJECT_COMPARISON', prm('SIDE', ME), prm('COMPARISON', i=0),
                                 prm('INT', i=3), prm('OBJECT_TYPE', UPLINK)))
    changes.append('%s: + only while fewer than 3 uplinks' % sname)
s_ = find_script(sl.items, 'USA Particle Cannon Uplink 4 - H')
s_.active = 0
changes.append('USA Particle Cannon Uplink 4 - H: disabled')
s_ = find_script(sl.items, 'SW USA Base Expand - PCUS + power')
before = len(s_.items)
for it in list(s_.items):
    if isinstance(it, T.Cond) and any(p.s == UPLINK for p in it.params):
        s_.items.remove(it)
        changes.append('SW USA Base Expand - PCUS + power: removed %s (%s)' % (it.name, UPLINK))
assert len(s_.items) == before - 1

# ================================================================ Burton drives Assault Drones, joins the armor late
# "[Skirmish]Drive <Vehicle> with <Rider>" is an engine alias for TEAM_ENTER_NAMED (ScriptActions.cpp):
# Burton boards the nearest drone of his own team; the drone kicks its Missile Defender out.
BURTON = 'SupW_AmericaInfantryColonelBurton'
DRIVE = '[Skirmish]Drive %s with %s' % (DRONE, BURTON)
at_home = lambda tn: cond('TEAM_INSIDE_AREA_PARTIALLY', prm('TEAM', tn), prm('TRIGGER_AREA', '[Skirmish]MyOuterPerimeter'),
                          prm('SURFACES_ALLOWED', i=3))
g.items.append(script('SW Burton Drives A Drone',
                      'Team hook (armor/drone groups): if Burton is in this group on foot, he takes over one of its Assault Drones',
                      [[cond('TEAM_HAS_UNITS', prm('TEAM', TEAM))]],
                      [act('TEAM_ENTER_NAMED', prm('TEAM', TEAM), prm('UNIT', DRIVE))]))
JOIN = {}
for target in ('SW 4W Drone Raid', 'SW 5W Heavy Armor', 'SW 4W Armor Center', 'SW 5W Armor Flank'):
    sname = 'SW Burton Join ' + target[3:]
    g.items.append(script(sname, 'Team hook (Burton): join %s while it is still at home' % target,
                          [[cond('TEAM_HAS_UNITS', prm('TEAM', target)), at_home(target)]],
                          [act('TEAM_MERGE_INTO_TEAM', prm('TEAM', TEAM), prm('TEAM', target))]))
    JOIN[target] = sname
changes.append('NEW scripts: SW Burton Drives A Drone, ' + ', '.join(JOIN.values()))

edit('SW 4W Armor Center', 7, DRONE, 1, 1, None)
edit('SW 5W Heavy Armor', 7, DRONE, 1, 2, HUMVEE)
for t_ in ('SW 4W Drone Raid', 'SW 4W Armor Center', 'SW 5W Heavy Armor', 'SW 5W Armor Flank'):
    add_hook(t_, 'SW Burton Drives A Drone')
    add_hook(t_, 'SW Burton Shield')          # Burton's own team hooks are gone once he merges

# wave 4 Burton: ride with the Drone Raid when it is at home, otherwise his usual commando raid
add_hook('USA H 4TH Wave Burton. 3', JOIN['SW 4W Drone Raid'])
# wave 5 Burton: no solo raids any more - wait at the base and go with the heavy armor
b5 = team('USA H 5TH Wave Burton. 3')
setkey(b5, 'teamOnCreateScript', T.D_ASCII, 'USA Guard Base Outer')
b5[:] = [x for x in b5 if not (x[0].startswith('teamGenericScriptHook') and x[2] == 'USA Burton Under Attack')]
for t_ in ('SW 5W Heavy Armor', 'SW 4W Armor Center', 'SW 5W Armor Flank'):
    add_hook('USA H 5TH Wave Burton. 3', JOIN[t_])
changes.append('USA H 5TH Wave Burton. 3: OnCreate commando raid -> guard base; no "Burton Under Attack" solo hunt')

# ================================================================ upgrades (Normal/Hard)
# AI_PLAYER_BUILD_UPGRADE ignores requests that are already queued/done or can't be afforded, so these scripts
# simply retry every 10 s.  It also ignores OBJECT upgrades - those go through "use button" on the units/buildings.
ESC = lambda n: cond('COUNTER', prm('COUNTER', '_ESCALATION'), prm('COMPARISON', i=3), prm('INT', i=n))
WAVE = lambda n: cond('COUNTER', prm('COUNTER', '_ATTACK_WAVE'), prm('COMPARISON', i=3), prm('INT', i=n))
CREDITS = lambda n: cond('PLAYER_HAS_CREDITS', prm('INT', i=n), prm('COMPARISON', i=0), prm('SIDE', ME))
HAS = lambda n, thing: cond('PLAYER_HAS_OBJECT_COMPARISON', prm('SIDE', ME), prm('COMPARISON', i=3), prm('INT', i=n),
                            prm('OBJECT_TYPE', thing))
BUY = lambda up: act('AI_PLAYER_BUILD_UPGRADE', prm('SIDE', ME), prm('UPGRADE', up))
SC, BARRACKS = 'SupW_AmericaStrategyCenter', 'SupW_AmericaBarracks'

ug = T.Group()
ug.name, ug.active, ug.subroutine = 'SW Upgrades', 1, 0
def upgrade_script(name, comment, ors, up):
    s_ = script(name, comment, ors, [BUY(up)])
    s_.subroutine, s_.easy, s_.delay = 0, 0, 10
    ug.items.append(s_)
upgrade_script('SW Upgrade Ranger Trap', 'Early and cheap: every new Ranger lays a trap at a base entrance',
               [[HAS(1, BARRACKS), ESC(4), CREDITS(1000)]], 'Upgrade_SupW_RangerTrap')
upgrade_script('SW Upgrade Missile Defender EMP Shells', 'Once he fields a few Missile Defenders',
               [[HAS(4, 'SupW_AmericaInfantryMissileDefender'), WAVE(2), CREDITS(1500)]],
               'Upgrade_Supw_MissileDefenderEMPShells')
upgrade_script('SW Upgrade EMP Improved', 'Better EMP weapons for the tank army (wave 3+)',
               [[HAS(1, SC), WAVE(3), CREDITS(2500)]], 'Upgrade_SupW_EMPImproved')
upgrade_script('SW Upgrade EMP Shield', 'Drone/Burton health and shields, once he has drones or Burton',
               [[HAS(1, SC), WAVE(3), CREDITS(1750), HAS(2, DRONE)],
                [HAS(1, SC), WAVE(3), CREDITS(1750), HAS(2, 'SupW_AmericaVehicleSentryDrone')],
                [HAS(1, SC), WAVE(3), CREDITS(1750), HAS(1, BURTON)]], 'Upgrade_SupW_EMPShield')
upgrade_script('SW Upgrade EMP Armor', 'Expensive armor upgrade for the whole army (wave 4+)',
               [[HAS(1, SC), WAVE(4), CREDITS(3000)]], 'Upgrade_SupW_EMPArmor')
upgrade_script('SW Upgrade Base Defense Auto Repair', 'Only once there are a few base defenses to repair',
               [[HAS(1, SC), WAVE(4), CREDITS(2500), HAS(2, 'SupW_AmericaPatriotBattery')],
                [HAS(1, SC), WAVE(4), CREDITS(2500), HAS(2, 'SupW_AmericaFireBase')]],
               'Upgrade_SupW_BaseDefensesAutoRepair')
sl.items.append(ug)
changes.append('NEW script group SW Upgrades: ' + ', '.join(x.name for x in ug.items))

# Subduer Afterburner Pods (object upgrade, bought per Subduer through its own button)
PODS = 'SupW_Command_SubduerAfterburnerPodsUpgrade'
g.items.append(script('SW Subduer Afterburner Pods',
                      'Team hook: each Subduer buys its rocket pods when there is money (no-op once it has them)',
                      [[CREDITS(2000)]], [use(PODS)]))
for t_ in ('SW 4W Armor Center', 'SW 5W Heavy Armor'):
    add_hook(t_, 'SW Subduer Afterburner Pods')

# Subduer Static Burst (FIRE_WEAPON, SECONDARY, NEED_TARGET_POS). The engine alias "[Skirmish]InRange <KindOf>..."
# makes each Subduer with a reloaded secondary fire at the best enemy inside that weapon's range:
# HUGE_VEHICLE first, then VEHICLE, then INFANTRY; no friendly splash; it resumes its team order afterwards.
BURST = 'SupW_Command_SubduerStaticBurst'
g.items.append(script('SW Subduer Static Burst',
                      'Team hook: Static Burst on enemies in range, big vehicles > vehicles > infantry (engine alias, per Subduer, only when reloaded)',
                      [[cond('TEAM_HAS_UNITS', prm('TEAM', TEAM))]],
                      [act('TEAM_ALL_USE_COMMANDBUTTON_ON_NEAREST_OBJECTTYPE', prm('TEAM', TEAM),
                           prm('COMMANDBUTTON_ALL_ABILITIES', BURST),
                           prm('OBJECT_TYPE', '[Skirmish]InRange HUGE_VEHICLE VEHICLE INFANTRY'))]))
for t_ in ('SW 4W Armor Center', 'SW 5W Heavy Armor'):
    add_hook(t_, 'SW Subduer Static Burst')

# Old vanilla USA upgrade scripts: nothing SupW owns sells these any more -> switch them off
for sname in ('USA Upgrade to TOW', 'USA Upgrade to Sentry Dron Gun', 'USA Upgrade Supply Lines',
              'USA Upgrade Drone Armor', 'USA Upgrade Chemical Suit', 'USA Upgrade Laser Guided Missiles',
              'USA Upgrade Bunker Busters', 'USA Upgrade Countermeasures', 'USA Upgrade Advanced Training',
              'USA Upgrade Comanche Rocket Pods', 'USA Check AA Upg', 'USA Check AA Upg C',
              'USA CT - Infantry Upgrades', 'USA CT - Air Upgrades', 'USA CT - Base Def Upgrades'):
    s_ = find_script(sl.items, sname)
    assert s_ is not None, sname
    s_.active = 0
changes.append('disabled 15 vanilla USA upgrade scripts (TOW, drone gun, supply lines, chem suits, air upgrades, ...)')

# Control rods: the SupW power plant only has the SupW button
def walk_scripts(items):
    for it in items:
        if isinstance(it, T.Group):
            yield from walk_scripts(it.items)
        elif isinstance(it, T.Script):
            yield it
n_rods = 0
for s_ in walk_scripts(sl.items):
    for it in s_.items:
        for c_ in (it.conds if isinstance(it, T.OrCond) else [it]):
            if isinstance(c_, T.Cond):
                for p_ in c_.params:
                    if p_.s == 'Command_UpgradeAmericaAdvancedControlRods':
                        p_.s = 'SupW_Command_UpgradeAmericaAdvancedControlRods'
                        n_rods += 1
s_ = find_script(sl.items, 'USA Upgrade Power Plant - E')
for j, it in enumerate(s_.items):
    if isinstance(it, T.Cond) and it.name == 'AI_PLAYER_BUILD_UPGRADE':
        s_.items[j] = act('TEAM_USE_COMMANDBUTTON_ABILITY', prm('TEAM', 'teamSkirmishAmericaSuperWeaponGeneral'),
                          prm('COMMANDBUTTON_ALL_ABILITIES', 'SupW_Command_UpgradeAmericaAdvancedControlRods'))
        n_rods += 1
changes.append('control rods: %d references switched to SupW_Command_UpgradeAmericaAdvancedControlRods' % n_rods)

# ================================================================ cliff spotters (Sentry Drones on high ground)
SENTRY = 'SupW_AmericaVehicleSentryDrone'
spot = script('SW Spotters To High Ground',
              'OnCreate: every drone drives to its own high-ground spot overlooking our approach paths and parks '
              '(stealthed when still, detects stealth)', [[cond('CONDITION_TRUE')]],
              [act('MOVE_TEAM_TO', prm('TEAM', TEAM), prm('WAYPOINT', '[Skirmish]MyVantagePoint'))])
g.items.append(spot)
new_team(GUARD_TEMPLATE, 'SW Cliff Spotters', '_USA_2ND_WAVE_H', 105, 1,
         [(SENTRY, 1, 2)], 'SW Spotters To High Ground', [],
         'Sentry Drones parked on cliffs over our approach paths for vision and stealth detection')
setkey(team('SW Cliff Spotters'), 'teamIsAIRecruitable', T.D_BOOL, 0)
setkey(team('SW Cliff Spotters'), 'teamProductionCondition', T.D_ASCII,
       wave_cond('_SW_CLIFF_SPOTTERS', 2, None, 1000))
changes.append('SW Cliff Spotters: production _SW_CLIFF_SPOTTERS (waves 2-end, credits > 1000), not recruitable')
# ================================================================ EMP Blast superweapon (replaces the Particle Cannon)
# The Singularity Cannon (SupW_AmericaParticleCannonUplink) now carries SupW_EMPBlast; the old fire script asked
# for SuperweaponParticleUplinkCannon, which SupW no longer has, so it never fired.
s_ = find_script(sl.items, 'USA Fire Particle Cannon')
s_.name = 'SW Fire EMP Blast'
s_.comment = 'Fire the EMP Blast at the enemy\'s most valuable area (units + buildings) when ready, 5-15 s apart'
n_emp = 0
for it in s_.items:
    for c_ in (it.conds if isinstance(it, T.OrCond) else [it]):
        for p_ in c_.params:
            if p_.s == 'SuperweaponParticleUplinkCannon':
                p_.s = 'SupW_EMPBlast'
                n_emp += 1
assert n_emp == 2, n_emp
changes.append('USA Fire Particle Cannon -> SW Fire EMP Blast (SupW_EMPBlast, ready + fire)')

# ================================================================ general powers
DEFTEAM = 'teamSkirmishAmericaSuperWeaponGeneral'   # holds the Command Center (power source), like vanilla Frenzy
TARGETS = 'SW Power Targets'                        # object list of own tanks for the friendly powers
SPTIMER = 'SW Next Power'
READY_SP = lambda sp: cond('SKIRMISH_SPECIAL_POWER_READY', prm('SIDE', ME), prm('SPECIAL_POWER', sp))
FIRE_SP = lambda sp: act('SKIRMISH_FIRE_SPECIAL_POWER_AT_MOST_COST', prm('SIDE', ME), prm('SPECIAL_POWER', sp))
ON_OWN = lambda button, target: act('TEAM_ALL_USE_COMMANDBUTTON_ON_NEAREST_OBJECTTYPE', prm('TEAM', DEFTEAM),
                                    prm('COMMANDBUTTON_ALL_ABILITIES', button), prm('OBJECT_TYPE', target))
LAUNCH = lambda: cond('FLAG', prm('FLAG', '_LAUNCH_ATTACK'), prm('BOOLEAN', i=1))
TIMER_UP = lambda: cond('TIMER_EXPIRED', prm('COUNTER', SPTIMER))
RESET_TIMER = lambda: act('SET_RANDOM_MSEC_TIMER', prm('COUNTER', SPTIMER), T.Param(PT('REAL'), 0, 10.0, ''),
                          T.Param(PT('REAL'), 0, 25.0, ''))

pg = T.Group()
pg.name, pg.active, pg.subroutine = 'SW General Powers', 1, 0
def power_script(name, comment, ors, actions, every, oneshot=0):
    s_ = script(name, comment, ors, actions, oneshot=oneshot)
    s_.subroutine, s_.delay = 0, every
    pg.items.append(s_)

power_script('SW Power Targets List', 'Own tanks the friendly powers (EMP Field, Combat Drones) are aimed at',
             [[cond('CONDITION_TRUE')]],
             [act('OBJECTLIST_ADDOBJECTTYPE', prm('OBJECT_TYPE_LIST', TARGETS), prm('OBJECT_TYPE', u))
              for u in (SUPP, ION, SUBD, AEGIS, NEXUS, MICRO, HUMVEE)] +
             [act('SET_MILLISECOND_TIMER', prm('COUNTER', SPTIMER), T.Param(PT('REAL'), 0, 1.0, ''))], 0, oneshot=1)
# attack powers: enemy's most valuable area, 10-25 s apart from each other
for name, sp, comment in (('SW Fire Unstable Energy', 'SupW_UnstableEnergy', 'Offensive energy strike'),
                          ('SW Fire EMP Pulse', 'SupW_SuperweaponEMPPulse', 'B52 EMP pulse bomb, disables units'),
                          ('SW Fire EMP Zone', 'SupW_SuperweaponEMPZone', 'B52 EMP zone bomb, disables structures')):
    power_script(name, comment + ' at the enemy\'s most valuable area', [[READY_SP(sp), TIMER_UP()]],
                 [FIRE_SP(sp), RESET_TIMER()], 3)
power_script('SW Fire EMP Mines', 'SPECIAL_CLUSTER_MINES enum: the engine mines our own base entrances (defensive)',
             [[READY_SP('SupW_SuperweaponEMPMines')]], [FIRE_SP('SupW_SuperweaponEMPMines')], 5)
# friendly powers, like vanilla Frenzy: on the own tank nearest the base when an attack launches
power_script('SW EMP Field On Army', 'Empower buff/heal on the army gathering to attack',
             [[READY_SP('SupW_EMPField'), LAUNCH()]], [ON_OWN('Command_EMPField', TARGETS)], 2)
power_script('SW Combat Drones On Army', 'A combat drone for every vehicle of the army gathering to attack',
             [[READY_SP('SupW_CombatDrones'), LAUNCH()]], [ON_OWN('Command_CombatDrones', TARGETS)], 2)
power_script('SW Power Drone', 'Drop a +5 power drone at the Command Center when spare power is low',
             [[READY_SP('SupW_SuperweaponPowerDrone'),
               cond('PLAYER_EXCESS_POWER_COMPARE_VALUE', prm('SIDE', ME), prm('COMPARISON', i=0), prm('INT', i=5))]],
             [ON_OWN('SupW_Command_PowerDrone', 'SupW_AmericaCommandCenter')], 5)
# rank-1 science Rapid Fire (SupW_SCIENCE_InfantryRange): build its Strategy Center upgrade unit, which grants
# Upgrade_Supw_InfantryAttackSpeed. canMakeUnit checks science, money and the builder's command set (only the
# Strategy Center has the button, and it is gone from the command set once the upgrade is done).
power_script('SW Rapid Fire Training', 'Buy the Rapid Fire upgrade unit at the Strategy Center (the button only works once the science is learned)',
             [[HAS(1, 'SupW_AmericaStrategyCenter'), CREDITS(1200)]],
             [act('TEAM_USE_COMMANDBUTTON_ABILITY', prm('TEAM', DEFTEAM),
                  prm('COMMANDBUTTON_ALL_ABILITIES', 'SupW_Command_ConstructMissileDefenderRangeUpgradeUnit'))], 10)
# PLAYER_ACQUIRED_SCIENCE is a one-time event (ScriptEngine::isScienceAcquired removes it), so it can't gate a retrying
# script; canMakeUnit checks the science instead. Stop retrying once the upgrade exists.
power_script('SW Rapid Fire Done', 'Stop SW Rapid Fire Training once the upgrade is done',
             [[cond('PLAYER_BUILT_UPGRADE', prm('SIDE', ME), prm('UPGRADE', 'Upgrade_Supw_InfantryAttackSpeed'))]],
             [act('DISABLE_SCRIPT', prm('SCRIPT', 'SW Rapid Fire Training'))], 10, oneshot=1)
sl.items.append(pg)
changes.append('NEW script group SW General Powers: ' + ', '.join(x.name for x in pg.items))

# vanilla USA powers the SupW Command Center doesn't have; MOAB science would cost $4000 for nothing
for sname in ('USA Upgrade MOAB', 'USA CIA Fire', 'USAS Fuel Air Bomb Fire - H', 'USAS MOAB Fire - H',
              'USA Spectre Fire - H', 'USA A10 Fire - H', 'USA Para Fire', 'USA Spy Drone Fire'):
    s_ = find_script(sl.items, sname)
    assert s_ is not None, sname
    s_.active = 0
changes.append('disabled vanilla power scripts (MOAB science purchase, CIA, Fuel Air, MOAB, Spectre, A10, Para, Spy Drone)')

# ================================================================ Fire Base only after a finished power plant
# SupW_AmericaFireBase needs Prerequisites Object = SupW_AmericaPowerPlant. "USA Firebase on front" only waited for
# the Barracks, so with fast Barracks it queued the Fire Base (a priority build) before any power plant existed;
# buildObjectNow then failed every time and the priority entry blocked all other building (seen 07/12, player 4).
# BUILT_BY_PLAYER counts finished buildings only (countObjectsByThingTemplate ignores under construction).
s_ = find_script(sl.items, 'USA Firebase on front')
for it in s_.items:
    if isinstance(it, T.OrCond):
        it.conds.append(cond('BUILT_BY_PLAYER', prm('OBJECT_TYPE', 'SupW_AmericaPowerPlant'), prm('SIDE', ME)))
changes.append('USA Firebase on front: + only once a power plant is finished')

# ================================================================ power (power plants give 200% with control rods)
# Consumers (SupW_Buildings.ini 07/12): Uplink -15, Supply Drop Zone -4, Patriot / Fire Base -3, Strategy Center -2,
# Supply Center / War Factory / Airfield -1; power plant +5 (+5 more with control rods), Power Drone +5.
# A full base needs ~120. The vanilla chain builds plants 3-9 once each, then one per 40 s below 110 %; Easy has
# only two plant scripts, and nothing plans ahead for the uplinks.
PP, SC_, UPL = 'SupW_AmericaPowerPlant', 'SupW_AmericaStrategyCenter', 'SupW_AmericaParticleCannonUplink'
RODS = act('TEAM_USE_COMMANDBUTTON_ABILITY', prm('TEAM', DEFTEAM),
           prm('COMMANDBUTTON_ALL_ABILITIES', 'SupW_Command_UpgradeAmericaAdvancedControlRods'))
real = lambda v: T.Param(PT('REAL'), 0, float(v), '')
cnt = lambda op, n, thing: cond('PLAYER_HAS_OBJECT_COMPARISON', prm('SIDE', ME), prm('COMPARISON', i=op), prm('INT', i=n),
                                prm('OBJECT_TYPE', thing))
LT, GE = 0, 3
ratio_lt = lambda pct: cond('PLAYER_POWER_COMPARE_PERCENT', prm('SIDE', ME), prm('COMPARISON', i=LT), prm('INT', i=pct))
excess = lambda op, kw: cond('PLAYER_EXCESS_POWER_COMPARE_VALUE', prm('SIDE', ME), prm('COMPARISON', i=op), prm('INT', i=kw))
timer_up = lambda name: cond('TIMER_EXPIRED', prm('COUNTER', name))
set_timer = lambda name, sec: act('SET_MILLISECOND_TIMER', prm('COUNTER', name), real(sec))
built_pp = lambda: cond('BUILT_BY_PLAYER', prm('OBJECT_TYPE', PP), prm('SIDE', ME))

wg = T.Group()
wg.name, wg.active, wg.subroutine = 'SW Power', 1, 0
def power_rule(name, comment, ors, timer, delay):
    """Two scripts sharing one timer: next free build-list power plant while there are fewer than 8 (the SupW
    build list has 8 spots inside the base), otherwise one more on the flank."""
    for suffix, where, act_ in ((' - Build List', cnt(LT, 8, PP), act('SKIRMISH_BUILD_BUILDING', prm('OBJECT_TYPE', PP))),
                                (' - Flank', cnt(GE, 8, PP), act('SKIRMISH_BUILD_STRUCTURE_FLANK', prm('OBJECT_TYPE', PP)))):
        s_ = script(name + suffix, comment, [list(o) + [where, timer_up(timer)] for o in ors],
                    [act_, set_timer(timer, delay), RODS])
        s_.subroutine, s_.delay = 0, 5
        wg.items.append(s_)
s_ = script('SW Power Timers', 'Start the SW Power timers', [[cond('CONDITION_TRUE')]],
            [set_timer('SW Power Keeper', 1), set_timer('SW Uplink Power', 1)], oneshot=1)
s_.subroutine = 0
wg.items.append(s_)
power_rule('SW Power Keeper', 'One more power plant (+ control rods) whenever the power ratio drops below 120 %, every 30 s',
           [[built_pp(), ratio_lt(120)], [built_pp(), cond('PLAYER_HAS_NO_POWER', prm('SIDE', ME))]], 'SW Power Keeper', 30)
power_rule('SW Power For Uplink', 'Build power ahead of the next Singularity Cannon (-15): fewer than 15 spare, every 25 s',
           [[cond('BUILT_BY_PLAYER', prm('OBJECT_TYPE', SC_), prm('SIDE', ME)), cnt(LT, 3, UPL),
             cond('COUNTER', prm('COUNTER', '_ESCALATION'), prm('COMPARISON', i=GE), prm('INT', i=70)), excess(LT, 15)]],
           'SW Uplink Power', 25)
sl.items.append(wg)
changes.append('NEW script group SW Power: ' + ', '.join(x.name for x in wg.items))

for sname in ('USA Particle Cannon Uplink - E', 'USA Particle Cannon Uplink - H', 'USA Particle Cannon Uplink 2 - H',
              'USA Particle Cannon Uplink 3 - H'):
    s_ = find_script(sl.items, sname)
    assert s_ is not None, sname
    for it in s_.items:
        if isinstance(it, T.OrCond):
            it.conds.append(excess(GE, 15))
    changes.append('%s: + only with at least 15 spare power' % sname)

# ================================================================ no infantry for Fire Bases
# SupW_AmericaFireBase has no container module, so the vanilla "Fire Base Units" teams (3 Missile Defenders +
# a Ranger/Pathfinder whose OnCreate walks to the nearest Fire Base and garrisons) only wander off and
# garrison something else. Max instances 0 = never built (AIPlayer: countTeamInstances() >= m_maxInstances).
for tname in ('USA H Fire Base VERY Units early 3. ', 'USA H Fire Base Units early 3. ', 'USA H Fire Base Units 2. 3',
              'USA H Fire Base Units 2. 3. 1', 'USA H Fire Base Units 2. 3. 1. 1'):
    d = team(tname)
    assert [v for k, t_, v in d if k == 'teamOwner'] == [OWNER], tname
    setkey(d, 'teamMaxInstances', T.D_INT, 0)
    changes.append('%r: max instances -> 0 (Fire Bases take no infantry)' % tname)

# ================================================================ riders for Humvees and Resonators (not Burton)
# Humvee and Resonator (SupW_AmericaTankAvenger) hold 1 infantry each (they need KindOf TRANSPORT in the INI,
# TEAM_LOAD_TRANSPORTS only counts KINDOF_TRANSPORT members as transports).
# 1) every attacking team that has them gets enough infantry for every seat (Missile Defenders when the team has
#    no infantry slot yet), 2) the team boards right after it is built (sequential: load, wait, then the old
#    OnCreate orders), 3) Burton never boards: the teams he can join use attack sequences without the reload,
#    and he only joins a 4W team once its riders are aboard.
MD, PF = 'SupW_AmericaInfantryMissileDefender', 'SupW_AmericaInfantryPathfinder'
RIDE_IN = ('SupW_AmericaVehicleHumvee', 'SupW_AmericaTankAvenger')
RIDERS = (MD, PF, RANGER)          # top-up order; Burton is never added
NOT_ATTACKERS = ('USA Air Defender 2. 3', 'SW Lazer Guard')
BURTON_HOSTS = {'SW 4W Drone Raid': '_SW_4W_DRONE_RAID_ABOARD', 'SW 4W Armor Center': '_SW_4W_ARMOR_CENTER_ABOARD',
                'SW 5W Heavy Armor': None, 'SW 5W Armor Flank': None}
load = lambda: act('TEAM_LOAD_TRANSPORTS', prm('TEAM', TEAM))
call = lambda n: act('CALL_SUBROUTINE', prm('SCRIPT_SUBROUTINE', n))
run_seq = lambda n: act('TEAM_EXECUTE_SEQUENTIAL_SCRIPT', prm('TEAM', TEAM), prm('SCRIPT', n))
set_flag = lambda n, b: act('SET_FLAG', prm('FLAG', n), prm('BOOLEAN', i=b))
flag_is = lambda n, b: cond('FLAG', prm('FLAG', n), prm('BOOLEAN', i=b))
gr = lambda d, k: T.team_get(d, k)

# SW 4W Armor Center uses all 7 unit slots, so there is no room for riders: its optional 0-2 Humvees go
d_ = team('SW 4W Armor Center')
hs = [i for i in range(1, 8) if slot_unit(d_, i) == HUMVEE]
assert len(hs) == 1
edit('SW 4W Armor Center', hs[0], '', 0, 0, expect_old=HUMVEE)
BURTON_HOSTS['SW 4W Armor Center'] = None

rg = T.Group()
rg.name, rg.active, rg.subroutine = 'SW Transport Riders', 1, 0
load_wrapped, board_seqs = {}, {}
def board_then(oc, flag, tag=None):
    # one sequential 'SW Board Then - X' per OnCreate script (per team when it also raises a Burton flag)
    tag = tag or oc.strip() or 'no orders'
    if (oc, flag) not in board_seqs:
        n = 'SW Board Then - ' + tag
        seq = [load()] + ([set_flag(flag, 1)] if flag else []) + ([call(oc)] if oc else [])
        rg.items.append(script(n, 'Sequential: board Humvees/Resonators (riders, never Burton), then '
                               + (repr(oc) if oc else 'nothing'), [], seq))
        board_seqs[(oc, flag)] = n
    return board_seqs[(oc, flag)]
for d in tm.teams:
    name = T.team_name(d)
    if gr(d, 'teamOwner') != OWNER or not gr(d, 'teamMaxInstances') or name in NOT_ATTACKERS:
        continue
    slots = [(i, gr(d, 'teamUnitType%d' % i) or '', gr(d, 'teamUnitMinCount%d' % i) or 0,
              gr(d, 'teamUnitMaxCount%d' % i) or 0) for i in range(1, 8)]
    t_min = sum(mn for i, u, mn, mx in slots if u in RIDE_IN)
    t_max = sum(mx for i, u, mn, mx in slots if u in RIDE_IN)
    if not t_max:
        continue
    i_min = sum(mn for i, u, mn, mx in slots if u in RIDERS)
    i_max = sum(mx for i, u, mn, mx in slots if u in RIDERS)
    if i_max < t_max:
        add_min, add_max = max(0, t_min - i_min), t_max - i_max
        own = [x for r in RIDERS for x in slots if x[1] == r and x[3] > 0]
        free = [x for x in slots if not x[1] or x[1] == '<none>' or x[3] == 0]
        if own:
            i, u, mn, mx = own[0]
            edit(name, i, u, mn + add_min, mx + add_max)
        else:
            assert free, 'no free unit slot in ' + name
            edit(name, free[0][0], MD, add_min, add_max)
    # board right after the team is built
    oc = gr(d, 'teamOnCreateScript') or ''
    flag = BURTON_HOSTS.get(name)
    key = (oc, flag)
    if key not in load_wrapped:
        if oc.startswith('SW Trap Start - '):
            # traps first (Rangers can't lay them from a seat), then board, then the old orders
            orig = oc[len('SW Trap Start - '):]
            then = find_script(sl.items, 'SW Trap Then - ' + orig)
            assert then is not None and not flag, oc
            pos = len(then.items) - 1 if getattr(then.items[-1], 'name', '') == 'CALL_SUBROUTINE' else len(then.items)
            then.items.insert(pos, load())
            seq_name = board_then(orig, None)
            start = find_script(sl.items, oc)
            for it in start.items:
                if getattr(it, 'chunk', '') == 'ScriptActionFalse' and it.name == 'CALL_SUBROUTINE':
                    it.params = run_seq(seq_name).params
                    it.tid, it.name = T.DB.actions['TEAM_EXECUTE_SEQUENTIAL_SCRIPT']['id'], 'TEAM_EXECUTE_SEQUENTIAL_SCRIPT'
            changes.append('%s / %s: + board transports before %r' % (then.name, oc, orig))
            load_wrapped[key] = oc
        else:
            tag = (name if flag else (oc.strip() or 'no orders'))
            seq_name, start_name = board_then(oc, flag, tag), 'SW Board Start - ' + tag
            rg.items.append(script(start_name, 'OnCreate wrapper: board the transports first',
                                   [[cond('CONDITION_TRUE')]],
                                   ([set_flag(flag, 0)] if flag else []) + [run_seq(seq_name)]))
            load_wrapped[key] = start_name
    if load_wrapped[key] != oc:
        setkey(d, 'teamOnCreateScript', T.D_ASCII, load_wrapped[key])
        changes.append('%s: OnCreate %r -> %r' % (name, oc, load_wrapped[key]))

# Burton: joins a 4W team only once its riders are aboard; the flag drops again when the team is gone
for tname, flag in BURTON_HOSTS.items():
    if not flag:
        continue
    j = find_script(sl.items, 'SW Burton Join ' + tname[3:])
    assert j is not None, tname
    [o for o in j.items if isinstance(o, T.OrCond)][0].conds.append(flag_is(flag, 1))
    s_ = script('SW Riders Aboard Reset - ' + tname, 'Team %r is gone: its rebuild boards again before Burton joins' % tname,
                [[cond('TEAM_DESTROYED', prm('TEAM', tname)), flag_is(flag, 1)]], [set_flag(flag, 0)])
    s_.subroutine = 0
    rg.items.append(s_)
    changes.append('%s: + only when %s' % (j.name, flag))

# Burton's host teams attack without the reload (the riders are already in; a free seat would take Burton)
noload = {}
for tname in BURTON_HOSTS:
    d = team(tname)
    for k, t_, v in list(d):
        if not (k.startswith('teamGenericScriptHook') and v.startswith('USA Attack Sequence ')):
            continue
        if v not in noload:
            side = v[len('USA Attack Sequence '):]
            seq_old = find_script(sl.items, 'USA Attack Enemy Base ' + side)
            hook_old = find_script(sl.items, v)
            seq_new, hook_new = copy.deepcopy(seq_old), copy.deepcopy(hook_old)
            seq_new.name, hook_new.name = 'SW Attack Enemy Base %s No Boarding' % side, 'SW Attack Sequence %s No Boarding' % side
            seq_new.comment = 'Copy of %r without TEAM_LOAD_TRANSPORTS (Burton must not board)' % seq_old.name
            hook_new.comment = 'Copy of %r for teams Burton can join' % v
            seq_new.items = [it for it in seq_new.items if getattr(it, 'name', '') != 'TEAM_LOAD_TRANSPORTS']
            for it in hook_new.items:
                if getattr(it, 'name', '') == 'TEAM_EXECUTE_SEQUENTIAL_SCRIPT':
                    it.params = run_seq(seq_new.name).params
            rg.items += [hook_new, seq_new]
            noload[v] = hook_new.name
        setkey(d, k, T.D_ASCII, noload[v])
        changes.append('%s: hook %r -> %r' % (tname, v, noload[v]))
sl.items.append(rg)
changes.append('NEW script group %s: %d scripts' % (rg.name, len(rg.items)))

# ================================================================ dedicated trap Rangers (09/12)
# Ranger teams that only exist to lay traps: 2 Rangers, built once the trap upgrade is done, every 45 s in waves
# 1-3 and every 90 s later (with more money). Each lays its trap at a base entrance on one of our approach paths
# ("[Skirmish]MyDefensivePath"), then the team merges into the default team, so it no longer counts against
# max instances and the spent Rangers stay at the entrance (recruitable by later teams). Normal/Hard.
TRAPT = 'SW Trap Rangers'
tg = T.Group()
tg.name, tg.active, tg.subroutine = 'SW Trap Rangers', 1, 0
s_ = script('SW Trap Rangers Timer Start', 'Start the trap team timer', [[cond('CONDITION_TRUE')]],
            [set_timer('SW Trap Rangers', 1)], oneshot=1)
s_.subroutine = 0
tg.items.append(s_)
ALLOW = cond('FLAG', prm('FLAG', '_ALLOW_BUILD'), prm('BOOLEAN', i=1))
s_ = script('_SW_TRAP_RANGERS', 'Production condition: trap upgrade done, timer up; waves 1-3 with > 500 credits, '
            'later waves with > 1500', 
            [[upgraded('Upgrade_SupW_RangerTrap'), timer_up('SW Trap Rangers'), ALLOW, CREDITS(500),
              cond('COUNTER', prm('COUNTER', '_ATTACK_WAVE'), prm('COMPARISON', i=1), prm('INT', i=3))],
             [upgraded('Upgrade_SupW_RangerTrap'), timer_up('SW Trap Rangers'), ALLOW, CREDITS(1500), WAVE(4)]],
            [act('TEAM_GUARD', prm('TEAM', TEAM))])
s_.easy = 0
tg.items.append(s_)
s_ = script('SW Trap Rangers Orders', 'OnCreate: restart the timer (45 s early, 90 s from wave 4), then lay the traps',
            [[cond('COUNTER', prm('COUNTER', '_ATTACK_WAVE'), prm('COMPARISON', i=1), prm('INT', i=3))]],
            [set_timer('SW Trap Rangers', 45), run_seq('SW Trap Rangers Sequence')])
el = set_timer('SW Trap Rangers', 90); el.chunk = 'ScriptActionFalse'
el2 = run_seq('SW Trap Rangers Sequence'); el2.chunk = 'ScriptActionFalse'
s_.items += [el, el2]
tg.items.append(s_)
tg.items.append(script('SW Trap Rangers Sequence',
                       'Sequential: each Ranger lays his trap at a base entrance, then the team joins the default team',
                       [], [act('TEAM_USE_COMMANDBUTTON_ABILITY_AT_WAYPOINT', prm('TEAM', TEAM),
                                prm('COMMANDBUTTON_ALL_ABILITIES', TRAP), prm('WAYPOINT', '[Skirmish]MyDefensivePath')),
                            act('TEAM_MERGE_INTO_TEAM', prm('TEAM', TEAM), prm('TEAM', DEFTEAM))]))
sl.items.append(tg)
new_team(GUARD_TEMPLATE, TRAPT, '_SW_TRAP_RANGERS', 100, 2, [(RANGER, 2, 2)], 'SW Trap Rangers Orders', [],
         'Two Rangers that only lay EMP traps at base entrances, then stay there')
setkey(team(TRAPT), 'teamIsAIRecruitable', T.D_BOOL, 0)
changes.append('NEW script group SW Trap Rangers: ' + ', '.join(x.name for x in tg.items))

# ================================================================ more Strategy Centers, Aurora / Stealth Fighter targets (09/12)
# The SupW Strategy Center has no build limit and no battle plans any more.
def find_group(items, name):
    for it in items:
        if isinstance(it, T.Group):
            if it.name == name:
                return it
            r = find_group(it.items, name)
            if r:
                return r
bp = find_group(sl.items, 'USA Use Battle Plans')
assert bp is not None
bp.active = 0
changes.append('group USA Use Battle Plans: disabled (SupW Strategy Center has no battle plans)')

SCG = T.Group()
SCG.name, SCG.active, SCG.subroutine = 'SW Extra Strategy Centers', 1, 0
for n_, wave, credits in ((2, 4, 4000), (3, 5, 6000)):
    s_ = script('SW Strategy Center %d' % n_,
                'Strategy Center number %d once wave %d is reached and there are more than %d credits' % (n_, wave, credits),
                [[cond('BUILT_BY_PLAYER', prm('OBJECT_TYPE', SC), prm('SIDE', ME)), cnt(GE, n_ - 1, SC), cnt(LT, n_, SC),
                  WAVE(wave), CREDITS(credits), excess(GE, 5)]],
                [act('SKIRMISH_BUILD_STRUCTURE_FLANK', prm('OBJECT_TYPE', SC))])
    s_.subroutine, s_.easy, s_.delay = 0, 0, 20
    SCG.items.append(s_)
sl.items.append(SCG)
changes.append('NEW script group SW Extra Strategy Centers: 2nd (wave 4, > 4000) and 3rd (wave 5, > 6000), flank')

# Attack priorities by KindOf (SET_ATTACK_PRIORITY_KIND_OF: KindOfType index from KindOf.h, ZH build).
K_STRUCTURE, K_INFANTRY, K_VEHICLE, K_AIRCRAFT, K_HUGE, K_BASE_DEF = 7, 8, 9, 10, 11, 59
def prio_kind(pset, kind, value):
    return act('SET_ATTACK_PRIORITY_KIND_OF', prm('ATTACK_PRIORITY_SET', pset), prm('KIND_OF_PARAM', i=kind), prm('INT', i=value))
AURORA_P, STEALTH_P = 'SW Aurora Priority', 'SW Stealth Fighter Priority'
pg = T.Group()
pg.name, pg.active, pg.subroutine = 'SW Air Priorities', 1, 0
s_ = script('SW Air Priority Sets',
            'Auroras: base defenses, then vehicles and infantry (area damage + disable), buildings last. '
            'Stealth Fighters: heavy (HUGE_VEHICLE) units first, then vehicles. Later lines override earlier ones.',
            [[cond('CONDITION_TRUE')]],
            [act('SET_DEFAULT_ATTACK_PRIORITY', prm('ATTACK_PRIORITY_SET', AURORA_P), prm('INT', i=1)),
             prio_kind(AURORA_P, K_STRUCTURE, 1), prio_kind(AURORA_P, K_INFANTRY, 2500), prio_kind(AURORA_P, K_VEHICLE, 3000),
             prio_kind(AURORA_P, K_HUGE, 3500), prio_kind(AURORA_P, K_AIRCRAFT, 0), prio_kind(AURORA_P, K_BASE_DEF, 4500),
             act('SET_DEFAULT_ATTACK_PRIORITY', prm('ATTACK_PRIORITY_SET', STEALTH_P), prm('INT', i=1)),
             prio_kind(STEALTH_P, K_STRUCTURE, 1), prio_kind(STEALTH_P, K_INFANTRY, 500), prio_kind(STEALTH_P, K_VEHICLE, 3000),
             prio_kind(STEALTH_P, K_AIRCRAFT, 0), prio_kind(STEALTH_P, K_HUGE, 5000), prio_kind(STEALTH_P, K_BASE_DEF, 1500)],
            oneshot=1)
s_.subroutine = 0
pg.items.append(s_)
for pset, sname in ((AURORA_P, 'SW Apply Aurora Priority'), (STEALTH_P, 'SW Apply Stealth Fighter Priority')):
    pg.items.append(script(sname, 'Team hook: use %s' % pset, [[cond('TEAM_HAS_UNITS', prm('TEAM', TEAM))]],
                           [act('TEAM_APPLY_ATTACK_PRIORITY_SET', prm('TEAM', TEAM), prm('ATTACK_PRIORITY_SET', pset))],
                           oneshot=1))
sl.items.append(pg)

AURORA = 'SupW_AmericaJetAurora'
for d in tm.teams:
    name = T.team_name(d)
    if T.team_get(d, 'teamOwner') != OWNER or not T.team_get(d, 'teamMaxInstances'):
        continue
    if not any(T.team_get(d, 'teamUnitType%d' % i) == AURORA and (T.team_get(d, 'teamUnitMaxCount%d' % i) or 0) > 0
               for i in range(1, 8)):
        continue
    hooks = [(k, v) for k, t_, v in d if k.startswith('teamGenericScriptHook')]
    if name == 'SW H Dozer hunt team':
        continue   # keeps hunting dozers (USA Apply Raider Priority)
    swapped = False
    for k, v in hooks:
        if v == 'NeutralS Apply Alpha Priority':
            setkey(d, k, T.D_ASCII, 'SW Apply Aurora Priority'); swapped = True
    if not swapped:
        add_hook(name, 'SW Apply Aurora Priority')
    changes.append('%s: Auroras use %s' % (name, AURORA_P))

STEALTH = 'SupW_AmericaJetStealthFighter'
new_team('USA H 4W Alphas', 'SW Stealth Fighters', '_SW_STEALTH_FIGHTERS', 150, 1, [(STEALTH, 1, 2)], 'Aircraft Hunt',
         ['SW Apply Stealth Fighter Priority', 'USA Airfield Destroyed', 'USA Airfield Destroyed C'],
         '1-2 Stealth Fighters hunting heavy vehicles (their periodic disable)')
s_ = script('_SW_STEALTH_FIGHTERS', 'Production condition: wave 3+, an Airfield and more than 2000 credits',
            [[WAVE(3), HAS(1, 'SupW_AmericaAirfield'), CREDITS(2000), cond('FLAG', prm('FLAG', '_ALLOW_BUILD'), prm('BOOLEAN', i=1))]],
            [act('TEAM_GUARD', prm('TEAM', TEAM))])
s_.easy = 0
pg.items.append(s_)
changes.append('NEW script group SW Air Priorities: ' + ', '.join(x.name for x in pg.items))

# ================================================================ capture team 3.1: run its orders sequentially (09/12)
# Vanilla "USA Tech Building Capture" (OnCreate of "USA Tech Capture Team. 3. 1") uses SKIRMISH_WAIT_FOR_COMMANDBUTTON_
# AVAILABLE_ALL, which only works in a sequential script (debug builds assert, the wait is skipped). Its actions move
# to a sequential copy "SW Tech Building Capture Seq"; the original now just starts that copy for <This Team>.
tbc = find_script(sl.items, 'USA Tech Building Capture')
assert tbc is not None
seq_ = copy.deepcopy(tbc)
seq_.name = 'SW Tech Building Capture Seq'
seq_.comment = 'Sequential copy of "USA Tech Building Capture" (its button wait only works sequentially)'
seq_.items = [it for it in seq_.items if not isinstance(it, T.OrCond)]
# buy the capture upgrade first (like "USA Tech Capture Sequential"), so the wait can't hang forever
seq_.items.insert(0, act('AI_PLAYER_BUILD_UPGRADE', prm('SIDE', ME), prm('UPGRADE', 'Upgrade_InfantryCaptureBuilding')))
tbc.items = [it for it in tbc.items if isinstance(it, T.OrCond)] + [
    act('TEAM_EXECUTE_SEQUENTIAL_SCRIPT', prm('TEAM', TEAM), prm('SCRIPT', seq_.name))]
tbc.comment = 'Runs "SW Tech Building Capture Seq" sequentially (GeneralsMod)'
pos_ = None
def insert_after(items, target, new_item):
    for i_, it in enumerate(items):
        if it is target:
            items.insert(i_ + 1, new_item)
            return True
        if isinstance(it, T.Group) and insert_after(it.items, target, new_item):
            return True
    return False
assert insert_after(sl.items, tbc, seq_)
changes.append('USA Tech Building Capture: now starts sequential copy SW Tech Building Capture Seq')

# ================================================================ latch "upgrade completed" events into flags (09/12)
lg = T.Group()
lg.name, lg.active, lg.subroutine = 'SW Upgrade Done Flags', 1, 0
for up, flag in sorted(LATCHED.items()):
    s_ = script('SW Upgrade Done - ' + up, 'Latch the one-time PLAYER_BUILT_UPGRADE event into flag ' + flag,
                [[cond('PLAYER_BUILT_UPGRADE', prm('SIDE', ME), prm('UPGRADE', up))]],
                [act('SET_FLAG', prm('FLAG', flag), prm('BOOLEAN', i=1))], oneshot=1)
    s_.subroutine = 0
    lg.items.append(s_)
sl.items.insert(0, lg)
changes.append('NEW script group SW Upgrade Done Flags: ' + ', '.join(sorted(LATCHED)))

print('\n'.join(changes))
out_folder, out_scb = sys.argv[2], sys.argv[3]
T.to_folder(f, 'SkirmishScripts.scb (SupW vehicle update)', out_folder)
open(out_scb, 'wb').write(T.write_scb(f))
for w in T.check_model(f):
    if 'SuperWeapon' in w or any(n in w for n in by_name if n.startswith('SW ')):
        print('warning:', w)
