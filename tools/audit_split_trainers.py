#!/usr/bin/env python3
"""Audit Emerald trainer move sets and generate conservative, split-only edits.

Run against a bootstrap-patched English tree. No ROM input is required.
The only generated C data is sparse move substitutions, not full trainer teams.
"""
from __future__ import annotations
import argparse
import collections
import dataclasses
import json
import re
from pathlib import Path

PHYSICAL_TYPES = set("NORMAL FIGHTING FLYING POISON GROUND ROCK BUG GHOST STEEL".split())
# Keep fixed damage, traps, held-item tricks, charge/recharge, recoil, multi-hit,
# self-KO, variable power/type, and deliberate move combinations intact.
SAFE_EFFECTS = {
    "HIT", "BURN_HIT", "FREEZE_HIT", "PARALYZE_HIT", "POISON_HIT",
    "FLINCH_HIT", "HIGH_CRITICAL", "ALWAYS_HIT", "GUST", "THAW_HIT",
    "DEFENSE_DOWN_HIT", "SPECIAL_DEFENSE_DOWN_HIT", "ATTACK_DOWN_HIT",
    "SPEED_DOWN_HIT", "SP_ATK_DOWN_HIT", "CONFUSE_HIT", "TRI_ATTACK",
    "ALL_STATS_UP_HIT", "BLAZE_KICK", "FLINCH_MINIMIZE_HIT", "BRICK_BREAK",
}
# Do not upgrade a purposefully weak special-effect move to a generic nuke.
EXCLUDE_MOVES = {"MOVE_MUD_SLAP", "MOVE_THIEF", "MOVE_KNOCK_OFF", "MOVE_SACRED_FIRE",
                 "MOVE_AEROBLAST", "MOVE_SILVER_WIND", "MOVE_ANCIENT_POWER", "MOVE_NEEDLE_ARM",
                 "MOVE_CUT", "MOVE_FLASH", "MOVE_ROCK_SMASH"}
NATURE_ORDER = "HARDY LONELY BRAVE ADAMANT NAUGHTY BOLD DOCILE RELAXED IMPISH LAX TIMID HASTY SERIOUS JOLLY NAIVE MODEST MILD QUIET BASHFUL RASH CALM GENTLE SASSY CAREFUL QUIRKY".split()
DOMAIN_ORDER = ("frontier", "slateport", "verdanturf", "fallarbor", "brain", "npc", "hill")
FRONTIER_SYMBOLS = ["TOWER", "DOME", "PALACE", "ARENA", "FACTORY", "PIKE", "PYRAMID"]
HILL_MODES = ["Normal", "Variety", "Unique", "Expert", "JPDefault"]


def strip_comments(s):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", s, flags=re.S)


def braces(s, start):
    """Return text inside matching braces and end offset."""
    assert s[start] == "{"
    d = 1
    for i in range(start + 1, len(s)):
        if s[i] == "{": d += 1
        elif s[i] == "}":
            d -= 1
            if not d: return s[start + 1:i], i + 1
    raise ValueError("unterminated initializer")


def array(s, name):
    p = re.search(r"\b" + re.escape(name) + r"\s*\[[^;=]*?\]\s*=\s*\{", s)
    if not p:
        raise ValueError(f"array not found: {name}")
    return braces(s, p.end()-1)[0]


def items(s):
    # Iterate top-level initializer groups (designated or positional).
    p = 0
    while (a := s.find("{", p)) != -1:
        name = s[p:a].strip().strip(",").strip()
        b, p = braces(s, a)
        yield name, b


def field(s, key, default=None):
    m = re.search(r"\." + re.escape(key) + r"\s*=\s*([^,\n}]+)", s)
    return m.group(1).strip() if m else default


def fields_list(s, key):
    m = re.search(r"\." + re.escape(key) + r"\s*=\s*\{", s)
    if not m: return []
    return [x.strip() for x in braces(s, m.end()-1)[0].split(",") if x.strip()]


def define_ids(s, prefix):
    return {k:int(v) for k,v in re.findall(r"^#define\s+(" + prefix + r"\w+)\s+(\d+)\b", s, re.M)}


@dataclasses.dataclass
class Set:
    domain: str
    key: int       # Base key, 4 slots
    name: str
    species: str
    moves: list[str]
    level: int
    atk_ev: int = 0
    spa_ev: int = 0
    nature: str = "HARDY"
    custom: bool = True
    item: str = "ITEM_NONE"


@dataclasses.dataclass
class Move:
    category: str
    type: str
    power: int
    accuracy: int
    effect: str
    target: str
    secondary_chance: int = 0
    pp: int = 0

    @property
    def old_category(self):
        return "PHYSICAL" if self.type in PHYSICAL_TYPES else "SPECIAL"

    @property
    def ordinary(self):
        return (self.category in ("PHYSICAL", "SPECIAL") and self.power >= 20
                and self.effect in SAFE_EFFECTS and self.target in ("MOVE_TARGET_SELECTED", "MOVE_TARGET_BOTH"))


class Audit:
    def __init__(self, tree):
        self.tree = tree
        self.moves = {}
        self.species = {}
        self.levelup = {}
        self.tm = {}
        self.tutor = {}
        self.parents = collections.defaultdict(set)
        self.egg = {}
        self.breeding = {}
        self.verified_eggs = collections.defaultdict(set)
        self.typechart = {}
        self.sets = []
        self.changes = []
        self.whole_changes = []
        self.whole_metrics = []
        self.reports = []
        self.load()
        all_types=sorted(PHYSICAL_TYPES | {"FIRE","WATER","GRASS","ELECTRIC","PSYCHIC","ICE","DRAGON","DARK"})
        singles=[(t,) for t in all_types]
        duals=sorted({tuple(sorted(v[2])) for v in self.species.values() if len(v[2])==2 and v[2]<=set(all_types)})
        self.matchups=singles+singles+duals
        self.effect_vectors={t:tuple(self.typechart.get((t,defenders[0]),1)*
            (self.typechart.get((t,defenders[1]),1) if len(defenders)>1 else 1)
            for defenders in self.matchups) for t in all_types}

    def read(self, path):
        return strip_comments((self.tree / path).read_text())

    def load(self):
        self.typechart={(atk,defend):{"SUPER_EFFECTIVE":2,"NOT_EFFECTIVE":0.5,"NO_EFFECT":0}[kind]
            for atk,defend,kind in re.findall(r"TYPE_(\w+),\s*TYPE_(\w+),\s*TYPE_MUL_(SUPER_EFFECTIVE|NOT_EFFECTIVE|NO_EFFECT)",self.read("src/battle_main.c"))}
        cat = dict(re.findall(r"\[(MOVE_\w+)\]\s*=\s*MOVE_CATEGORY_(\w+)", self.read("src/data/move_categories.h")))
        for name, b in items(array(self.read("src/data/battle_moves.h"), "gBattleMoves")):
            n = re.search(r"MOVE_\w+", name)
            if n is None: continue
            m = n.group()
            self.moves[m] = Move(cat.get(m,"STATUS"),field(b,"type","TYPE_NORMAL")[5:],
                int(field(b,"power",0)),int(field(b,"accuracy",0)),field(b,"effect","EFFECT_HIT")[7:],field(b,"target","MOVE_TARGET_SELECTED"),int(field(b,"secondaryEffectChance",0)),int(field(b,"pp",0)))
        species_text=self.read("src/data/pokemon/species_info.h")
        for n in re.finditer(r"\[(SPECIES_\w+)\]\s*=\s*\{",species_text):
            b=braces(species_text,n.end()-1)[0]
            if field(b,"baseAttack") and field(b,"baseSpAttack"):
                self.species[n.group(1)] = (int(field(b,"baseAttack")),int(field(b,"baseSpAttack")),
                    {t[5:] for t in fields_list(b,"types")},set(fields_list(b,"abilities")))
                self.breeding[n.group(1)]=(set(fields_list(b,"eggGroups"))-{"EGG_GROUP_DITTO","EGG_GROUP_NO_EGGS_DISCOVERED"},
                                          field(b,"genderRatio","MON_GENDERLESS"))
        ls = self.read("src/data/pokemon/level_up_learnsets.h")
        data = {}
        for name,content in re.findall(r"static const u16 (\w+)\[\]\s*=\s*\{(.*?)\};",ls,re.S):
            data[name]=[(int(l),m) for l,m in re.findall(r"LEVEL_UP_MOVE\(\s*(\d+),\s*(MOVE_\w+)\)",content)]
        pointers=self.read("src/data/pokemon/level_up_learnset_pointers.h")
        self.levelup = {sp:data.get(n,[]) for sp,n in re.findall(r"\[(SPECIES_\w+)\]\s*=\s*(\w+)",pointers)}
        tm=self.read("src/data/pokemon/tmhm_learnsets.h")
        for n,b in items(array(tm,"gTMHMLearnsets")):
            sp=re.search(r"SPECIES_\w+",n)
            if sp: self.tm[sp.group()]={"MOVE_"+m for m in re.findall(r"\.(\w+)\s*=\s*TRUE",b)}
        tut=self.read("src/data/pokemon/tutor_learnsets.h")
        for sp,contents in re.findall(r"\[(SPECIES_\w+)\]\s*=\s*\((.*?)\),",tut,re.S):
            self.tutor[sp]=set(re.findall(r"TUTOR\((MOVE_\w+)\)",contents))
        for name,b in items(array(self.read("src/data/pokemon/evolution.h"),"gEvolutionTable")):
            parent=re.search(r"SPECIES_\w+",name)
            if parent:
                for child in re.findall(r"EVO_\w+,\s*[^,{}]+,\s*(SPECIES_\w+)",b):
                    self.parents[child].add(parent.group())
        for name,body in re.findall(r"egg_moves\(\s*(\w+)\s*,([^)]*)\)",self.read("src/data/pokemon/egg_moves.h")):
            self.egg["SPECIES_"+name]=set(re.findall(r"MOVE_\w+",body))
        # Require a direct compatible father that can know the move naturally
        # or via a Gen III TM/tutor. Do not assume arbitrary egg chains, event
        # moves, or simultaneous egg combinations are possible.
        father_moves={sp:self.lineage_moves(sp,100) for sp,(groups,gender) in self.breeding.items()
                      if groups and gender not in {"MON_FEMALE","MON_GENDERLESS"}}
        for sp,egg_moves in self.egg.items():
            groups,gender=self.breeding.get(sp,(set(),"MON_GENDERLESS"))
            if not groups or gender in {"MON_MALE","MON_GENDERLESS"}:
                continue
            for father,fmoves in father_moves.items():
                if groups & self.breeding[father][0]:
                    self.verified_eggs[sp]|=egg_moves & fmoves
        fids=define_ids(self.read("include/constants/battle_frontier_mons.h"),"FRONTIER_MON_")
        tids=define_ids(self.read("include/constants/battle_tent_mons.h"),"SLATEPORT_TENT_MON_")
        tids.update(define_ids(self.read("include/constants/battle_tent_mons.h"),"VERDANTURF_TENT_MON_"))
        tids.update(define_ids(self.read("include/constants/battle_tent_mons.h"),"FALLARBOR_TENT_MON_"))
        for domain,filename,table,ids,level in [
            ("frontier","battle_frontier_mons.h","gBattleFrontierMons",fids,50),
            ("slateport","battle_tent.h","gSlateportBattleTentMons",tids,30),
            ("verdanturf","battle_tent.h","gVerdanturfBattleTentMons",tids,30),
            ("fallarbor","battle_tent.h","gFallarborBattleTentMons",tids,30),
        ]:
            for name,b in items(array(self.read("src/data/battle_frontier/"+filename),table)):
                n=re.search(r"\w+_MON_\w+",name).group()
                ev=field(b,"evSpread","")
                points=min(252, 510//max(1,len(set(re.findall(r"F_EV_SPREAD_\w+",ev)))))
                self.sets.append(Set(domain,ids[n]*4,n,field(b,"species"),fields_list(b,"moves"),level,
                    points if "F_EV_SPREAD_ATTACK" in ev else 0,
                    points if "F_EV_SPREAD_SP_ATTACK" in ev else 0,field(b,"nature")[7:],True,field(b,"itemTableId")))
        # Brain data is a facility/symbol/slot matrix; Factory uses random rentals.
        for name,b in items(array(self.read("src/frontier_util.c"),"sFrontierBrainsMons")):
            fid=FRONTIER_SYMBOLS.index(re.search(r"FRONTIER_FACILITY_(\w+)",name).group(1))
            for symbol,(_,section) in enumerate(items(b)):
                for idx,(_,mon) in enumerate(items(section)):
                    ev=list(map(int,fields_list(mon,"evs")))
                    self.sets.append(Set("brain",(fid*6+symbol*3+idx)*4,
                        f"{FRONTIER_SYMBOLS[fid]}_{symbol}_{idx}",field(mon,"species"),fields_list(mon,"moves"),50,
                        ev[1],ev[4],field(mon,"nature")[7:],True,field(mon,"heldItem")))
        # All static NPC trainer party members, including default level-up moves.
        trainer_ids=define_ids(self.read("include/constants/opponents.h"),"TRAINER_")
        parties=self.read("src/data/trainer_parties.h")
        party_names={m.group(1):m.group(2) for m in re.finditer(r"static const struct TrainerMon\w+\s+(sParty_\w+)\[\]\s*=\s*\{(.*?)\};",parties,re.S)}
        for name,mon in items(array(self.read("src/data/trainers.h"),"gTrainers")):
            tid_m=re.search(r"TRAINER_\w+",name)
            if not tid_m: continue
            tid=tid_m.group()
            pn=re.search(r"\.party\s*=\s*\w+\((sParty_\w+)\)",mon)
            if not pn: continue
            assert pn.group(1) in party_names,pn.group(1)
            for i,(_,b) in enumerate(items(party_names[pn.group(1)])):
                sp=field(b,"species"); lvl=int(field(b,"lvl"))
                moves=fields_list(b,"moves")
                custom=bool(moves)
                if not moves: moves=self.default_moves(sp,lvl)
                self.sets.append(Set("npc",trainer_ids[tid]*32+i*4,f"{tid}_{i}",sp,moves,lvl,custom=custom,item=field(b,"heldItem","ITEM_NONE")))
        # Trainer Hill is distinct from the Frontier pool, including JP default.
        hill=self.read("src/data/battle_frontier/trainer_hill.h")
        for mode,tag in enumerate(HILL_MODES):
            # Some declarations have a conditional array length. Start at the
            # initializer itself, not a nested brace in a floor.
            matches=list(re.finditer(r"sFloors_"+tag+r"\[[^\]]*\]\s*=\s*\{",hill))
            assert matches,tag
            m=matches[-1]
            for floor,(_,b) in enumerate(items(braces(hill,m.end()-1)[0])):
                match=re.search(r"\.trainers\s*=\s*\{",b)
                if not match: continue
                for tr,(_,tb) in enumerate(items(braces(b,match.end()-1)[0])):
                    match2=re.search(r"\.mons\s*=\s*\{",tb)
                    if not match2: continue
                    for i,(_,mb) in enumerate(items(braces(tb,match2.end()-1)[0])):
                        sp=field(mb,"species")
                        if not sp: continue
                        personality=field(mb,"personality","0")
                        try: nature=NATURE_ORDER[int(personality,0)%25]
                        except ValueError: nature="HARDY"
                        self.sets.append(Set("hill",(mode*192+floor*48+tr*24+i*4),
                            f"{tag}_{floor}_{tr}_{i}",sp,fields_list(mb,"moves"),50,
                            int(field(mb,"attackEV",0)),int(field(mb,"spAttackEV",0)),nature,True,field(mb,"heldItem")))

    def default_moves(self, sp, level):
        moves=[]
        for l,m in self.levelup.get(sp,[]):
            if l>level: break
            if m not in moves:
                moves.append(m)
                if len(moves)>4: moves.pop(0)
        return moves+["MOVE_NONE"]*(4-len(moves))

    def lineage(self,species):
        seen=set()
        pending=[species]
        while pending:
            sp=pending.pop()
            if sp in seen: continue
            seen.add(sp)
            pending.extend(self.parents.get(sp,()))
        return seen

    def lineage_moves(self,species,level):
        result=set()
        for sp in self.lineage(species):
            result|={m for l,m in self.levelup.get(sp,[]) if l<=level}
            result|=self.tm.get(sp,set()) | self.tutor.get(sp,set())
        return result

    def facility_eggs(self,s):
        if s.domain=="npc": return set()
        return set().union(*(self.verified_eggs[sp] for sp in self.lineage(s.species)))

    def legal(self,s,extended=False):
        result={m for l,m in self.levelup.get(s.species,[]) if l<=s.level}
        if s.custom or (s.domain=="npc" and s.level>=18):
            result|=self.tm.get(s.species,set())
            if s.custom and (s.domain != "npc" or s.level>=30):
                result|=self.tutor.get(s.species,set())
        if extended and s.domain!="npc":
            result|=self.lineage_moves(s.species,s.level) | self.facility_eggs(s)
        return result

    @staticmethod
    def stats(s, bases):
        # Estimate equal-IV Gen III attack stats; use explicit EV/nature
        # for facility sets. Ordinary NPC personality varies by name hash.
        vals={"PHYSICAL":(2*bases[0]+15+s.atk_ev//4)*s.level/100+5,
              "SPECIAL":(2*bases[1]+15+s.spa_ev//4)*s.level/100+5}
        n=NATURE_ORDER.index(s.nature) if s.nature in NATURE_ORDER else 0
        raised,lowered=divmod(n,5)
        if raised!=lowered:
            for cat,stat in (("PHYSICAL",0),("SPECIAL",3)):
                if raised==stat: vals[cat]*=1.1
                if lowered==stat: vals[cat]*=0.9
        if s.item and s.item.endswith("CHOICE_BAND"):
            vals["PHYSICAL"]*=1.5
        # Both abilities are possible; don't "correct" a set away from a
        # physical attack that could benefit from Huge/Pure Power.
        if {"ABILITY_HUGE_POWER","ABILITY_PURE_POWER"} & bases[3]:
            vals["PHYSICAL"]*=2
        return vals

    def optimize_facility(self,s,proposed,role_stats,legal):
        """Improve overall offensive coverage without redesigning the facility.

        The previous restoration pass handles individual category regressions
        and curated sets. This pass compares complete sets under split rules,
        including already-correct categories. No status/setup changes, new
        move slots, signature effects, or arbitrary maximum-power attacks.
        """
        bas=self.species[s.species]
        ordinary_legal=self.lineage_moves(s.species,s.level)
        # Preserve existing breeding/event combinations. At most one newly
        # introduced egg-only move; if the set already needs an egg or
        # special acquisition technique, do not introduce another.
        original_special={m for m in s.moves if m!="MOVE_NONE" and m not in ordinary_legal}
        legal=legal | ordinary_legal
        if not original_special:
            legal|=self.facility_eggs(s)
        tier=2 if s.domain in ("brain","hill") or (s.domain=="frontier" and s.key//4>=372) else (
            1 if s.domain=="frontier" and s.key//4>=162 else 0)
        # Equal weight per distinct defensible type pairing; monotypes count
        # twice so coverage is not driven mainly by unusual dual-type combos.
        matchups=self.matchups
        # Retain punch-through moves and strategic attacks (e.g. Leech Life
        # for recovery, Pursuit, trapping, Fake Out, Counter, recharge and
        # fixed damage). Prior curated/manual substitutions remain pinned.
        protected=EXCLUDE_MOVES | {"MOVE_PURSUIT","MOVE_FAKE_OUT","MOVE_SNORE",
            "MOVE_FACADE","MOVE_FALSE_SWIPE","MOVE_RAPID_SPIN","MOVE_SECRET_POWER",
            "MOVE_MUD_SHOT","MOVE_ROCK_TOMB","MOVE_ICY_WIND","MOVE_SNATCH",
            "MOVE_DREAM_EATER","MOVE_THUNDER","MOVE_WEATHER_BALL"}
        # Explicit equivalent attacks for common split regressions whose
        # special effects are not part of the general candidate pool.
        special_repairs={
            "MOVE_ANCIENT_POWER":{"MOVE_ROCK_TOMB","MOVE_ROCK_SLIDE"},
            "MOVE_HYPER_BEAM":{"MOVE_DOUBLE_EDGE","MOVE_BODY_SLAM","MOVE_STRENGTH"},
            "MOVE_SILVER_WIND":{"MOVE_AERIAL_ACE","MOVE_WING_ATTACK","MOVE_STEEL_WING","MOVE_TWINEEDLE","MOVE_SIGNAL_BEAM"},
            "MOVE_DIVE":{"MOVE_WATER_PULSE","MOVE_SURF","MOVE_BUBBLE_BEAM"},
            "MOVE_OUTRAGE":{"MOVE_DRAGON_BREATH","MOVE_TWISTER"},
            "MOVE_UPROAR":{"MOVE_STOMP","MOVE_HEADBUTT","MOVE_BODY_SLAM"},
            "MOVE_RAZOR_WIND":{"MOVE_SLASH","MOVE_STRENGTH","MOVE_BODY_SLAM"},
        }
        strong_support={"BURN_HIT","FREEZE_HIT","PARALYZE_HIT","POISON_HIT",
            "ATTACK_DOWN_HIT","DEFENSE_DOWN_HIT","SP_ATK_DOWN_HIT",
            "SPECIAL_DEFENSE_DOWN_HIT","SPEED_DOWN_HIT","CONFUSE_HIT",
            "FLINCH_HIT","HIGH_CRITICAL","ALWAYS_HIT","TRI_ATTACK"}
        def attack(name,legacy=False):
            m=self.moves.get(name)
            if not m or m.category not in ("PHYSICAL","SPECIAL"):
                return 0.0
            typical_power=102 if name in {"MOVE_RETURN","MOVE_FRUSTRATION"} else m.power
            if typical_power<2: return 0.0
            cat=m.old_category if legacy else m.category
            # Estimate repeatable damage, rather than treating recharge,
            # self-KO or multi-turn attacks as ordinary one-turn attacks.
            if m.effect in ("RECHARGE","TWO_TURNS_ATTACK","SEMI_INVULNERABLE","RAZOR_WIND","SKULL_BASH","SOLAR_BEAM"):
                factor=0.65
            elif m.effect in ("EXPLOSION","SELF_DESTRUCT"):
                factor=0.28
            elif m.effect in ("RECOIL","DOUBLE_EDGE"):
                factor=0.85
            elif name=="MOVE_DREAM_EATER":
                factor=0.40
            elif name=="MOVE_FOCUS_PUNCH":
                factor=0.75 if "MOVE_SUBSTITUTE" in s.moves else 0.45
            else:
                factor=1.0
            if name=="MOVE_SOLAR_BEAM" and "MOVE_SUNNY_DAY" in s.moves:
                factor=1.0
            weather=1.0
            rain="MOVE_RAIN_DANCE" in s.moves; sun="MOVE_SUNNY_DAY" in s.moves
            if rain and not sun: weather=1.4 if m.type=="WATER" else 0.6 if m.type=="FIRE" else 1
            elif sun and not rain: weather=1.4 if m.type=="FIRE" else 0.6 if m.type=="WATER" else 1
            accuracy=(m.accuracy or 100)/100
            if name=="MOVE_THUNDER" and rain: accuracy=1
            return typical_power*accuracy*factor*weather*role_stats[cat]*(1.5 if m.type in bas[2] else 1)
        # Cache contribution vectors. Average best attack and secondary
        # attack per opponent type, with a small neutral damage term to
        # avoid overvaluing coverage that cannot deal practical damage.
        vectors={}
        def vector(name,legacy=False):
            key=(name,legacy)
            if key not in vectors:
                m=self.moves.get(name); v=attack(name,legacy)
                values=self.effect_vectors.get(m.type) if m else None
                vectors[key]=tuple(v*x for x in values) if values else (0.0,)*len(matchups)
            return vectors[key]
        def evaluate(moves,legacy=False):
            vecs=[vector(x,legacy) for x in moves]
            first=[];second=[];tertiary=[]
            for nums in zip(*vecs):
                ranked=sorted(nums,reverse=True)
                first.append(ranked[0]);second.append(ranked[1])
                tertiary.append(ranked[2]+0.35*ranked[3])
            primary=sum(first)/len(first)
            fallback=sum(second)/len(second)
            depth=sum(tertiary)/len(tertiary)
            neutral=max(attack(x,legacy) for x in moves)
            return primary+(0.28 if tier==2 else 0.25)*fallback+0.12*depth+0.12*neutral,tuple(first)
        original_legacy,_=evaluate(s.moves,True)
        current=proposed[:]
        initial,_=evaluate(current)
        # If the conservative pass already restored a set substantially,
        # allow only a small further gain; cap overall offensive improvement
        # relative to its original pre-split role. No buffs to powerless sets.
        if initial<=0 or original_legacy<=0:
            return current,[]
        upper=max(initial,original_legacy*(1.45 if tier==2 else 1.31 if tier==1 else 1.25))
        permitted=[]
        for name in sorted(legal):
            m=self.moves.get(name)
            if name in s.moves or name in current or name in protected or not m:
                continue
            if not (m.ordinary or (m.effect=="ABSORB" and m.power>=20 and m.target=="MOVE_TARGET_SELECTED")):
                continue
            if m.accuracy and m.accuracy<75:
                continue
            permitted.append(name)
        changes=[]
        for _ in range(2 if tier==2 else 1):
            base,coverage=evaluate(current)
            candidates=[]
            occupied=set(current)
            for slot,old in enumerate(s.moves):
                if current[slot]!=old: continue
                m=self.moves.get(old)
                if not m: continue
                # These exceptions must be actual category regressions.
                # Never replace a deliberate equivalent merely for power.
                exceptional=(old in special_repairs and m.category!=m.old_category
                             and role_stats[m.category]<0.90*role_stats[m.old_category])
                if not exceptional and (old in protected or not m.ordinary): continue
                # Tents and early rentals retain weak attacks and power
                # bands; advanced sets get additional flexibility.
                power_cap=m.power+(40 if tier==2 else 26 if tier==1 else 20)
                power_floor=m.power*(0.50 if tier==2 else 0.65)
                candidates_for_slot=sorted(special_repairs[old] & legal) if exceptional else permitted
                if exceptional and old=="MOVE_UPROAR" and {"MOVE_REST","MOVE_SLEEP_TALK"} & set(s.moves):
                    continue
                for cand in candidates_for_slot:
                    if cand in occupied or cand in s.moves: continue
                    if cand not in ordinary_legal and any(x not in ordinary_legal and x!="MOVE_NONE" for x in current):
                        continue
                    c=self.moves.get(cand)
                    if not c or c.category not in ("PHYSICAL","SPECIAL"): continue
                    if exceptional and c.category!=m.old_category: continue
                    if c.target!=m.target or not power_floor<=c.power<=power_cap: continue
                    if c.accuracy<m.accuracy-15 and c.accuracy!=0: continue
                    # Retain meaningful side effects unless the candidate
                    # preserves them, or the old move is truly ineffective.
                    ratio=attack(old)/max(1,attack(old,True))
                    if m.effect in strong_support and c.effect!=m.effect and ratio>0.8:
                        # Always-hit, high-crit and high-probability side
                        # effects tend to be a deliberate tactical choice.
                        # Lower-chance effects are not a blanket veto when
                        # whole-set quality is materially better.
                        important=m.effect in {"ALWAYS_HIT","HIGH_CRITICAL"} or m.secondary_chance>=30
                        if important and (c.type!=m.type or attack(cand)<1.20*attack(old)):
                            continue
                    others=[x for j,x in enumerate(current) if j!=slot and x in self.moves and attack(x)>0]
                    # More same-type attacks are rarely real coverage.
                    if c.type!=m.type and any(self.moves[x].type==c.type for x in others): continue
                    if m.type in bas[2] and c.type!=m.type:
                        same_type=max((attack(x) for x in others if self.moves[x].type==m.type
                                       and x not in {"MOVE_DREAM_EATER","MOVE_FOCUS_PUNCH","MOVE_SNORE"}),default=0)
                        other_stab=max((attack(x) for x in others if self.moves[x].type in bas[2]),default=0)
                        # Retain primary reliable STAB; a conditional attack
                        # such as Dream Eater is not a substitute for Psychic.
                        if same_type<attack(old)*0.8 and not (
                            ratio<0.8 and other_stab>=attack(old)*0.9):
                            continue
                    # Keep already-solid attacks rather than mechanically
                    # trading accuracy and PP for an inflated damage number.
                    if c.type==m.type and c.category==m.category and m.power>=80 and m.accuracy>=90:
                        if c.accuracy<m.accuracy or c.pp<m.pp:
                            continue
                    trial=current[:];trial[slot]=cand
                    quality,result=evaluate(trial)
                    if quality>upper: continue
                    if any(a>0 and b==0 for a,b in zip(coverage,result)): continue
                    gain=(quality-base)/base
                    # Prioritize coherent coverage and stat-appropriate
                    # attacks, not changes merely for the sake of a number.
                    threshold=0.014 if tier==2 else 0.020 if tier==1 else 0.025
                    if m.effect in strong_support and c.effect!=m.effect and ratio>0.8:
                        threshold=max(threshold,0.035)
                    if gain<threshold: continue
                    # Do not downgrade an individual attack unless the
                    # whole-set improvement is material.
                    if attack(cand)<0.65*attack(old) and gain<0.08: continue
                    score=gain+ (0.008 if c.type==m.type else 0.0) + (0.004 if c.effect==m.effect else 0.0)
                    candidates.append((score,quality,-slot,cand,trial))
            if not candidates: break
            _,_,negslot,cand,current=max(candidates,key=lambda c:c[:4])
            slot=-negslot
            changes.append((slot,s.moves[slot],cand))
        if changes:
            final,_=evaluate(current)
            assert initial<final<=upper
            self.whole_metrics.append((s.domain,s.name,tier,round((final/initial-1)*100,2),round((final/original_legacy-1)*100,2)))
        return current,changes

    def audit(self):
        expected={"frontier":882,"slateport":70,"verdanturf":45,"fallarbor":45,
                  "brain":42,"npc":1825,"hill":204}
        assert collections.Counter(s.domain for s in self.sets)==expected,"unexpected trainer set coverage"
        assert len({(s.domain,s.key) for s in self.sets})==len(self.sets),"duplicate set key"
        for s in self.sets:
            assert len(s.moves)==4,(s.name,s.moves)
            if s.species not in self.species:
                raise ValueError(f"missing species stats for {s.name}: {s.species}")
            bas=self.species[s.species]
            stats=self.stats(s,bas)
            legal=self.legal(s)
            competitive=s.domain!="npc"
            advanced=s.domain in ("brain","hill") or (s.domain=="frontier" and s.key//4>=372)
            # Model a single setup turn only for sets already designed around
            # attack boosting. Do not add setup moves automatically or assume
            # multiple boosts, and preserve ordinary story-trainer estimates.
            role_stats=stats.copy()
            if competitive:
                physical_setup={"MOVE_SWORDS_DANCE","MOVE_DRAGON_DANCE","MOVE_BULK_UP","MOVE_BELLY_DRUM"} & set(s.moves)
                if physical_setup or ("MOVE_CURSE" in s.moves and "GHOST" not in bas[2]):
                    role_stats["PHYSICAL"]*=1.5
                if "MOVE_CALM_MIND" in s.moves:
                    role_stats["SPECIAL"]*=1.5
            proposed=s.moves[:]
            affected=weak=0
            notes=[]
            for slot,name in enumerate(s.moves):
                m=self.moves.get(name)
                if not m or m.category not in ("PHYSICAL","SPECIAL") or m.power==0 or m.category==m.old_category: continue
                affected+=1
                # Only repair a meaningful regression in the original set's
                # own intended role; do not churn mixed/utility strategies.
                if stats[m.category]<stats[m.old_category]*0.82:
                    weak+=1
                # Competitive facilities also repair smaller mismatches and
                # category changes that no longer benefit from existing setup.
                threshold=0.94 if competitive else 0.82
                if role_stats[m.category]>=role_stats[m.old_category]*threshold: continue
                if not m.ordinary or name in EXCLUDE_MOVES:
                    notes.append(f"{name}: strategic or variable effect retained")
                    continue
                def strength(move,category):
                    return move.power*(move.accuracy or 100)/100*role_stats[category]*(1.5 if move.type in bas[2] else 1)
                before=strength(m,m.old_category)
                after=strength(m,m.category)
                occupied_types={self.moves[x].type for j,x in enumerate(proposed) if j!=slot and x in self.moves
                    and self.moves[x].category in ("PHYSICAL","SPECIAL") and self.moves[x].power>1}
                cap= m.power + (25 if advanced else 10 if s.domain in ("slateport","verdanturf","fallarbor") else 5 if s.domain=="npc" and s.level<30 else 15)
                candidates=[]
                for cand in sorted(legal):
                    if cand in proposed or cand in s.moves or cand in EXCLUDE_MOVES: continue
                    c=self.moves.get(cand)
                    # Giga Drain/other draining attacks are useful when they
                    # restore a split-damaged STAB, not arbitrary upgrades.
                    valid_attack=c and (c.ordinary or (competitive and c.effect=="ABSORB" and c.type==m.type
                        and c.power>=20 and c.target==m.target))
                    if not valid_attack or c.category!=m.old_category or c.power>cap: continue
                    if c.target!=m.target: continue
                    # Preserve meaningful slot power and avoid redundant
                    # coverage, e.g. another Psychic move beside Psychic.
                    if c.power < m.power*(0.50 if advanced else 0.65): continue
                    if c.type in occupied_types and c.type!=m.type: continue
                    if not s.custom and cand not in {x for l,x in self.levelup.get(s.species,[]) if l<=s.level}:
                        # Default-moves NPCs can gain a same-type replacement
                        # only, never a stronger or off-type TM coverage move.
                        if c.type!=m.type or c.power>m.power: continue
                    # Do not leave a set entirely unable to damage a type it
                    # previously hit (especially Normal attackers vs Ghost).
                    effect=lambda t,defender:self.typechart.get((t,defender),1)
                    if any(effect(m.type,d)>0 and effect(c.type,d)==0
                           and all(effect(t,d)==0 for t in occupied_types)
                           for d in PHYSICAL_TYPES | {"FIRE","WATER","GRASS","ELECTRIC","PSYCHIC","ICE","DRAGON","DARK"}):
                        continue
                    value=strength(c,c.category)
                    # Stay close to the original Gen III damage budget. No
                    # added one-shot moves, post-Gen-III moves or new setup.
                    # Allow a modest STAB recovery for a set with no STAB,
                    # but otherwise preserve the original damage budget.
                    new_stab=c.type in bas[2] and not occupied_types & bas[2]
                    budget=(1.55 if new_stab else 1.32) if advanced else (1.4 if new_stab else 1.15)
                    if value>before*budget or value<max(after*(1.08 if competitive else 1.12),before*(0.48 if advanced else 0.55)): continue
                    if c.accuracy and c.accuracy<80 and c.accuracy<m.accuracy: continue
                    score=min(value/before,1.0)*100 - abs(value/before-0.95)*20
                    if c.type==m.type: score+=30
                    else:
                        # Preserve super-effective coverage when possible;
                        # Dark, for example, covers the same targets as Ghost.
                        for defender in PHYSICAL_TYPES | {"FIRE","WATER","GRASS","ELECTRIC","PSYCHIC","ICE","DRAGON","DARK"}:
                            if effect(m.type,defender)>1:
                                if effect(c.type,defender)>1: score+=17
                                elif not any(effect(t,defender)>1 for t in occupied_types): score-=8
                        if c.type=="NORMAL" and m.type!="NORMAL": score-=25
                    if c.type!=m.type:
                        score+=12 if c.type not in occupied_types else -24
                    if c.type in bas[2] and not occupied_types & bas[2]: score+=12
                    if c.effect==m.effect: score+=4
                    candidates.append((score,cand))
                if not candidates:
                    notes.append(f"{name}: no conservative legal replacement")
                    continue
                _,replacement=max(candidates,key=lambda x:(x[0],x[1]))
                proposed[slot]=replacement
                self.changes.append((s.domain,s.key+slot,s.species,name,replacement,s.name))
                notes.append(f"{name}->{replacement}")
            # Hand-reviewed, legal alternatives for the two Alakazam
            # rental sets and Anabel's Silver set. Gen IV's special Psychic/
            # Ghost coverage inspires the role, but all moves exist in Gen III.
            curated={
                ("frontier","FRONTIER_MON_ALAKAZAM_1"):
                    ["MOVE_PSYCHIC","MOVE_SHADOW_BALL","MOVE_SHOCK_WAVE","MOVE_THUNDER_WAVE"],
                ("frontier","FRONTIER_MON_ALAKAZAM_4"):
                    ["MOVE_PSYCHIC","MOVE_SHADOW_BALL","MOVE_SHOCK_WAVE","MOVE_RECOVER"],
                ("brain","TOWER_0_0"):
                    ["MOVE_PSYCHIC","MOVE_SHADOW_BALL","MOVE_SHOCK_WAVE","MOVE_DISABLE"],
                ("frontier","FRONTIER_MON_SHEDINJA"):
                    ["MOVE_SHADOW_BALL","MOVE_CONFUSE_RAY","MOVE_AERIAL_ACE","MOVE_GRUDGE"],
                ("frontier","FRONTIER_MON_SPINARAK"):
                    ["MOVE_DIG","MOVE_NIGHT_SHADE","MOVE_SPIDER_WEB","MOVE_SCARY_FACE"],
                ("frontier","FRONTIER_MON_ARIADOS"):
                    ["MOVE_DIG","MOVE_SPIDER_WEB","MOVE_NIGHT_SHADE","MOVE_TOXIC"],
                ("frontier","FRONTIER_MON_SHROOMISH"):
                    ["MOVE_SPORE","MOVE_MEGA_DRAIN","MOVE_LEECH_SEED","MOVE_HEADBUTT"],
                ("frontier","FRONTIER_MON_BULBASAUR"):
                    ["MOVE_GIGA_DRAIN","MOVE_SWEET_SCENT","MOVE_SLEEP_POWDER","MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_BAYLEEF_1"):
                    ["MOVE_GIGA_DRAIN","MOVE_TOXIC","MOVE_SAFEGUARD","MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_DELIBIRD"):
                    ["MOVE_PRESENT","MOVE_ICY_WIND","MOVE_AERIAL_ACE","MOVE_HAIL"],
                ("frontier","FRONTIER_MON_LUVDISC"):
                    ["MOVE_SWEET_KISS","MOVE_ATTRACT","MOVE_WATER_PULSE","MOVE_RAIN_DANCE"],
                ("frontier","FRONTIER_MON_GROWLITHE"):
                    ["MOVE_EMBER","MOVE_BITE","MOVE_ROAR","MOVE_AGILITY"],
                ("frontier","FRONTIER_MON_BANETTE_2"):
                    ["MOVE_FAINT_ATTACK","MOVE_FRUSTRATION","MOVE_SCREECH","MOVE_WILL_O_WISP"],
                ("frontier","FRONTIER_MON_KOFFING"):
                    ["MOVE_SECRET_POWER","MOVE_SMOKESCREEN","MOVE_TORMENT","MOVE_HAZE"],
                ("frontier","FRONTIER_MON_WEEZING_1"):
                    ["MOVE_SECRET_POWER","MOVE_WILL_O_WISP","MOVE_SHADOW_BALL","MOVE_SMOKESCREEN"],
                ("frontier","FRONTIER_MON_SEAKING_1"):
                    ["MOVE_WATER_PULSE","MOVE_PSYBEAM","MOVE_HORN_ATTACK","MOVE_AGILITY"],
                ("frontier","FRONTIER_MON_SCEPTILE_1"):
                    ["MOVE_GIGA_DRAIN","MOVE_LEECH_SEED","MOVE_AERIAL_ACE","MOVE_DETECT"],
                ("frontier","FRONTIER_MON_SCEPTILE_2"):
                    ["MOVE_GIGA_DRAIN","MOVE_SWIFT","MOVE_ATTRACT","MOVE_DOUBLE_TEAM"],
                ("frontier","FRONTIER_MON_SCEPTILE_4"):
                    ["MOVE_GIGA_DRAIN","MOVE_DRAGON_CLAW","MOVE_CRUNCH","MOVE_SWIFT"],
                ("frontier","FRONTIER_MON_AMPHAROS_2"):
                    ["MOVE_SHOCK_WAVE","MOVE_FIRE_PUNCH","MOVE_FOCUS_PUNCH","MOVE_THUNDER_WAVE"],
                ("frontier","FRONTIER_MON_SCIZOR_4"):
                    ["MOVE_STEEL_WING","MOVE_SWORDS_DANCE","MOVE_AGILITY","MOVE_BATON_PASS"],
                ("frontier","FRONTIER_MON_QUAGSIRE_2"):
                    ["MOVE_CURSE","MOVE_ATTRACT","MOVE_YAWN","MOVE_ROCK_TOMB"],
                ("frontier","FRONTIER_MON_KABUTO"):
                    ["MOVE_MEGA_DRAIN","MOVE_ROCK_TOMB","MOVE_SAND_ATTACK","MOVE_PROTECT"],
                ("frontier","FRONTIER_MON_RELICANTH_1"):
                    ["MOVE_ROCK_TOMB","MOVE_WATER_PULSE","MOVE_HARDEN","MOVE_AMNESIA"],
                ("frontier","FRONTIER_MON_SUICUNE_2"):
                    ["MOVE_TOXIC","MOVE_WATER_PULSE","MOVE_DOUBLE_TEAM","MOVE_PROTECT"],
                ("frontier","FRONTIER_MON_URSARING_6"):
                    ["MOVE_BODY_SLAM","MOVE_YAWN","MOVE_SWORDS_DANCE","MOVE_DOUBLE_TEAM"],
                ("frontier","FRONTIER_MON_DRAGONITE_3"):
                    ["MOVE_DRAGON_CLAW","MOVE_ATTRACT","MOVE_DOUBLE_TEAM","MOVE_THUNDER_WAVE"],
                ("frontier","FRONTIER_MON_DRAGONITE_4"):
                    ["MOVE_DRAGON_CLAW","MOVE_THUNDER_WAVE","MOVE_DRAGON_DANCE","MOVE_REST"],
                ("verdanturf","VERDANTURF_TENT_MON_SKARMORY"):
                    ["MOVE_AERIAL_ACE","MOVE_SANDSTORM","MOVE_LEER","MOVE_AGILITY"],
                ("fallarbor","FALLARBOR_TENT_MON_WHISMUR"):
                    ["MOVE_REST","MOVE_SLEEP_TALK","MOVE_BODY_SLAM","MOVE_ATTRACT"],
            }.get((s.domain,s.name))
            # Competitive second pass: hand-review severe unresolved coverage,
            # STAB, setup and recharge mismatches. These are deliberately not
            # universal upgrades: later sets may trade an ineffective attack
            # for modest support or preserve a mixed-category coverage move.
            competitive_curated={
                ("frontier","FRONTIER_MON_PIDGEY"): ["MOVE_WING_ATTACK", "MOVE_SAND_ATTACK", "MOVE_WHIRLWIND", "MOVE_QUICK_ATTACK"],
                ("frontier","FRONTIER_MON_ANORITH"): ["MOVE_METAL_CLAW", "MOVE_FURY_CUTTER", "MOVE_ROCK_TOMB", "MOVE_WATER_GUN"],
                ("frontier","FRONTIER_MON_VOLBEAT_1"): ["MOVE_AERIAL_ACE", "MOVE_CONFUSE_RAY", "MOVE_QUICK_ATTACK", "MOVE_HELPING_HAND"],
                ("frontier","FRONTIER_MON_SANDSLASH_1"): ["MOVE_CRUSH_CLAW", "MOVE_ROCK_SLIDE", "MOVE_AERIAL_ACE", "MOVE_SANDSTORM"],
                ("frontier","FRONTIER_MON_PILOSWINE_1"): ["MOVE_DIG", "MOVE_ROCK_TOMB", "MOVE_HAIL", "MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_GOLBAT_1"): ["MOVE_WING_ATTACK", "MOVE_CONFUSE_RAY", "MOVE_TOXIC", "MOVE_STEEL_WING"],
                ("frontier","FRONTIER_MON_GOLBAT_2"): ["MOVE_POISON_FANG", "MOVE_BITE", "MOVE_CONFUSE_RAY", "MOVE_WING_ATTACK"],
                ("frontier","FRONTIER_MON_CRAWDAUNT_2"): ["MOVE_GUILLOTINE", "MOVE_FRUSTRATION", "MOVE_ROCK_TOMB", "MOVE_AERIAL_ACE"],
                ("frontier","FRONTIER_MON_GRUMPIG_2"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_SHOCK_WAVE", "MOVE_ICY_WIND"],
                ("frontier","FRONTIER_MON_SCYTHER_2"): ["MOVE_SLASH", "MOVE_AERIAL_ACE", "MOVE_SWORDS_DANCE", "MOVE_DOUBLE_TEAM"],
                ("frontier","FRONTIER_MON_ARMALDO_1"): ["MOVE_SLASH", "MOVE_AERIAL_ACE", "MOVE_ROCK_TOMB", "MOVE_PROTECT"],
                ("frontier","FRONTIER_MON_DONPHAN_1"): ["MOVE_EARTHQUAKE", "MOVE_ROCK_TOMB", "MOVE_SWAGGER", "MOVE_REST"],
                ("frontier","FRONTIER_MON_AERODACTYL_1"): ["MOVE_ROCK_TOMB", "MOVE_DRAGON_BREATH", "MOVE_AERIAL_ACE", "MOVE_ROAR"],
                ("frontier","FRONTIER_MON_DUGTRIO_2"): ["MOVE_EARTHQUAKE", "MOVE_ROCK_SLIDE", "MOVE_AERIAL_ACE", "MOVE_BODY_SLAM"],
                ("frontier","FRONTIER_MON_ARMALDO_2"): ["MOVE_IRON_TAIL", "MOVE_ROCK_SLIDE", "MOVE_BRICK_BREAK", "MOVE_KNOCK_OFF"],
                ("frontier","FRONTIER_MON_SCIZOR_2"): ["MOVE_AERIAL_ACE", "MOVE_STEEL_WING", "MOVE_SWORDS_DANCE", "MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_AERODACTYL_2"): ["MOVE_DOUBLE_EDGE", "MOVE_EARTHQUAKE", "MOVE_AERIAL_ACE", "MOVE_ROCK_SLIDE"],
                ("frontier","FRONTIER_MON_GENGAR_4"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_SLUDGE_BOMB", "MOVE_DESTINY_BOND"],
                ("frontier","FRONTIER_MON_GENGAR_5"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_THUNDERBOLT", "MOVE_SLUDGE_BOMB"],
                ("frontier","FRONTIER_MON_GENGAR_6"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_THUNDERBOLT", "MOVE_GIGA_DRAIN"],
                ("frontier","FRONTIER_MON_GENGAR_7"): ["MOVE_PSYCHIC", "MOVE_THUNDERBOLT", "MOVE_SHADOW_BALL", "MOVE_DESTINY_BOND"],
                ("frontier","FRONTIER_MON_GENGAR_8"): ["MOVE_PSYCHIC", "MOVE_THUNDERBOLT", "MOVE_GIGA_DRAIN", "MOVE_DESTINY_BOND"],
                ("frontier","FRONTIER_MON_ESPEON_3"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_WISH", "MOVE_REFLECT"],
                ("frontier","FRONTIER_MON_ESPEON_4"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_ATTRACT", "MOVE_CALM_MIND"],
                ("frontier","FRONTIER_MON_MR_MIME_4"): ["MOVE_PSYCHIC", "MOVE_THUNDERBOLT", "MOVE_SHADOW_BALL", "MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_GARDEVOIR_4"): ["MOVE_PSYCHIC", "MOVE_THUNDERBOLT", "MOVE_SHADOW_BALL", "MOVE_ICY_WIND"],
                ("frontier","FRONTIER_MON_HYPNO_4"): ["MOVE_PSYCHIC", "MOVE_THUNDER_PUNCH", "MOVE_SHADOW_BALL", "MOVE_LIGHT_SCREEN"],
                ("frontier","FRONTIER_MON_LUDICOLO_2"): ["MOVE_SURF", "MOVE_ICE_BEAM", "MOVE_GIGA_DRAIN", "MOVE_PROTECT"],
                ("frontier","FRONTIER_MON_MANECTRIC_2"): ["MOVE_THUNDER", "MOVE_RAIN_DANCE", "MOVE_TOXIC", "MOVE_ROAR"],
                ("frontier","FRONTIER_MON_MANECTRIC_4"): ["MOVE_THUNDERBOLT", "MOVE_SUBSTITUTE", "MOVE_THUNDER_WAVE", "MOVE_ROAR"],
                ("frontier","FRONTIER_MON_JOLTEON_4"): ["MOVE_THUNDERBOLT", "MOVE_THUNDER_WAVE", "MOVE_SUBSTITUTE", "MOVE_SHADOW_BALL"],
                ("frontier","FRONTIER_MON_RAIKOU_4"): ["MOVE_THUNDERBOLT", "MOVE_SWIFT", "MOVE_THUNDER_WAVE", "MOVE_REFLECT"],
                ("frontier","FRONTIER_MON_SCEPTILE_4"): ["MOVE_GIGA_DRAIN", "MOVE_DRAGON_CLAW", "MOVE_TOXIC", "MOVE_SWIFT"],
                ("frontier","FRONTIER_MON_CHARIZARD_3"): ["MOVE_FLAMETHROWER", "MOVE_DRAGON_CLAW", "MOVE_SWIFT", "MOVE_BRICK_BREAK"],
                ("frontier","FRONTIER_MON_CROBAT_3"): ["MOVE_WING_ATTACK", "MOVE_DOUBLE_EDGE", "MOVE_BITE", "MOVE_SCREECH"],
                ("frontier","FRONTIER_MON_CROBAT_4"): ["MOVE_POISON_FANG", "MOVE_AERIAL_ACE", "MOVE_BITE", "MOVE_CONFUSE_RAY"],
                ("frontier","FRONTIER_MON_REGISTEEL_3"): ["MOVE_ROCK_TOMB", "MOVE_AMNESIA", "MOVE_COUNTER", "MOVE_EXPLOSION"],
                ("frontier","FRONTIER_MON_SNORLAX_7"): ["MOVE_DOUBLE_EDGE", "MOVE_ROCK_SLIDE", "MOVE_EARTHQUAKE", "MOVE_CURSE"],
                ("frontier","FRONTIER_MON_REGIROCK_5"): ["MOVE_BODY_SLAM", "MOVE_FOCUS_PUNCH", "MOVE_ROCK_SLIDE", "MOVE_DOUBLE_TEAM"],
                ("frontier","FRONTIER_MON_SALAMENCE_7"): ["MOVE_FLAMETHROWER", "MOVE_DRAGON_BREATH", "MOVE_CRUNCH", "MOVE_BRICK_BREAK"],
                ("frontier","FRONTIER_MON_SALAMENCE_8"): ["MOVE_FLAMETHROWER", "MOVE_DRAGON_BREATH", "MOVE_CRUNCH", "MOVE_ATTRACT"],
                ("frontier","FRONTIER_MON_LATIOS_6"): ["MOVE_LUSTER_PURGE", "MOVE_SHADOW_BALL", "MOVE_DRAGON_BREATH", "MOVE_THUNDER_WAVE"],
                ("frontier","FRONTIER_MON_DRAGONITE_6"): ["MOVE_ICE_BEAM", "MOVE_THUNDERBOLT", "MOVE_SURF", "MOVE_FLAMETHROWER"],
                ("frontier","FRONTIER_MON_DRAGONITE_7"): ["MOVE_THUNDER_WAVE", "MOVE_THUNDERBOLT", "MOVE_SURF", "MOVE_ICE_BEAM"],
                ("frontier","FRONTIER_MON_DRAGONITE_8"): ["MOVE_THUNDERBOLT", "MOVE_FLAMETHROWER", "MOVE_ICE_BEAM", "MOVE_BRICK_BREAK"],
                ("frontier","FRONTIER_MON_ELECTABUZZ_3"): ["MOVE_PSYCHIC", "MOVE_SWIFT", "MOVE_THUNDERBOLT", "MOVE_CROSS_CHOP"],
                ("frontier","FRONTIER_MON_PORYGON2_1"): ["MOVE_RETURN", "MOVE_AERIAL_ACE", "MOVE_SHADOW_BALL", "MOVE_RECOVER"],
                ("frontier","FRONTIER_MON_WEEZING_4"): ["MOVE_EXPLOSION", "MOVE_SLUDGE_BOMB", "MOVE_FRUSTRATION", "MOVE_TOXIC"],
                ("brain","PALACE_1_1"): ["MOVE_DOUBLE_EDGE", "MOVE_EARTHQUAKE", "MOVE_FAINT_ATTACK", "MOVE_YAWN"],
                ("brain","PYRAMID_0_0"): ["MOVE_EXPLOSION", "MOVE_SUPERPOWER", "MOVE_EARTHQUAKE", "MOVE_ROCK_SLIDE"],
                ("brain","TOWER_0_2"): ["MOVE_BODY_SLAM", "MOVE_BELLY_DRUM", "MOVE_YAWN", "MOVE_ROCK_SLIDE"],
                ("brain","TOWER_1_2"): ["MOVE_CURSE", "MOVE_RETURN", "MOVE_REST", "MOVE_ROCK_SLIDE"],
                ("brain","TOWER_1_1"): ["MOVE_PSYCHIC", "MOVE_CALM_MIND", "MOVE_RECOVER", "MOVE_DRAGON_BREATH"],
                ("slateport","SLATEPORT_TENT_MON_ELECTRIKE_1"): ["MOVE_SWIFT", "MOVE_SHOCK_WAVE", "MOVE_ROAR", "MOVE_FLASH"],
                ("slateport","SLATEPORT_TENT_MON_GOLBAT_1"): ["MOVE_ASTONISH", "MOVE_WING_ATTACK", "MOVE_MEAN_LOOK", "MOVE_CONFUSE_RAY"],
                ("slateport","SLATEPORT_TENT_MON_LOUDRED"): ["MOVE_ASTONISH", "MOVE_SCREECH", "MOVE_STOMP", "MOVE_SUPERSONIC"],
                ("fallarbor","FALLARBOR_TENT_MON_LOUDRED"): ["MOVE_STOMP", "MOVE_REST", "MOVE_SCREECH", "MOVE_ASTONISH"],
                ("fallarbor","FALLARBOR_TENT_MON_BARBOACH"): ["MOVE_ROCK_TOMB", "MOVE_WATER_GUN", "MOVE_EARTHQUAKE", "MOVE_WATER_SPORT"],
                ("hill","Normal_0_1_3"): ["MOVE_FIRE_BLAST", "MOVE_SWIFT", "MOVE_QUICK_ATTACK", "MOVE_SAND_ATTACK"],
                ("hill","Normal_3_0_4"): ["MOVE_SKILL_SWAP", "MOVE_AERIAL_ACE", "MOVE_SLEEP_POWDER", "MOVE_TOXIC"],
                ("hill","Variety_0_1_5"): ["MOVE_WATER_PULSE", "MOVE_ICY_WIND", "MOVE_SWIFT", "MOVE_SKILL_SWAP"],
                ("hill","Variety_1_1_1"): ["MOVE_STOMP", "MOVE_ATTRACT", "MOVE_NONE", "MOVE_NONE"],
                ("hill","Variety_1_1_2"): ["MOVE_WING_ATTACK", "MOVE_ATTRACT", "MOVE_NONE", "MOVE_NONE"],
                ("hill","Unique_0_0_4"): ["MOVE_THUNDERBOLT", "MOVE_HEADBUTT", "MOVE_SWIFT", "MOVE_RAIN_DANCE"],
                ("hill","Unique_0_0_5"): ["MOVE_THUNDER", "MOVE_SWIFT", "MOVE_ROAR", "MOVE_RAIN_DANCE"],
                ("hill","Unique_0_1_0"): ["MOVE_ROCK_TOMB", "MOVE_WATER_PULSE", "MOVE_MUD_SPORT", "MOVE_RAIN_DANCE"],
                ("hill","Unique_0_1_2"): ["MOVE_HYDRO_PUMP", "MOVE_ICY_WIND", "MOVE_MIRROR_COAT", "MOVE_RAIN_DANCE"],
                ("hill","Unique_2_1_2"): ["MOVE_PSYCHIC", "MOVE_THUNDER", "MOVE_SWIFT", "MOVE_THUNDER_WAVE"],
                ("hill","Expert_0_0_3"): ["MOVE_DOUBLE_EDGE", "MOVE_FAINT_ATTACK", "MOVE_BRICK_BREAK", "MOVE_REST"],
                ("hill","Expert_0_1_1"): ["MOVE_PSYCHIC", "MOVE_SHADOW_BALL", "MOVE_CALM_MIND", "MOVE_REFLECT"],
                ("hill","Expert_0_1_3"): ["MOVE_PSYCHIC", "MOVE_THUNDERBOLT", "MOVE_SHADOW_BALL", "MOVE_SLUDGE_BOMB"],
                ("hill","Expert_1_1_5"): ["MOVE_RETURN", "MOVE_FAINT_ATTACK", "MOVE_ATTRACT", "MOVE_WILL_O_WISP"],
                ("hill","Expert_2_0_1"): ["MOVE_STRENGTH", "MOVE_COUNTER", "MOVE_REST", "MOVE_ROCK_SLIDE"],
                ("hill","Expert_3_1_2"): ["MOVE_DRAGON_DANCE", "MOVE_WATERFALL", "MOVE_BITE", "MOVE_EARTHQUAKE"],
            }.get((s.domain,s.name))
            if competitive_curated:
                curated=competitive_curated
            if curated:
                self.changes=[c for c in self.changes if c[0]!=s.domain or c[5]!=s.name]
                notes=["hand-reviewed role-preserving alternative"]
                assert len(set(curated)-{"MOVE_NONE"})==sum(m!="MOVE_NONE" for m in curated)
                for slot,(old,new) in enumerate(zip(s.moves,curated)):
                    if old==new: continue
                    assert new in legal,(s.name,new)
                    self.changes.append((s.domain,s.key+slot,s.species,old,new,s.name))
                    notes.append(f"{old}->{new}")
            elif competitive:
                proposed,extra=self.optimize_facility(s,proposed,role_stats,legal)
                for slot,old,new in extra:
                    row=(s.domain,s.key+slot,s.species,old,new,s.name)
                    self.changes.append(row)
                    self.whole_changes.append(row)
                    notes.append(f"{old}->{new} (whole-set coverage)")
            self.reports.append((s.domain,s.name,s.species,affected,weak,"; ".join(notes)))
        # Sorted keys give bounded binary search; duplicates indicate parser error.
        keys=[(d,k) for d,k,*_ in self.changes]
        assert len(keys)==len(set(keys)), "duplicate override key"
        return self

    def render(self):
        lines=["// Generated by tools/audit_split_trainers.py from the pinned game tables.",
               "// Sparse substitutions only. Do not edit entries by hand.",
               "// Each row is key, expected original species, original move, replacement."]
        for d in DOMAIN_ORDER:
            lines.append(f"static const struct SplitMoveRow sSplit_{d}[] =")
            lines.append("{")
            for domain,key,sp,old,new,name in sorted(self.changes,key=lambda x:(x[0],x[1])):
                if domain==d:
                    lines.append(f"    {{{key}, {sp}, {old}, {new}}}, // {name}")
            # Sentinel even for no edits; never returned by valid keys.
            lines += ["    {0xFFFF, 0, 0, 0}", "};", ""]
        return "\n".join(lines)

    def summary(self):
        return {d:{"sets":sum(s.domain==d for s in self.sets),
            "category_changed":sum(bool(r[3]) for r in self.reports if r[0]==d),
            "stat_mismatch":sum(bool(r[4]) for r in self.reports if r[0]==d),
            "updated_sets":len({n for domain,k,sp,old,new,n in self.changes if domain==d}),
            "updated_moves":sum(c[0]==d for c in self.changes),
            "whole_set_moves":sum(c[0]==d for c in self.whole_changes)} for d in DOMAIN_ORDER}


def main():
    p=argparse.ArgumentParser()
    p.add_argument("--tree",type=Path,required=True)
    p.add_argument("--output",type=Path)
    p.add_argument("--verify",type=Path)
    p.add_argument("--report",type=Path)
    a=p.parse_args()
    audit=Audit(a.tree).audit()
    summary=audit.summary()
    print(json.dumps(summary,indent=2))
    if a.output: a.output.write_text(audit.render())
    if a.verify:
        assert a.verify.read_text()==audit.render(),"split balance data differs from reproducible audit"
    if a.report:
        a.report.write_text(json.dumps({"summary":summary,"sets":audit.reports,"changes":audit.changes,"whole_set_metrics":audit.whole_metrics},indent=2)+"\n")


if __name__=="__main__":
    main()
