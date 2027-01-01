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
        self.bulk = {}
        self.verified_eggs = collections.defaultdict(set)
        self.typechart = {}
        self.sets = []
        self.changes = []
        self.whole_changes = []
        self.whole_metrics = []
        self.role_changes = []
        self.role_reasons = []
        self.final_changes = []
        self.final_reasons = []
        self.final_eligible = 0
        self.alternate_changes = []
        self.alternate_reasons = []
        self.alternate_eligible = {}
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
                self.bulk[n.group(1)]=tuple(int(field(b,k,0)) for k in ("baseHP","baseDefense","baseSpDefense","baseSpeed"))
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
                    for i,(label,mb) in enumerate(items(braces(tb,match2.end()-1)[0])):
                        # Keyed by its real slot: placeholders before it (the
                        # Japanese floors' DUMMY_HILL_MON) have no braces.
                        slot=re.search(r"\[(\d+)\]\s*=$",label)
                        if slot: i=int(slot.group(1))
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
        # Individually reviewed fourth-pass alternatives for clear split-era
        # role holes (especially lower-level rentals). Only untouched sets.
        role_manual={
            ("slateport","SLATEPORT_TENT_MON_ZIGZAGOON_1"): ("MOVE_ODOR_SLEUTH","MOVE_DIG"),
            ("slateport","SLATEPORT_TENT_MON_ZIGZAGOON_2"): ("MOVE_MUD_SPORT","MOVE_CUT"),
            ("slateport","SLATEPORT_TENT_MON_WINGULL_1"): ("MOVE_GROWL","MOVE_WATER_GUN"),
            ("slateport","SLATEPORT_TENT_MON_PELIPPER_1"): ("MOVE_WATER_SPORT","MOVE_WATER_PULSE"),
            ("slateport","SLATEPORT_TENT_MON_LOMBRE_1"): ("MOVE_WATER_GUN","MOVE_WATER_PULSE"),
            ("slateport","SLATEPORT_TENT_MON_NINJASK_1"): ("MOVE_DOUBLE_TEAM","MOVE_AERIAL_ACE"),
            ("slateport","SLATEPORT_TENT_MON_NINJASK_2"): ("MOVE_DOUBLE_TEAM","MOVE_AERIAL_ACE"),
            ("slateport","SLATEPORT_TENT_MON_MIGHTYENA_2"): ("MOVE_ODOR_SLEUTH","MOVE_BITE"),
            ("slateport","SLATEPORT_TENT_MON_ARON_1"): ("MOVE_DIG","MOVE_ROCK_TOMB"),
            ("slateport","SLATEPORT_TENT_MON_CACNEA_2"): ("MOVE_POISON_STING","MOVE_GIGA_DRAIN"),
            ("slateport","SLATEPORT_TENT_MON_SWELLOW"): ("MOVE_PECK","MOVE_WING_ATTACK"),
            ("slateport","SLATEPORT_TENT_MON_SHROOMISH_2"): ("MOVE_ABSORB","MOVE_MEGA_DRAIN"),
            ("slateport","SLATEPORT_TENT_MON_PELIPPER_2"): ("MOVE_MIST","MOVE_WATER_PULSE"),
            ("slateport","SLATEPORT_TENT_MON_GOLBAT_2"): ("MOVE_TORMENT","MOVE_WING_ATTACK"),
            ("slateport","SLATEPORT_TENT_MON_KADABRA"): ("MOVE_CONFUSION","MOVE_PSYBEAM"),
            ("slateport","SLATEPORT_TENT_MON_BRELOOM"): ("MOVE_TACKLE","MOVE_MACH_PUNCH"),
            ("verdanturf","VERDANTURF_TENT_MON_WINGULL"): ("MOVE_TWISTER","MOVE_WATER_GUN"),
            ("verdanturf","VERDANTURF_TENT_MON_ARON_1"): ("MOVE_TACKLE","MOVE_ROCK_TOMB"),
            ("verdanturf","VERDANTURF_TENT_MON_NINJASK"): ("MOVE_DIG","MOVE_AERIAL_ACE"),
            ("verdanturf","VERDANTURF_TENT_MON_LOTAD"): ("MOVE_WATER_GUN","MOVE_WATER_PULSE"),
            ("verdanturf","VERDANTURF_TENT_MON_GOLDEEN_2"): ("MOVE_PECK","MOVE_WATERFALL"),
            ("verdanturf","VERDANTURF_TENT_MON_ARON_2"): ("MOVE_TAKE_DOWN","MOVE_ROCK_TOMB"),
            ("verdanturf","VERDANTURF_TENT_MON_MIGHTYENA"): ("MOVE_ODOR_SLEUTH","MOVE_BITE"),
            ("verdanturf","VERDANTURF_TENT_MON_PELIPPER"): ("MOVE_MIST","MOVE_WATER_PULSE"),
            ("verdanturf","VERDANTURF_TENT_MON_TENTACOOL"): ("MOVE_SCREECH","MOVE_ACID"),
            ("fallarbor","FALLARBOR_TENT_MON_POOCHYENA"): ("MOVE_ODOR_SLEUTH","MOVE_BITE"),
            ("fallarbor","FALLARBOR_TENT_MON_NINJASK_2"): ("MOVE_CUT","MOVE_AERIAL_ACE"),
            ("fallarbor","FALLARBOR_TENT_MON_MIGHTYENA"): ("MOVE_SAND_ATTACK","MOVE_BITE"),
            ("fallarbor","FALLARBOR_TENT_MON_GOLBAT"): ("MOVE_DOUBLE_TEAM","MOVE_AERIAL_ACE"),
            ("fallarbor","FALLARBOR_TENT_MON_WINGULL"): ("MOVE_HAIL","MOVE_WATER_GUN"),
            ("fallarbor","FALLARBOR_TENT_MON_BEAUTIFLY"): ("MOVE_HARDEN","MOVE_GUST"),
            ("fallarbor","FALLARBOR_TENT_MON_ARON_2"): ("MOVE_MUD_SLAP","MOVE_ROCK_TOMB"),
            ("brain","TOWER_1_0"): ("MOVE_REFLECT","MOVE_SWIFT"),
            ("brain","DOME_1_1"): ("MOVE_PSYCHIC","MOVE_ICE_PUNCH"),
            ("brain","PALACE_0_0"): ("MOVE_DOUBLE_TEAM","MOVE_BITE"),
            ("brain","ARENA_0_2"): ("MOVE_SHADOW_BALL","MOVE_FAINT_ATTACK"),
            ("brain","ARENA_1_0"): ("MOVE_DOUBLE_EDGE","MOVE_SHADOW_BALL"),
            ("brain","PIKE_1_2"): ("MOVE_RETURN","MOVE_WATERFALL"),
            ("brain","PYRAMID_0_2"): ("MOVE_THUNDER","MOVE_THUNDERBOLT"),
            ("brain","PYRAMID_1_1"): ("MOVE_THUNDER","MOVE_THUNDERBOLT"),
            ("frontier","FRONTIER_MON_GYARADOS_3"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_RAIKOU_2"): ("MOVE_DOUBLE_TEAM","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_LATIOS_2"): ("MOVE_EARTHQUAKE","MOVE_DRAGON_BREATH"),
            ("frontier","FRONTIER_MON_SLOWKING_3"): ("MOVE_EARTHQUAKE","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_TYPHLOSION_1"): ("MOVE_SMOKESCREEN","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_VILEPLUME_2"): ("MOVE_DOUBLE_TEAM","MOVE_PROTECT"),
            ("frontier","FRONTIER_MON_MEGANIUM_3"): ("MOVE_GIGA_DRAIN","MOVE_RAZOR_LEAF"),
        }.get((s.domain,s.name))
        if current==s.moves and role_manual:
            old,cand=role_manual
            assert old in current and cand not in current and cand in legal,(s.name,old,cand)
            assert cand in ordinary_legal or (cand in self.facility_eggs(s) and not original_special),(s.name,cand)
            slot=current.index(old)
            current[slot]=cand
            self.role_changes.append((s.domain,s.key+slot,s.species,old,cand,s.name))
            self.role_reasons.append((s.domain,s.name,"hand-reviewed role completion",0))
            return current,changes
        # Fourth pass: intentionally untouched templates only. This avoids
        # further escalating the 502 sets already adjusted by prior passes.
        # Review a single non-core slot for role holes: redundant weak
        # coverage, obsolete support, the wrong offensive debuff/setup, or a
        # missing attack that matches the original item/stat investment.
        if current==s.moves and sum(x!="MOVE_NONE" for x in current)>=3:
            present=set(current)
            # Preserve puzzle and specialized combo sets, not merely species
            # that have few attacks. Original moves/held items stay intact
            # for the roles that already make sense.
            gimmicks={"SPECIES_WOBBUFFET","SPECIES_WYNAUT","SPECIES_DITTO",
                "SPECIES_SMEARGLE","SPECIES_UNOWN","SPECIES_MAGIKARP",
                "SPECIES_KAKUNA","SPECIES_METAPOD","SPECIES_SILCOON",
                "SPECIES_CASCOON","SPECIES_SHUCKLE","SPECIES_SHEDINJA","SPECIES_SLAKING","SPECIES_SLAKOTH"}
            core_combo={"MOVE_BATON_PASS","MOVE_METRONOME","MOVE_ASSIST","MOVE_MIMIC",
                "MOVE_SKETCH","MOVE_TRANSFORM","MOVE_PERISH_SONG","MOVE_PSYCH_UP",
                "MOVE_REVERSAL","MOVE_FLAIL","MOVE_ENDEAVOR","MOVE_BELLY_DRUM",
                "MOVE_BIDE","MOVE_FOCUS_PUNCH"}
            item_types={"BLACK_BELT":"FIGHTING","BLACK_GLASSES":"DARK","CHARCOAL":"FIRE",
                "DRAGON_FANG":"DRAGON","HARD_STONE":"ROCK","MAGNET":"ELECTRIC",
                "METAL_COAT":"STEEL","MIRACLE_SEED":"GRASS","MYSTIC_WATER":"WATER",
                "NEVER_MELT_ICE":"ICE","POISON_BARB":"POISON","SHARP_BEAK":"FLYING",
                "SILK_SCARF":"NORMAL","SILVER_POWDER":"BUG","SOFT_SAND":"GROUND",
                "SPELL_TAG":"GHOST","TWISTED_SPOON":"PSYCHIC","SEA_INCENSE":"WATER"}
            item_type=next((typ for suffix,typ in item_types.items()
                            if s.item and s.item.endswith(suffix)),None)
            band=bool(s.item and s.item.endswith("CHOICE_BAND"))
            if s.species not in gimmicks and not present & core_combo:
                actual=[x for x in current if x in self.moves and attack(x)>0]
                if actual:
                    by_cat={cat:sum(attack(x) for x in actual if self.moves[x].category==cat)
                            for cat in ("PHYSICAL","SPECIAL")}
                    main_cat=max(by_cat,key=by_cat.get)
                    minor="SPECIAL" if main_cat=="PHYSICAL" else "PHYSICAL"
                    dominant=by_cat[main_cat]>1.7*max(1,by_cat[minor])
                    strongest=max(attack(x) for x in actual)
                    strongest_legacy=max(attack(x,True) for x in actual)
                    reliable=[x for x in actual if x not in {"MOVE_DREAM_EATER","MOVE_SNORE","MOVE_FOCUS_PUNCH"}]
                    strong_stab=any(self.moves[x].type in bas[2] and attack(x)>=0.70*strongest for x in reliable)
                    item_attack=any(self.moves[x].type==item_type and attack(x)>=0.60*strongest for x in reliable)
                    support=[x for x in current if x!="MOVE_NONE" and x in self.moves and self.moves[x].category=="STATUS"]
                    # This list excludes recovery, weather, evasion setup,
                    # paralysis/sleep, protection and signature strategies.
                    filler={"MOVE_GROWL","MOVE_TAIL_WHIP","MOVE_LEER","MOVE_HARDEN",
                            "MOVE_SWEET_SCENT","MOVE_MUD_SPORT","MOVE_WATER_SPORT",
                            "MOVE_SPLASH","MOVE_SAND_ATTACK","MOVE_SMOKESCREEN",
                            "MOVE_FLASH","MOVE_ODOR_SLEUTH","MOVE_FORESIGHT",
                            "MOVE_SUPERSONIC","MOVE_KINESIS","MOVE_SAND_TOMB"}
                    attack_only_holes={"MOVE_TACKLE","MOVE_POUND","MOVE_SCRATCH","MOVE_CUT",
                                      "MOVE_POISON_STING","MOVE_ABSORB","MOVE_WATER_GUN",
                                      "MOVE_EMBER","MOVE_GUST","MOVE_PECK","MOVE_LICK","MOVE_ASTONISH"}
                    utility_repair={
                        "MOVE_SCREECH":("SPECIAL",{"MOVE_METAL_SOUND","MOVE_FAKE_TEARS"}),
                        "MOVE_GROWTH":("PHYSICAL",{"MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN"}),
                        "MOVE_HOWL":("SPECIAL",{"MOVE_GROWTH"}),
                        "MOVE_MEDITATE":("SPECIAL",{"MOVE_GROWTH"}),
                        "MOVE_SHARPEN":("SPECIAL",{"MOVE_GROWTH"}),
                    }
                    role_candidates=[]
                    base,coverage=evaluate(current)
                    hp,defense,spdef,speed=self.bulk[s.species]
                    setup={"MOVE_SWORDS_DANCE","MOVE_DRAGON_DANCE","MOVE_BULK_UP","MOVE_CURSE",
                           "MOVE_CALM_MIND","MOVE_GROWTH","MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN",
                           "MOVE_BELLY_DRUM","MOVE_TAIL_GLOW"}
                    recovery={"MOVE_REST","MOVE_RECOVER","MOVE_SOFT_BOILED","MOVE_WISH","MOVE_MOONLIGHT",
                              "MOVE_SYNTHESIS","MOVE_MORNING_SUN","MOVE_SLACK_OFF","MOVE_MILK_DRINK"}
                    disabling={"MOVE_SLEEP_POWDER","MOVE_SPORE","MOVE_HYPNOSIS","MOVE_LOVELY_KISS",
                               "MOVE_SING","MOVE_THUNDER_WAVE","MOVE_STUN_SPORE","MOVE_GLARE",
                               "MOVE_TOXIC","MOVE_POISON_POWDER","MOVE_WILL_O_WISP","MOVE_YAWN"}
                    evasion={"MOVE_DOUBLE_TEAM","MOVE_MINIMIZE"}
                    # Later facility sets can use a modest tactical slot in
                    # place of inefficient redundant offense or luck-based
                    # filler. Never pile setup or status on a stall set.
                    tactical={}
                    if not band and not present & core_combo:
                        if tier>=1 and len(actual)>=2 and dominant and not present & (setup|recovery):
                            boost=(("MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN") if main_cat=="PHYSICAL" else ("MOVE_GROWTH",))
                            for move in boost:
                                tactical[move]=(0.12,"single-stage offensive role support")
                            if tier==2 and len(actual)>=3 and not support:
                                tactical["MOVE_BULK_UP" if main_cat=="PHYSICAL" else "MOVE_CALM_MIND"]=(0.14,"single-stage offensive role support")
                        if len(actual)>=2 and speed<=85 and not present & disabling:
                            tactical["MOVE_THUNDER_WAVE"]=(0.10,"speed control for slower attacker")
                        if not present & {"MOVE_REFLECT","MOVE_LIGHT_SCREEN"} and (len(actual)>=2 or len(support)>=2):
                            # Only add one screen, and choose the weaker
                            # defensive side so it complements the species.
                            screen="MOVE_REFLECT" if defense<=spdef else "MOVE_LIGHT_SCREEN"
                            tactical[screen]=(0.075,"defensive role support")
                        if "MOVE_REST" in present and "MOVE_SLEEP_TALK" not in present and not (
                            s.item and s.item.endswith(("CHESTO_BERRY","LUM_BERRY"))):
                            tactical["MOVE_SLEEP_TALK"]=(0.20,"make existing Rest usable")
                        if {"MOVE_TOXIC","MOVE_YAWN"} & present and not present & (recovery|evasion|{"MOVE_PROTECT","MOVE_DETECT"}):
                            tactical["MOVE_PROTECT"]=(0.10,"support existing residual strategy")
                        if "MOVE_PROTECT" not in present and "MOVE_DETECT" not in present and s.item and s.item.endswith("LEFTOVERS") and not present & (recovery|evasion):
                            tactical["MOVE_PROTECT"]=(0.08,"complement held recovery item")
                    # No additional stall/luck layers if this is already a
                    # recovery-plus-evasion set.
                    if present & recovery and present & evasion:
                        tactical={}

                    # Keep maximum individual attack near the original
                    # power band when converting weak support into coverage.
                    # Coverage quality can improve without slot power inflation.
                    best_power=max(35 if tier==0 else 45,min(80,max(self.moves[x].power for x in reliable or actual)))
                    nominal_cap=min(60 if tier==0 else 75 if tier==1 else 90,best_power+(12 if tier==0 else 18))
                    strength_cap=max(strongest,strongest_legacy)*(1.36 if tier==2 else 1.28 if tier==1 else 1.20)
                    if not strong_stab:
                        strength_cap=max(strength_cap,
                            max(role_stats.values())*min(nominal_cap,60 if tier==0 else 75)*1.5)
                    quality_cap=max(base,original_legacy*(1.60 if tier==2 else 1.52 if tier==1 else 1.45))
                    # Preserve the ability to use Foresight/Odor Sleuth when
                    # the set would otherwise be unable to hit Ghosts.
                    ghost_coverage=any(self.typechart.get((self.moves[x].type,"GHOST"),1)>0 for x in actual)
                    for slot,old in enumerate(current):
                        m=self.moves.get(old)
                        if not m or old=="MOVE_NONE":
                            continue
                        # Improve the reliability of a weak support move
                        # or replace a redundant effect with an analogous
                        # role-appropriate tactical option. This is not a
                        # wholesale status redesign; weather, recovery,
                        # evasion, signature combos and existing setup remain.
                        support_repair={
                            "MOVE_SUPERSONIC":{"MOVE_CONFUSE_RAY"},
                            "MOVE_GROWL":{"MOVE_CHARM","MOVE_FEATHER_DANCE"},
                            "MOVE_LEER":{"MOVE_SCREECH"},
                            "MOVE_TAIL_WHIP":{"MOVE_SCREECH"},
                            "MOVE_HARDEN":{"MOVE_IRON_DEFENSE","MOVE_BARRIER"},
                            "MOVE_SWEET_SCENT":{"MOVE_REFLECT","MOVE_LIGHT_SCREEN"},
                            "MOVE_KINESIS":{"MOVE_REFLECT","MOVE_LIGHT_SCREEN"},
                            "MOVE_ODOR_SLEUTH":{"MOVE_REFLECT","MOVE_PROTECT"},
                            "MOVE_FORESIGHT":{"MOVE_REFLECT","MOVE_PROTECT"},
                        }
                        if not band and old in support_repair and len(support)>=1:
                            for cand in sorted(support_repair[old] & ordinary_legal):
                                if cand in present or cand in s.moves: continue
                                if old in {"MOVE_ODOR_SLEUTH","MOVE_FORESIGHT"} and not ghost_coverage: continue
                                if old in {"MOVE_LEER","MOVE_TAIL_WHIP"} and (not dominant or main_cat!="PHYSICAL"): continue
                                if old=="MOVE_HARDEN" and ("MOVE_ROLLOUT" in present or {"MOVE_CURSE","MOVE_BULK_UP","MOVE_IRON_DEFENSE","MOVE_BARRIER"} & present): continue
                                # Avoid adding more layers to already
                                # frustrating recovery/evasion stall sets.
                                if {"MOVE_DOUBLE_TEAM","MOVE_MINIMIZE"} & present and {"MOVE_REST","MOVE_RECOVER","MOVE_WISH","MOVE_MOONLIGHT","MOVE_SYNTHESIS","MOVE_SOFT_BOILED"} & present:
                                    continue
                                if cand in {"MOVE_CHARM","MOVE_FEATHER_DANCE","MOVE_SCREECH","MOVE_IRON_DEFENSE","MOVE_BARRIER"} and tier==0:
                                    # In low-tier matches, only a meaningful
                                    # stat/item fit justifies a two-stage move.
                                    if old in {"MOVE_GROWL","MOVE_HARDEN"} and len(actual)>=2: continue
                                    if old in {"MOVE_LEER","MOVE_TAIL_WHIP"} and not band and s.atk_ev<100: continue
                                if cand=="MOVE_CONFUSE_RAY" and {"MOVE_SWAGGER","MOVE_FLATTER","MOVE_ATTRACT"} & present: continue
                                role_candidates.append((0.13,slot,old,cand,"more coherent or reliable support"))
                        if not band and old in utility_repair and dominant and main_cat==utility_repair[old][0]:
                            for cand in sorted(utility_repair[old][1] & ordinary_legal):
                                if cand not in present and cand not in s.moves:
                                    role_candidates.append((1.0,slot,old,cand,"match existing offensive category"))
                        # A fourth attack of marginal value can be traded for
                        # a role-compatible utility slot, but preserve strong
                        # primary STAB, unique coverage and existing combos.
                        redundant=(m.category in ("PHYSICAL","SPECIAL") and
                                   (attack(old)<0.72*strongest or any(
                                   x!=old and self.moves[x].type==m.type and attack(x)>=1.25*attack(old) for x in actual)))
                        fair_filler=(m.category=="STATUS" and old in filler|{"MOVE_ATTRACT","MOVE_DOUBLE_TEAM","MOVE_SWAGGER","MOVE_FLATTER","MOVE_FOCUS_ENERGY"}
                                     and len(actual)>=1 and (len(support)>=2 or len(actual)>=3))
                        if old=="MOVE_FOCUS_ENERGY" and (s.item and s.item.endswith("SCOPE_LENS") or
                            any(self.moves[x].effect=="HIGH_CRITICAL" for x in actual)):
                            fair_filler=False
                        if old in {"MOVE_FORESIGHT","MOVE_ODOR_SLEUTH"} and not ghost_coverage:
                            fair_filler=False
                        if old in {"MOVE_LEER","MOVE_TAIL_WHIP","MOVE_SCREECH"} and dominant and main_cat=="PHYSICAL":
                            fair_filler=False
                        if (fair_filler or (redundant and m.ordinary and old not in protected
                            and len(actual)>=3 and len(support)<=1)) and tactical:
                            for cand,(value,why) in tactical.items():
                                if cand in present or cand in s.moves or cand not in ordinary_legal:
                                    continue
                                if cand in setup and tier==0: continue
                                if m.category=="STATUS" and old==cand: continue
                                if cand=="MOVE_SLEEP_TALK" and old in recovery: continue
                                trial=current[:];trial[slot]=cand
                                quality,result=evaluate(trial)
                                if any(a>0 and b==0 for a,b in zip(coverage,result)): continue
                                # Replacing an attack should not throw away
                                # its reliable primary STAB or major coverage.
                                if m.category!="STATUS":
                                    if m.type in bas[2] and not any(x!=old and self.moves[x].type==m.type and attack(x)>=0.8*attack(old) for x in actual):
                                        continue
                                    if quality<base*(0.94 if tier==2 else 0.97): continue
                                role_candidates.append((value+(quality-base)/base,slot,old,cand,why))
                        # A stat debuff that cannot improve the set's attacks
                        # is lower value than modest coverage; keep useful
                        # physical defense drops for a physical/mixed set.
                        mismatched=(old in {"MOVE_LEER","MOVE_TAIL_WHIP","MOVE_SCREECH"} and dominant and main_cat=="SPECIAL")
                        redundant_attacks=((old in attack_only_holes or m.ordinary) and old not in protected and any(
                            x!=old and self.moves[x].type==m.type and attack(x)>=1.25*attack(old) for x in actual))
                        weak_nonstab=(m.category in ("PHYSICAL","SPECIAL") and m.power>=10
                                      and (old in attack_only_holes or m.ordinary) and old not in protected
                                      and m.type not in bas[2] and attack(old)<0.78*strongest
                                      and (not strong_stab or dominant and m.category!=main_cat))
                        weak_stab=(m.category in ("PHYSICAL","SPECIAL") and m.type in bas[2]
                                   and m.power<=45 and (m.ordinary or old in attack_only_holes)
                                   and old not in protected and m.effect not in {"ABSORB","ALWAYS_HIT","HIGH_CRITICAL"}
                                   and m.secondary_chance<30)
                        if m.category=="STATUS":
                            if old not in filler and not mismatched:
                                continue
                            if old in {"MOVE_ODOR_SLEUTH","MOVE_FORESIGHT"} and not ghost_coverage: continue
                            if old in {"MOVE_MUD_SPORT","MOVE_WATER_SPORT"} and len(support)<2: continue
                            # A useful defensive/status role must not be
                            # stripped simply to increase offense.
                            if len(support)<2 and not band and not mismatched: continue
                            if strong_stab and len(actual)>=2 and not mismatched and not band and (not item_type or item_attack) and len(support)<2:
                                continue
                        elif not (redundant_attacks or weak_nonstab or weak_stab):
                            continue
                        for cand in sorted(legal):
                            if cand in present or cand in protected:
                                continue
                            c=self.moves.get(cand)
                            if not c or not (c.ordinary or (c.effect=="ABSORB" and c.power>=20)):
                                continue
                            if c.target!="MOVE_TARGET_SELECTED" or c.power>nominal_cap or c.accuracy not in range(80,101) and c.accuracy!=0: continue
                            if cand not in ordinary_legal and original_special: continue
                            if weak_stab and not redundant_attacks and c.type!=m.type: continue
                            if weak_stab and c.power>m.power+(20 if tier==0 else 30): continue
                            if dominant and c.category!=main_cat: continue
                            if band and c.category!="PHYSICAL": continue
                            if attack(cand)>strength_cap: continue
                            if attack(cand)<0.48*strongest and not (item_type and c.type==item_type and not item_attack): continue
                            if any(self.moves[x].type==c.type and attack(x)>=0.75*attack(cand) for x in actual if x!=old): continue
                            if m.category!="STATUS":
                                if c.power>m.power+(25 if tier==0 else 35): continue
                                if m.type in bas[2] and c.type!=m.type and not any(
                                    x!=old and self.moves[x].type==m.type and attack(x)>=attack(old) for x in actual):
                                    continue
                                if c.type==m.type and c.category==m.category and c.pp<m.pp and m.power>=60:continue
                            # Prioritize missing STAB/item fit or coverage
                            # that is absent from the initial attacking pair.
                            trial=current[:];trial[slot]=cand
                            quality,result=evaluate(trial)
                            if quality>quality_cap or any(a>0 and b==0 for a,b in zip(coverage,result)): continue
                            gain=(quality-base)/base
                            bonus=(0.025 if c.type in bas[2] and not strong_stab else 0)+(
                                   0.018 if c.type==item_type and not item_attack else 0)
                            if gain+bonus<0.035: continue
                            role_candidates.append((gain+bonus,slot,old,cand,"complete missing offense/role"))
                    if role_candidates:
                        # One additional slot only, even on later-tier sets.
                        score,slot,old,cand,reason=max(role_candidates,key=lambda x:(x[0],-x[1],x[3]))
                        current[slot]=cand
                        role_row=(s.domain,s.key+slot,s.species,old,cand,s.name)
                        self.role_changes.append(role_row)
                        self.role_reasons.append((s.domain,s.name,reason,round(score,4)))
        return current,changes

    def final_facility_review(self):
        """One more variant/role review of untouched Frontier/Tent/Brain sets.

        Score comparable offensive choices and useful tactical equivalents;
        rank substantive improvements instead of changing every template.
        This stage never changes story NPCs or Trainer Hill and does not
        alter an already adjusted set. Keep the original facility tiers.
        """
        domains={"frontier","slateport","verdanturf","fallarbor","brain"}
        existing={(d,n) for d,k,sp,old,new,n in self.changes}
        current_rows={(d,k):new for d,k,sp,old,new,n in self.changes}
        by_species=collections.defaultdict(list)
        for s in self.sets:
            if s.domain in domains:
                by_species[s.species].append((s,tuple(current_rows.get((s.domain,s.key+i),x)
                                                      for i,x in enumerate(s.moves))))
        preserve_species={"SPECIES_MAGIKARP","SPECIES_DITTO","SPECIES_UNOWN","SPECIES_SMEARGLE",
            "SPECIES_WOBBUFFET","SPECIES_WYNAUT","SPECIES_SHUCKLE","SPECIES_SHEDINJA",
            "SPECIES_KAKUNA","SPECIES_METAPOD","SPECIES_SILCOON","SPECIES_CASCOON",
            "SPECIES_SLAKING","SPECIES_SLAKOTH","SPECIES_BELDUM"}
        protected={"MOVE_NONE","MOVE_STRUGGLE","MOVE_RETURN","MOVE_FRUSTRATION","MOVE_HIDDEN_POWER",
            "MOVE_EXPLOSION","MOVE_SELF_DESTRUCT","MOVE_COUNTER","MOVE_MIRROR_COAT",
            "MOVE_FISSURE","MOVE_HORN_DRILL","MOVE_GUILLOTINE","MOVE_SHEER_COLD",
            "MOVE_SEISMIC_TOSS","MOVE_NIGHT_SHADE","MOVE_PSYWAVE","MOVE_SUPER_FANG",
            "MOVE_ENDEAVOR","MOVE_BIDE","MOVE_FLAIL","MOVE_REVERSAL","MOVE_HYPER_BEAM",
            "MOVE_FOCUS_PUNCH","MOVE_WRAP","MOVE_MEAN_LOOK","MOVE_BLOCK",
            "MOVE_FAKE_OUT","MOVE_PURSUIT","MOVE_KNOCK_OFF","MOVE_THIEF","MOVE_COVET",
            "MOVE_QUICK_ATTACK","MOVE_MACH_PUNCH","MOVE_EXTREME_SPEED","MOVE_TRIPLE_KICK",
            "MOVE_ICY_WIND","MOVE_MUD_SLAP","MOVE_MUD_SHOT","MOVE_ROCK_TOMB","MOVE_FACADE",
            "MOVE_TRICK","MOVE_SKILL_SWAP","MOVE_BATON_PASS","MOVE_PERISH_SONG",
            "MOVE_PSYCH_UP","MOVE_METRONOME","MOVE_ASSIST","MOVE_MIMIC","MOVE_SKETCH",
            "MOVE_REST","MOVE_SLEEP_TALK","MOVE_RECOVER","MOVE_SLACK_OFF","MOVE_MILK_DRINK",
            "MOVE_WISH","MOVE_MORNING_SUN","MOVE_MOONLIGHT","MOVE_SYNTHESIS","MOVE_SOFT_BOILED",
            "MOVE_SUBSTITUTE","MOVE_PROTECT","MOVE_DETECT","MOVE_ENDURE",
            "MOVE_RAIN_DANCE","MOVE_SUNNY_DAY","MOVE_SANDSTORM","MOVE_HAIL",
            "MOVE_SOLAR_BEAM","MOVE_ROLLOUT","MOVE_FURY_CUTTER","MOVE_DEFENSE_CURL",
            "MOVE_LEECH_SEED","MOVE_CURSE","MOVE_DRAGON_DANCE","MOVE_SWORDS_DANCE",
            "MOVE_CALM_MIND","MOVE_BULK_UP","MOVE_BELLY_DRUM","MOVE_TAIL_GLOW",
            "MOVE_HYPNOSIS","MOVE_SPORE","MOVE_SLEEP_POWDER","MOVE_LOVELY_KISS",
            "MOVE_DREAM_EATER","MOVE_NIGHTMARE","MOVE_TAUNT","MOVE_ENCORE","MOVE_HAZE"}
        hard_gimmick={"MOVE_METRONOME","MOVE_ASSIST","MOVE_SKETCH","MOVE_TRANSFORM","MOVE_BATON_PASS",
            "MOVE_PERISH_SONG","MOVE_MIMIC","MOVE_TRICK"}
        recovery={"MOVE_REST","MOVE_RECOVER","MOVE_SLACK_OFF","MOVE_MILK_DRINK","MOVE_WISH",
            "MOVE_MORNING_SUN","MOVE_MOONLIGHT","MOVE_SYNTHESIS","MOVE_SOFT_BOILED"}
        setup={"MOVE_CURSE","MOVE_DRAGON_DANCE","MOVE_SWORDS_DANCE","MOVE_CALM_MIND",
            "MOVE_BULK_UP","MOVE_BELLY_DRUM","MOVE_TAIL_GLOW","MOVE_HOWL","MOVE_GROWTH",
            "MOVE_MEDITATE","MOVE_SHARPEN","MOVE_AGILITY","MOVE_AMNESIA","MOVE_IRON_DEFENSE","MOVE_BARRIER"}
        sleep={"MOVE_HYPNOSIS","MOVE_SPORE","MOVE_SLEEP_POWDER","MOVE_LOVELY_KISS","MOVE_SING","MOVE_YAWN"}
        afflict=sleep|{"MOVE_THUNDER_WAVE","MOVE_STUN_SPORE","MOVE_GLARE","MOVE_TOXIC","MOVE_WILL_O_WISP","MOVE_POISON_POWDER"}
        luck={"MOVE_ATTRACT","MOVE_DOUBLE_TEAM","MOVE_MINIMIZE","MOVE_SWAGGER","MOVE_FLATTER",
            "MOVE_SAND_ATTACK","MOVE_SMOKESCREEN","MOVE_FLASH","MOVE_KINESIS","MOVE_SUPERSONIC"}
        item_types={"BLACK_BELT":"FIGHTING","BLACK_GLASSES":"DARK","CHARCOAL":"FIRE","DRAGON_FANG":"DRAGON",
            "HARD_STONE":"ROCK","MAGNET":"ELECTRIC","METAL_COAT":"STEEL","MIRACLE_SEED":"GRASS",
            "MYSTIC_WATER":"WATER","NEVER_MELT_ICE":"ICE","POISON_BARB":"POISON","SHARP_BEAK":"FLYING",
            "SILK_SCARF":"NORMAL","SILVER_POWDER":"BUG","SOFT_SAND":"GROUND","SPELL_TAG":"GHOST",
            "TWISTED_SPOON":"PSYCHIC","SEA_INCENSE":"WATER"}
        reliable_equiv={"MOVE_FIRE_BLAST":"MOVE_FLAMETHROWER","MOVE_BLIZZARD":"MOVE_ICE_BEAM",
            "MOVE_THUNDER":"MOVE_THUNDERBOLT","MOVE_HYDRO_PUMP":"MOVE_SURF",
            "MOVE_MEGA_KICK":"MOVE_BODY_SLAM","MOVE_MEGA_PUNCH":"MOVE_STRENGTH",
            "MOVE_IRON_TAIL":"MOVE_STEEL_WING","MOVE_DYNAMIC_PUNCH":"MOVE_BRICK_BREAK",
            "MOVE_CROSS_CHOP":"MOVE_BRICK_BREAK","MOVE_ZAP_CANNON":"MOVE_SHOCK_WAVE",
            "MOVE_SUPERSONIC":"MOVE_CONFUSE_RAY","MOVE_SING":"MOVE_HYPNOSIS"}
        priority={"MOVE_QUICK_ATTACK","MOVE_MACH_PUNCH","MOVE_EXTREME_SPEED"}
        # Explicit final review for remaining species whose split-era role
        # is clearly improved by one legal choice. Prefer these reviewed
        # alternatives over automatic variant diversification.
        curated_final={
            ("brain","DOME_0_1"): ("MOVE_BRICK_BREAK","MOVE_DRAGON_DANCE"),
            ("brain","PIKE_1_1"): ("MOVE_SCREECH","MOVE_IRON_TAIL"),
            ("brain","PYRAMID_1_0"): ("MOVE_BLIZZARD","MOVE_ICE_BEAM"),
            ("brain","PALACE_1_0"): ("MOVE_ROAR","MOVE_CRUNCH"),
            ("brain","ARENA_0_0"): ("MOVE_ROCK_TOMB","MOVE_ROCK_SLIDE"),
            ("frontier","FRONTIER_MON_GYARADOS_1"): ("MOVE_RETURN","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_GYARADOS_4"): ("MOVE_RETURN","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_WAILORD_2"): ("MOVE_DOUBLE_EDGE","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_SALAMENCE_4"): ("MOVE_DOUBLE_EDGE","MOVE_DRAGON_CLAW"),
            ("frontier","FRONTIER_MON_TYRANITAR_8"): ("MOVE_THUNDER_WAVE","MOVE_CRUNCH"),
            ("frontier","FRONTIER_MON_VENUSAUR_3"): ("MOVE_SLUDGE_BOMB","MOVE_RAZOR_LEAF"),
            ("frontier","FRONTIER_MON_MANECTRIC_3"): ("MOVE_IRON_TAIL","MOVE_TOXIC"),
            ("frontier","FRONTIER_MON_GOLEM_2"): ("MOVE_DOUBLE_TEAM","MOVE_ROCK_TOMB"),
            ("frontier","FRONTIER_MON_AGGRON_2"): ("MOVE_FOCUS_PUNCH","MOVE_IRON_TAIL"),
            ("frontier","FRONTIER_MON_WAILORD_3"): ("MOVE_DOUBLE_TEAM","MOVE_ICE_BEAM"),
            ("frontier","FRONTIER_MON_WHISCASH_1"): ("MOVE_ROCK_SLIDE","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_MUK_3"): ("MOVE_ICE_PUNCH","MOVE_GIGA_DRAIN"),
            ("frontier","FRONTIER_MON_GRANBULL_2"): ("MOVE_ICE_PUNCH","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_RAIKOU_1"): ("MOVE_THUNDER_WAVE","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_RAIKOU_5"): ("MOVE_DOUBLE_EDGE","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_ENTEI_6"): ("MOVE_ROAR","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_ARTICUNO_4"): ("MOVE_DOUBLE_EDGE","MOVE_WATER_PULSE"),
            ("frontier","FRONTIER_MON_ELECTRODE_2"): ("MOVE_DOUBLE_TEAM","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_MILTANK_4"): ("MOVE_DOUBLE_TEAM","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_METAGROSS_3"): ("MOVE_DOUBLE_TEAM","MOVE_ROCK_SLIDE"),
            ("frontier","FRONTIER_MON_TAUROS_2"): ("MOVE_DOUBLE_TEAM","MOVE_ROCK_TOMB"),
            ("frontier","FRONTIER_MON_EXEGGUTOR_1"): ("MOVE_LIGHT_SCREEN","MOVE_PSYCHIC"),
            ("frontier","FRONTIER_MON_VENUSAUR_1"): ("MOVE_SUNNY_DAY","MOVE_SLUDGE_BOMB"),
            ("frontier","FRONTIER_MON_PORYGON2_2"): ("MOVE_THUNDER_WAVE","MOVE_THUNDERBOLT"),
            ("frontier","FRONTIER_MON_ARTICUNO_1"): ("MOVE_ICY_WIND","MOVE_REST"),
            ("slateport","SLATEPORT_TENT_MON_SHROOMISH_1"): ("MOVE_TACKLE","MOVE_HEADBUTT"),
            ("slateport","SLATEPORT_TENT_MON_LOTAD"): ("MOVE_SYNTHESIS","MOVE_WATER_PULSE"),
            ("verdanturf","VERDANTURF_TENT_MON_BARBOACH"): ("MOVE_WATER_GUN","MOVE_WATERFALL"),
            ("slateport","SLATEPORT_TENT_MON_BARBOACH"): ("MOVE_WATER_GUN","MOVE_WATERFALL"),
            ("slateport","SLATEPORT_TENT_MON_MARILL_2"): ("MOVE_WATER_GUN","MOVE_WATER_PULSE"),
            ("slateport","SLATEPORT_TENT_MON_SWABLU"): ("MOVE_PECK","MOVE_AERIAL_ACE"),
            ("slateport","SLATEPORT_TENT_MON_MACHOKE"): ("MOVE_LEER","MOVE_ROCK_TOMB"),
            ("verdanturf","VERDANTURF_TENT_MON_MACHOP"): ("MOVE_LEER","MOVE_KARATE_CHOP"),
            ("verdanturf","VERDANTURF_TENT_MON_GRAVELER"): ("MOVE_ROCK_SMASH","MOVE_DIG"),
            ("verdanturf","VERDANTURF_TENT_MON_LOUDRED"): ("MOVE_UPROAR","MOVE_STOMP"),
            ("verdanturf","VERDANTURF_TENT_MON_MACHOKE"): ("MOVE_LEER","MOVE_ROCK_TOMB"),
            ("fallarbor","FALLARBOR_TENT_MON_NUMEL"): ("MOVE_TACKLE","MOVE_ROCK_TOMB"),
            ("fallarbor","FALLARBOR_TENT_MON_LINOONE_1"): ("MOVE_ROCK_SMASH","MOVE_DIG"),
            ("fallarbor","FALLARBOR_TENT_MON_NINCADA"): ("MOVE_FURY_SWIPES","MOVE_AERIAL_ACE"),
            ("fallarbor","FALLARBOR_TENT_MON_PELIPPER"): ("MOVE_DOUBLE_TEAM","MOVE_WING_ATTACK"),
            ("fallarbor","FALLARBOR_TENT_MON_WAILMER"): ("MOVE_SPLASH","MOVE_WATERFALL"),
        }
        final=[]
        for s in self.sets:
            if s.domain not in domains or (s.domain,s.name) in existing or s.species in preserve_species:
                continue
            present=set(s.moves)
            reviewed=curated_final.get((s.domain,s.name))
            if reviewed:
                old,new=reviewed
                direct=self.lineage_moves(s.species,s.level)
                assert old in s.moves and new not in present and (new in direct or (
                    new in self.facility_eggs(s) and all(x=="MOVE_NONE" or x in direct for x in s.moves))),(s.name,old,new)
                final.append((1.0,s.domain,s.key+s.moves.index(old),s.species,old,new,s.name,"hand-reviewed final role/coverage"))
                continue
            if present & hard_gimmick or sum(x!="MOVE_NONE" for x in s.moves)<3: continue
            bases=self.species[s.species];stab=bases[2]
            stats=self.stats(s,bases)
            if {"MOVE_SWORDS_DANCE","MOVE_DRAGON_DANCE","MOVE_BULK_UP","MOVE_BELLY_DRUM","MOVE_HOWL","MOVE_MEDITATE"} & present or ("MOVE_CURSE" in present and "GHOST" not in stab):
                stats["PHYSICAL"]*=1.45
            if {"MOVE_CALM_MIND","MOVE_GROWTH","MOVE_TAIL_GLOW"} & present: stats["SPECIAL"]*=1.45
            tier=2 if s.domain=="brain" or (s.domain=="frontier" and s.key//4>=372) else 1 if s.domain=="frontier" and s.key//4>=162 else 0
            item_type=next((t for key,t in item_types.items() if s.item and s.item.endswith(key)),None)
            band=bool(s.item and s.item.endswith("CHOICE_BAND"))
            hp,defense,spdef,speed=self.bulk[s.species]
            ordinary_legal=self.lineage_moves(s.species,s.level)
            legal=ordinary_legal.copy()
            original_special={x for x in present if x!="MOVE_NONE" and x not in ordinary_legal}
            if not original_special: legal|=self.facility_eggs(s)
            legal|=self.legal(s)
            # Approximate repeatable attack strength and reliability. This is
            # a ranking heuristic, not an emulator or a win-rate forecast.
            def power(name,legacy=False):
                m=self.moves.get(name)
                if not m or m.category=="STATUS": return 0
                bp=102 if name in {"MOVE_RETURN","MOVE_FRUSTRATION"} else m.power
                if bp<=1: return 0
                cat=m.old_category if legacy else m.category
                if name in {"MOVE_FURY_SWIPES","MOVE_FURY_ATTACK","MOVE_PIN_MISSILE","MOVE_BULLET_SEED","MOVE_ROCK_BLAST","MOVE_ARM_THRUST"}: bp*=3
                elif name in {"MOVE_DOUBLE_KICK","MOVE_TWINEEDLE","MOVE_BONEMERANG","MOVE_DOUBLE_HIT"}: bp*=2
                elif name=="MOVE_TRIPLE_KICK": bp*=5.2
                elif name in {"MOVE_DOUBLE_EDGE","MOVE_TAKE_DOWN","MOVE_SUBMISSION"}: bp*=0.85
                elif name in {"MOVE_HYPER_BEAM","MOVE_FLY","MOVE_DIG","MOVE_DIVE","MOVE_RAZOR_WIND","MOVE_SKULL_BASH"}: bp*=0.68
                elif name in {"MOVE_EXPLOSION","MOVE_SELF_DESTRUCT"}: bp*=0.25
                elif name in {"MOVE_DREAM_EATER","MOVE_FOCUS_PUNCH","MOVE_SNORE"}: bp*=0.55
                elif name in {"MOVE_OVERHEAT"}: bp*=0.80
                hit=(m.accuracy or 100)/100
                if name=="MOVE_THUNDER" and "MOVE_RAIN_DANCE" in present: hit=1
                if "MOVE_RAIN_DANCE" in present:
                    bp*=1.35 if m.type=="WATER" else 0.65 if m.type=="FIRE" else 1
                if "MOVE_SUNNY_DAY" in present:
                    bp*=1.35 if m.type=="FIRE" else 0.65 if m.type=="WATER" else 1
                result=bp*hit*stats[cat]*(1.5 if m.type in stab else 1)*(1.1 if m.type==item_type else 1)
                # Priority is valuable but not automatically as strong as
                # a full-power move; PP is deliberately only a small term.
                result*=1.08 if name in priority else 1
                return result
            actual=[x for x in s.moves if power(x)>0]
            if not actual: continue
            strongest=max(power(x) for x in actual)
            legacy_strongest=max(power(x,True) for x in actual)
            by_cat={cat:sum(power(x) for x in actual if self.moves[x].category==cat) for cat in ("PHYSICAL","SPECIAL")}
            main=max(by_cat,key=by_cat.get);minor="SPECIAL" if main=="PHYSICAL" else "PHYSICAL"
            dominant=by_cat[main]>1.45*max(1,by_cat[minor])
            stab_strength=max((power(x) for x in actual if self.moves[x].type in stab),default=0)
            support=[x for x in s.moves if x!="MOVE_NONE" and self.moves.get(x) and self.moves[x].category=="STATUS"]
            # Preserve sets whose core plan is explicitly luck/stall based,
            # but consider a weak extra attacking/utility slot elsewhere.
            stall=bool(present & recovery and (len(support)>=3 or present & {"MOVE_DOUBLE_TEAM","MOVE_MINIMIZE"}))
            peer_sets=[set(m for m in moves if m!="MOVE_NONE") for peer,moves in by_species[s.species] if peer.name!=s.name]
            similarity=max((len(present & peer) for peer in peer_sets),default=0)
            vectors={}
            def vector(x,legacy=False):
                k=(x,legacy)
                if k not in vectors:
                    m=self.moves.get(x);v=power(x,legacy)
                    mult=self.effect_vectors.get(m.type) if m else None
                    vectors[k]=tuple(v*q for q in mult) if mult else (0,)*len(self.matchups)
                return vectors[k]
            def quality(moves,legacy=False):
                v=[vector(x,legacy) for x in moves]
                first=[]; second=[];third=[]
                for values in zip(*v):
                    z=sorted(values,reverse=True);first.append(z[0]);second.append(z[1]);third.append(z[2]+0.4*z[3])
                score=(sum(first)+0.33*sum(second)+0.15*sum(third))/len(first)+0.08*max(power(x,legacy) for x in moves)
                return score,first
            base,cov=quality(s.moves); legacy,_=quality(s.moves,True)
            if base<=0 or legacy<=0: continue
            limit=max(base,legacy*(1.43 if tier==2 else 1.32 if tier==1 else 1.25))
            candidates=[]
            # Legal, useful tactical options conditional on the actual role.
            tact={}
            if not band and not stall:
                if not present & setup and dominant and len(actual)>=2 and not present & recovery:
                    for x in (("MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN") if main=="PHYSICAL" else ("MOVE_GROWTH",)):
                        if tier>=1:tact[x]=(0.13,"one-stage setup fits attacking category")
                    if tier>=1 and len(actual)>=2 and len(support)<=1:
                        tact["MOVE_BULK_UP" if main=="PHYSICAL" else "MOVE_CALM_MIND"]=(0.14,"one-stage setup fits attacking category")
                    if tier>=1 and 45<=speed<=90 and len(actual)>=2:
                        tact["MOVE_AGILITY"]=(0.11,"speed setup for existing offense")
                if speed<=105 and not present & afflict and len(actual)>=1:
                    tact["MOVE_THUNDER_WAVE"]=(0.115,"speed control")
                    if main=="PHYSICAL" and stab & {"GRASS","POISON"}: tact["MOVE_STUN_SPORE"]=(0.105,"speed control")
                if not present & {"MOVE_REFLECT","MOVE_LIGHT_SCREEN"}:
                    tact["MOVE_REFLECT" if defense<=spdef else "MOVE_LIGHT_SCREEN"]=(0.105,"screen covers weaker defense")
                elif len(actual)>=2 and not present & (recovery|setup):
                    other="MOVE_REFLECT" if "MOVE_LIGHT_SCREEN" in present else "MOVE_LIGHT_SCREEN"
                    if other not in present:tact[other]=(0.09,"complements existing screen")
                if tier>=1 and speed>=85 and len(actual)>=2 and not present & {"MOVE_TAUNT","MOVE_ENCORE","MOVE_TORMENT"}:
                    tact["MOVE_TAUNT"]=(0.12,"fast attacker can disrupt opposing setup")
                sub_item=bool(s.item and s.item.endswith(("LEFTOVERS","SALAC_BERRY","LIECHI_BERRY","PETAYA_BERRY","GANLON_BERRY","APICOT_BERRY")))
                if tier>=1 and len(actual)>=2 and not present & (recovery|setup|{"MOVE_SUBSTITUTE","MOVE_DOUBLE_TEAM","MOVE_MINIMIZE"}) and (sub_item or "MOVE_FOCUS_PUNCH" in present):
                    tact["MOVE_SUBSTITUTE"]=(0.10,"Substitute fits held item or Focus Punch")
                if len(actual)>=2 and not present & (recovery|{"MOVE_DOUBLE_TEAM","MOVE_MINIMIZE"}) and s.item and s.item.endswith(("CHESTO_BERRY","LUM_BERRY")) and hp>=75 and max(defense,spdef)>=90:
                    tact["MOVE_REST"]=(0.11,"fits existing status-curing berry")
                if "MOVE_REST" in present and "MOVE_SLEEP_TALK" not in present and not (s.item and s.item.endswith(("CHESTO_BERRY","LUM_BERRY"))):
                    tact["MOVE_SLEEP_TALK"]=(0.17,"supports existing Rest")
                if not present & (recovery|{"MOVE_PROTECT","MOVE_DETECT"}) and (s.item and s.item.endswith("LEFTOVERS") or present & {"MOVE_TOXIC","MOVE_YAWN"}):
                    tact["MOVE_PROTECT"]=(0.105,"fits existing item or residual role")
                if not present & afflict and len(actual)>=2:
                    if defense<spdef: tact["MOVE_WILL_O_WISP"]=(0.11,"weakens opposing physical offense")
                    if speed>65 and tier>=1 and not present & recovery: tact["MOVE_TOXIC"]=(0.085,"complements offensive coverage")
            for i,old in enumerate(s.moves):
                m=self.moves.get(old)
                if not m or old in protected: continue
                if old in {"MOVE_SWAGGER","MOVE_FLATTER"} and "MOVE_PSYCH_UP" in present:continue
                if old in {"MOVE_ODOR_SLEUTH","MOVE_FORESIGHT"} and not any(self.typechart.get((self.moves[x].type,"GHOST"),1)>0 for x in actual):
                    continue
                # Same-role reliability equivalents, not upgrades for their
                # own sake. Keep the rain/Thunder and high-accuracy gimmicks.
                equiv=reliable_equiv.get(old)
                if equiv in legal and equiv not in present and not (old=="MOVE_THUNDER" and "MOVE_RAIN_DANCE" in present):
                    c=self.moves[equiv]
                    trial=s.moves[:];trial[i]=equiv
                    q,newcov=quality(trial)
                    if m.category=="STATUS":
                        if not stall:
                            candidates.append((0.18,i,old,equiv,"more reliable equivalent support"))
                    elif c.category==m.category and c.type==m.type and c.target==m.target and q>=base*0.93 and not any(a>0 and b==0 for a,b in zip(cov,newcov)):
                        candidates.append((0.12+(q-base)/base,i,old,equiv,"more reliable equivalent attack"))
                filler=old in luck|{"MOVE_GROWL","MOVE_LEER","MOVE_TAIL_WHIP","MOVE_HARDEN",
                    "MOVE_SWEET_SCENT","MOVE_ODOR_SLEUTH","MOVE_FORESIGHT","MOVE_WATER_SPORT","MOVE_MUD_SPORT",
                    "MOVE_SCARY_FACE","MOVE_AGILITY","MOVE_TORMENT","MOVE_KINESIS","MOVE_FOCUS_ENERGY"}
                weak_attack=(m.category!="STATUS" and power(old)>0 and (power(old)<strongest*0.82 or
                             any(x!=old and self.moves[x].type==m.type and power(x)>=power(old) for x in actual)))
                if m.category=="STATUS" and not filler and not (band and old not in protected): continue
                if m.category=="STATUS" and old in {"MOVE_SCARY_FACE","MOVE_AGILITY"} and speed<80: continue
                if m.category=="STATUS" and old in {"MOVE_LEER","MOVE_TAIL_WHIP"} and main=="PHYSICAL" and len(actual)>=2:continue
                if m.category=="STATUS" and old=="MOVE_FOCUS_ENERGY" and ((s.item and s.item.endswith("SCOPE_LENS")) or any(self.moves[x].effect=="HIGH_CRITICAL" for x in actual)):
                    continue
                # Don't remove major primary STAB merely to add a support.
                for cand,(value,reason) in tact.items():
                    if cand not in ordinary_legal or cand in present:continue
                    if m.category!="STATUS":
                        if not weak_attack or len(actual)<3 or len(support)>1:continue
                        if m.type in stab and not any(x!=old and self.moves[x].type==m.type and power(x)>=0.8*power(old) for x in actual):continue
                    elif not filler or stall:continue
                    trial=s.moves[:];trial[i]=cand
                    q,newcov=quality(trial)
                    if q<base*(0.92 if tier==2 else 0.96) or any(a>0 and b==0 for a,b in zip(cov,newcov)):continue
                    candidates.append((value+(q-base)/base,i,old,cand,reason))
                # Reconsider comparable attacks and variant diversity.
                # Unlike prior passes, a low-impact status can become a
                # modest attacking option, or a redundant specialist move
                # can be exchanged for distinct, comparable coverage.
                if m.category=="STATUS" and (stall or len(support)<2 and not band):continue
                if m.category!="STATUS" and not m.ordinary and old not in priority and m.effect not in {
                    "ABSORB","MULTI_HIT","DOUBLE_HIT","RECOIL","TRIPLE_KICK","RECHARGE","QUICK_ATTACK","ALWAYS_HIT"}:
                    continue
                occupied=[x for x in actual if x!=old]
                role_hole=(m.category=="STATUS" or weak_attack or m.category!=m.old_category or
                           dominant and m.category!=main or stab_strength<0.7*strongest)
                if not role_hole and similarity<2:continue
                for cand in sorted(legal):
                    c=self.moves.get(cand)
                    if cand in present or not c or (cand in protected and cand not in priority) or c.category=="STATUS":continue
                    if not (c.ordinary or c.effect=="ABSORB" or cand in priority or c.effect=="RECOIL"):continue
                    if c.accuracy not in range(75,101) and c.accuracy!=0:continue
                    if m.category=="STATUS":
                        if c.target!="MOVE_TARGET_SELECTED":continue
                    elif c.target!=m.target:continue
                    if c.effect=="ABSORB" and m.effect!="ABSORB" and (len(recovery & present)+len({"MOVE_LEECH_SEED","MOVE_INGRAIN"} & present))>=2:continue
                    if m.category!="STATUS" and c.type==m.type and c.category==m.category:
                        # Equivalent or worse clones do not make the set
                        # better: preserve guaranteed hits, crits and
                        # meaningful secondary effects when feasible.
                        if m.effect=="ALWAYS_HIT" and c.effect!="ALWAYS_HIT":continue
                        if m.effect=="HIGH_CRITICAL" and c.effect!="HIGH_CRITICAL" and power(cand)<power(old)*1.12:continue
                        if m.power==c.power and m.category==c.category and m.accuracy>=c.accuracy:
                            if c.effect==m.effect or (c.effect=="FLINCH_HIT" and speed<80) or c.secondary_chance<=m.secondary_chance:continue
                    if m.category!="STATUS" and m.effect in {"ALWAYS_HIT","HIGH_CRITICAL"} and c.effect!=m.effect and c.type!=m.type and power(cand)<power(old)*0.85:continue
                    if band and c.category!="PHYSICAL":continue
                    # Limit early power and relative burst. Variety is not
                    # a reason to hand low-tier rentals a nuke.
                    max_power=(60 if tier==0 else 80 if tier==1 else 100) if m.category=="STATUS" else m.power+(20 if tier==0 else 30 if tier==1 else 35)
                    if c.power>max_power:continue
                    if power(cand)>max(strongest,legacy_strongest)*(1.20 if tier==2 else 1.10) and not (m.category=="STATUS" and c.type in stab and stab_strength<0.5*strongest):
                        continue
                    if m.category=="STATUS" and power(cand)<0.45*strongest and cand not in priority:continue
                    if m.category!="STATUS" and m.type in stab and c.type!=m.type:
                        other_same=any(self.moves[x].type==m.type and power(x)>=0.8*power(old) for x in occupied)
                        alternative_stab=any(self.moves[x].type in stab and power(x)>=1.2*power(old) for x in occupied)
                        shifted_weak=m.category!=m.old_category and power(old)<0.80*power(old,True)
                        if not other_same and not (shifted_weak and alternative_stab):continue
                    if c.type!=m.type and any(self.moves[x].type==c.type and power(x)>=0.85*power(cand) for x in occupied):continue
                    if m.category!="STATUS" and m.power>=70 and c.type==m.type and c.category==m.category and (c.accuracy<m.accuracy or c.pp<m.pp) and power(cand)<1.2*power(old):continue
                    trial=s.moves[:];trial[i]=cand
                    q,newcov=quality(trial)
                    if q>limit or any(a>0 and b==0 for a,b in zip(cov,newcov)):continue
                    gain=(q-base)/base
                    # Distinct same-species alternatives are useful only
                    # if coverage remains comparable and the move itself
                    # is fit for that template's actual stat/held item.
                    new_similarity=max((len(set(trial)&peer) for peer in peer_sets),default=0)
                    diversity=0.035 if similarity>=2 and new_similarity<similarity and q>=base*0.97 and power(cand)>=0.70*power(old) else 0
                    stat_fit=0.025 if dominant and c.category==main and m.category!=main and power(cand)>=0.75*power(old) else 0
                    stab_fit=0.03 if c.type in stab and stab_strength<0.7*strongest and power(cand)>=0.55*strongest else 0
                    item_fit=0.025 if c.type==item_type and all(self.moves[x].type!=item_type for x in occupied) else 0
                    reliability=0.025 if m.category!="STATUS" and c.type==m.type and c.accuracy>=m.accuracy+10 and power(cand)>=0.8*power(old) else 0
                    priority_fit=0.025 if cand in priority and cand not in present and len(actual)>=2 and q>=base*0.96 else 0
                    if m.category=="STATUS" and len(support)>=2 and q>=base:stat_fit+=0.015
                    score=gain+diversity+stat_fit+stab_fit+item_fit+reliability+priority_fit
                    if score<0.028 or gain<(-0.035 if diversity or reliability or priority_fit else -0.01):continue
                    if m.category!="STATUS" and power(cand)<0.55*power(old) and gain<0.10:continue
                    reason=("type/stat-aligned alternative" if stat_fit or stab_fit or item_fit else
                            "distinct comparable variant coverage" if diversity else "reliable or useful offensive alternative")
                    candidates.append((score,i,old,cand,reason))
            if candidates:
                score,i,old,cand,reason=max(candidates,key=lambda x:(x[0],-x[1],x[3]))
                final.append((score,s.domain,s.key+i,s.species,old,cand,s.name,reason))
        # Rank the strongest eligible changes to the requested ~700
        # Frontier/Tent/Brain templates. No fixed quotas per species/tier.
        already=sum(1 for d,n in existing if d in domains)
        for score,d,key,sp,old,new,name,why in sorted(final,key=lambda x:(-x[0],x[1],x[2],x[5]))[:max(0,700-already)]:
            row=(d,key,sp,old,new,name)
            self.final_changes.append(row)
            self.changes.append(row)
            self.final_reasons.append((d,name,why,round(score,4)))
        self.final_eligible=len(final)

    def alternate_archetype_review(self):
        """Broaden split-mode variants without increasing their power tier.

        Remaining Frontier/Tent templates may already be coherent; find
        comparable but strategically distinct options rather than require
        every change to be a raw damage upgrade. Rank a single new slot per
        untouched set, with separate requested 85% ceilings for each pool.
        """
        domains={"frontier","slateport","verdanturf","fallarbor"}
        changed={(d,n) for d,k,sp,old,new,n in self.changes}
        rows={(d,k):new for d,k,sp,old,new,n in self.changes}
        peers=collections.defaultdict(list)
        for s in self.sets:
            if s.domain in domains:
                peers[s.species].append((s.name,set(rows.get((s.domain,s.key+i),x) for i,x in enumerate(s.moves))-{"MOVE_NONE"}))
        no_species={"SPECIES_MAGIKARP","SPECIES_DITTO","SPECIES_UNOWN","SPECIES_SMEARGLE","SPECIES_WOBBUFFET","SPECIES_WYNAUT",
                    "SPECIES_SHUCKLE","SPECIES_SHEDINJA","SPECIES_KAKUNA","SPECIES_METAPOD","SPECIES_SILCOON","SPECIES_CASCOON","SPECIES_BELDUM"}
        protected={"MOVE_NONE","MOVE_STRUGGLE","MOVE_HIDDEN_POWER","MOVE_COUNTER","MOVE_MIRROR_COAT","MOVE_EXPLOSION",
                   "MOVE_SELF_DESTRUCT","MOVE_FISSURE","MOVE_HORN_DRILL","MOVE_GUILLOTINE","MOVE_SHEER_COLD","MOVE_SEISMIC_TOSS",
                   "MOVE_NIGHT_SHADE","MOVE_PSYWAVE","MOVE_SUPER_FANG","MOVE_ENDEAVOR","MOVE_BIDE","MOVE_FLAIL","MOVE_REVERSAL",
                   "MOVE_TRICK","MOVE_SKILL_SWAP","MOVE_BATON_PASS","MOVE_PERISH_SONG","MOVE_PSYCH_UP","MOVE_MIMIC","MOVE_ASSIST",
                   "MOVE_METRONOME","MOVE_SKETCH","MOVE_MEAN_LOOK","MOVE_BLOCK","MOVE_PURSUIT","MOVE_FAKE_OUT","MOVE_KNOCK_OFF",
                   "MOVE_QUICK_ATTACK","MOVE_MACH_PUNCH","MOVE_EXTREME_SPEED","MOVE_TRIPLE_KICK","MOVE_SLEEP_TALK","MOVE_ENDURE",
                   "MOVE_RAIN_DANCE","MOVE_SUNNY_DAY","MOVE_SANDSTORM","MOVE_HAIL","MOVE_SOLAR_BEAM","MOVE_FOCUS_PUNCH",
                   "MOVE_DREAM_EATER","MOVE_NIGHTMARE","MOVE_FUTURE_SIGHT","MOVE_DESTINY_BOND","MOVE_MEMENTO","MOVE_FURY_CUTTER"}
        # These are deliberately unusual facilities/puzzle strategies.
        hard_gimmick={"MOVE_METRONOME","MOVE_ASSIST","MOVE_TRANSFORM","MOVE_SKETCH","MOVE_TRICK","MOVE_PERISH_SONG"}
        sleep={"MOVE_HYPNOSIS","MOVE_SING","MOVE_SLEEP_POWDER","MOVE_SPORE","MOVE_LOVELY_KISS","MOVE_GRASS_WHISTLE","MOVE_YAWN"}
        para={"MOVE_THUNDER_WAVE","MOVE_GLARE","MOVE_STUN_SPORE"}
        burn={"MOVE_WILL_O_WISP"}
        poison={"MOVE_TOXIC","MOVE_POISON_POWDER"}
        confusion={"MOVE_SUPERSONIC","MOVE_CONFUSE_RAY","MOVE_SWAGGER","MOVE_FLATTER","MOVE_SWEET_KISS","MOVE_TEETER_DANCE"}
        infliction=sleep|para|burn|poison
        recovery={"MOVE_REST","MOVE_RECOVER","MOVE_SOFT_BOILED","MOVE_SLACK_OFF","MOVE_MILK_DRINK","MOVE_WISH","MOVE_MORNING_SUN","MOVE_MOONLIGHT","MOVE_SYNTHESIS"}
        evade={"MOVE_DOUBLE_TEAM","MOVE_MINIMIZE","MOVE_SAND_ATTACK","MOVE_SMOKESCREEN","MOVE_FLASH","MOVE_KINESIS"}
        screens={"MOVE_REFLECT","MOVE_LIGHT_SCREEN"}
        phaze={"MOVE_ROAR","MOVE_WHIRLWIND","MOVE_HAZE","MOVE_TAUNT","MOVE_ENCORE"}
        phys_setup={"MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN","MOVE_BULK_UP","MOVE_CURSE","MOVE_SWORDS_DANCE","MOVE_DRAGON_DANCE","MOVE_BELLY_DRUM"}
        spec_setup={"MOVE_CALM_MIND","MOVE_GROWTH","MOVE_TAIL_GLOW"}
        def_setup={"MOVE_HARDEN","MOVE_DEFENSE_CURL","MOVE_BARRIER","MOVE_IRON_DEFENSE","MOVE_AMNESIA","MOVE_ACID_ARMOR","MOVE_COSMIC_POWER","MOVE_STOCKPILE"}
        speed_setup={"MOVE_AGILITY"}
        filler={"MOVE_GROWL","MOVE_LEER","MOVE_TAIL_WHIP","MOVE_SWEET_SCENT","MOVE_ODOR_SLEUTH","MOVE_FORESIGHT","MOVE_MUD_SPORT",
                "MOVE_WATER_SPORT","MOVE_SPLASH","MOVE_TORMENT","MOVE_TICKLE","MOVE_SCREECH","MOVE_SCARY_FACE","MOVE_FOCUS_ENERGY",
                "MOVE_CHARM","MOVE_FEATHER_DANCE","MOVE_SAFEGUARD","MOVE_MIST","MOVE_REFRESH"}
        item_type_map={"BLACK_BELT":"FIGHTING","BLACK_GLASSES":"DARK","CHARCOAL":"FIRE","DRAGON_FANG":"DRAGON","HARD_STONE":"ROCK",
                "MAGNET":"ELECTRIC","METAL_COAT":"STEEL","MIRACLE_SEED":"GRASS","MYSTIC_WATER":"WATER","NEVER_MELT_ICE":"ICE","POISON_BARB":"POISON",
                "SHARP_BEAK":"FLYING","SILK_SCARF":"NORMAL","SILVER_POWDER":"BUG","SOFT_SAND":"GROUND","SPELL_TAG":"GHOST","TWISTED_SPOON":"PSYCHIC",
                "SEA_INCENSE":"WATER"}
        priority={"MOVE_QUICK_ATTACK","MOVE_MACH_PUNCH","MOVE_EXTREME_SPEED"}
        candidates=[]
        for s in self.sets:
            if s.domain not in domains or (s.domain,s.name) in changed or s.species in no_species:
                continue
            present=set(s.moves)-{"MOVE_NONE"}
            if present & hard_gimmick or len(present)<3: continue
            stat=self.stats(s,self.species[s.species]);stab=self.species[s.species][2]
            hp,df,sd,speed=self.bulk[s.species]
            tier=2 if s.domain=="frontier" and s.key//4>=372 else 1 if s.domain=="frontier" and s.key//4>=162 else 0
            item_type=next((t for key,t in item_type_map.items() if s.item and s.item.endswith(key)),None)
            band=bool(s.item and s.item.endswith("CHOICE_BAND"))
            if present & phys_setup and ("MOVE_CURSE" not in present or "GHOST" not in stab):stat["PHYSICAL"]*=1.4
            if present & spec_setup:stat["SPECIAL"]*=1.4
            ordinary=self.lineage_moves(s.species,s.level)
            legal=ordinary|self.legal(s)
            original_special={x for x in present if x not in ordinary}
            if not original_special:legal|=self.facility_eggs(s)
            # Estimated repeatable damage; preserve utility even when the
            # raw score of a two-turn or variable move is hard to model.
            def strength(x,legacy=False):
                m=self.moves.get(x)
                if not m or m.category=="STATUS":return 0.0
                bp=102 if x in {"MOVE_RETURN","MOVE_FRUSTRATION"} else m.power
                if bp<=1:return 0.0
                cat=m.old_category if legacy else m.category
                if x in {"MOVE_DOUBLE_KICK","MOVE_TWINEEDLE","MOVE_BONEMERANG"}:bp*=2
                if x in {"MOVE_FURY_SWIPES","MOVE_FURY_ATTACK","MOVE_PIN_MISSILE","MOVE_BULLET_SEED","MOVE_ARM_THRUST","MOVE_ROCK_BLAST"}:bp*=3
                if x=="MOVE_TRIPLE_KICK":bp*=5.2
                if x in {"MOVE_HYPER_BEAM","MOVE_FLY","MOVE_DIG","MOVE_DIVE","MOVE_RAZOR_WIND","MOVE_SKULL_BASH"}:bp*=0.68
                if x in {"MOVE_EXPLOSION","MOVE_SELF_DESTRUCT"}:bp*=0.25
                if x in {"MOVE_DREAM_EATER","MOVE_FOCUS_PUNCH","MOVE_SNORE"}:bp*=0.50
                if x in {"MOVE_DOUBLE_EDGE","MOVE_TAKE_DOWN","MOVE_SUBMISSION"}:bp*=0.85
                if x=="MOVE_OVERHEAT":bp*=0.80
                hit=(m.accuracy or 100)/100
                if x=="MOVE_THUNDER" and "MOVE_RAIN_DANCE" in present:hit=1
                if "MOVE_RAIN_DANCE" in present:bp*=1.35 if m.type=="WATER" else 0.65 if m.type=="FIRE" else 1
                if "MOVE_SUNNY_DAY" in present:bp*=1.35 if m.type=="FIRE" else 0.65 if m.type=="WATER" else 1
                return bp*hit*stat[cat]*(1.5 if m.type in stab else 1)*(1.1 if m.type==item_type else 1)
            attacks=[x for x in s.moves if strength(x)>0]
            # Some sets use fixed damage, sleep-only, or puzzle strategies.
            # They can keep their defining attacks while diversifying support.
            any_damage=any(self.moves.get(x) and self.moves[x].category!="STATUS" for x in present)
            stall=bool(present & recovery and (len(attacks)<=1 or present & evade))
            support=[x for x in present if self.moves.get(x) and self.moves[x].category=="STATUS"]
            bycat={cat:sum(strength(x) for x in attacks if self.moves[x].category==cat) for cat in ("PHYSICAL","SPECIAL")}
            main=max(bycat,key=bycat.get);other="SPECIAL" if main=="PHYSICAL" else "PHYSICAL"
            dominant=bycat[main]>1.4*max(1,bycat[other])
            max_attack=max((strength(x) for x in attacks),default=0)
            max_legacy=max((strength(x,True) for x in attacks),default=0)
            vectors={}
            def vector(x,legacy=False):
                k=(x,legacy)
                if k not in vectors:
                    m=self.moves.get(x);p=strength(x,legacy);v=self.effect_vectors.get(m.type) if m else None
                    vectors[k]=tuple(p*y for y in v) if v else (0.0,)*len(self.matchups)
                return vectors[k]
            def quality(moves,legacy=False):
                vs=[vector(x,legacy) for x in moves]
                best=[];nextbest=[];third=[]
                for v in zip(*vs):
                    z=sorted(v,reverse=True);best.append(z[0]);nextbest.append(z[1]);third.append(z[2]+0.3*z[3])
                return (sum(best)+0.3*sum(nextbest)+0.12*sum(third))/len(best),best
            base,cover=quality(s.moves);legacy,_=quality(s.moves,True)
            limit=max(base,legacy*(1.25 if tier==0 else 1.34 if tier==1 else 1.42))
            other_peers=[x for name,x in peers[s.species] if name!=s.name]
            similarity=max((len(present & x) for x in other_peers),default=0)
            opp=[]
            # Propose a role-specific support alternative. Lower tiers get
            # no new high-powered setup, sleep, or evasion. On a genuine
            # stall set, use deterministic alternatives to luck instead of
            # piling on additional residual damage or recovery.
            tact={}
            def offer(names,score,why):
                for x in names:
                    if x in legal and x not in present:
                        tact[x]=max(tact.get(x,(0,"")), (score,why))
            if not band:
                if not present & infliction:
                    if speed<=110:offer(para,0.12,"reliable speed control")
                    if not stall and len(attacks)>=2 and (df<sd or tier>=1):offer(burn,0.11,"physical damage control")
                    if not stall and len(attacks)>=2 and tier>=1:offer({"MOVE_TOXIC"},0.09,"residual counterplay")
                if not present & screens:
                    offer({"MOVE_REFLECT" if df<=sd else "MOVE_LIGHT_SCREEN"},0.11,"screen covers weaker defense")
                    if len(attacks)>=2 and not stall:offer(screens,0.08,"alternate defensive screen")
                if present & recovery and not present & {"MOVE_REST","MOVE_REFRESH","MOVE_HEAL_BELL","MOVE_AROMATHERAPY"}:
                    offer({"MOVE_REFRESH","MOVE_HEAL_BELL","MOVE_AROMATHERAPY"},0.10,"status recovery complements healing")
                if len(support)>=2 and not present & {"MOVE_SAFEGUARD","MOVE_MIST"} and len(attacks)>=1:
                    offer({"MOVE_SAFEGUARD"},0.075,"protects existing team support plan")
                if not present & phaze and speed>=75 and (tier>=1 or speed>=95):
                    offer({"MOVE_TAUNT","MOVE_ENCORE"},0.10,"anti-setup role")
                if not present & phaze and speed<75:offer({"MOVE_HAZE"},0.095,"anti-setup role")
                if not present & (phys_setup|spec_setup|speed_setup) and not stall and len(attacks)>=2 and dominant:
                    if tier>=1:offer({"MOVE_HOWL","MOVE_MEDITATE","MOVE_SHARPEN","MOVE_BULK_UP"} if main=="PHYSICAL" else {"MOVE_GROWTH","MOVE_CALM_MIND"},0.13,"setup matches offensive investment")
                    if tier>=1 and 45<=speed<=100:offer({"MOVE_AGILITY"},0.10,"speed setup complements attacks")
                if not present & {"MOVE_PROTECT","MOVE_DETECT"} and not stall and (present & {"MOVE_TOXIC","MOVE_YAWN"} or s.item and s.item.endswith("LEFTOVERS")):
                    offer({"MOVE_PROTECT"},0.10,"preserve existing residual or item role")
                if not present & {"MOVE_SUBSTITUTE"} and not stall and ("MOVE_FOCUS_PUNCH" in present or s.item and s.item.endswith(("SALAC_BERRY","PETAYA_BERRY","LIECHI_BERRY","LEFTOVERS"))):
                    offer({"MOVE_SUBSTITUTE"},0.11,"substitute complements existing move or item")
                if "MOVE_REST" in present and "MOVE_SLEEP_TALK" not in present and not (s.item and s.item.endswith(("LUM_BERRY","CHESTO_BERRY"))):
                    offer({"MOVE_SLEEP_TALK"},0.14,"existing Rest support")
            for i,old in enumerate(s.moves):
                m=self.moves.get(old)
                if not m or old in protected:continue
                if old in {"MOVE_SWAGGER","MOVE_FLATTER"} and "MOVE_PSYCH_UP" in present:continue
                if old=="MOVE_DEFENSE_CURL" and "MOVE_ROLLOUT" in present:continue
                if old in {"MOVE_FORESIGHT","MOVE_ODOR_SLEUTH"} and not any(self.typechart.get((self.moves[x].type,"GHOST"),1)>0 for x in attacks):continue
                if old=="MOVE_FOCUS_ENERGY" and (s.item and s.item.endswith("SCOPE_LENS") or any(self.moves[x].effect=="HIGH_CRITICAL" for x in attacks)):continue
                if old in sleep and present & {"MOVE_DREAM_EATER","MOVE_NIGHTMARE"}:continue
                if old=="MOVE_REST" and ("MOVE_SLEEP_TALK" in present or s.item and s.item.endswith(("CHESTO_BERRY","LUM_BERRY"))):continue
                if old in {"MOVE_PROTECT","MOVE_DETECT"} and present & {"MOVE_TOXIC","MOVE_YAWN","MOVE_LEECH_SEED","MOVE_PERISH_SONG"}:continue
                if old in {"MOVE_THUNDER_WAVE","MOVE_GLARE","MOVE_STUN_SPORE"} and speed<60 and len(attacks)<=1:continue
                if old in {"MOVE_WILL_O_WISP","MOVE_TOXIC"} and len(attacks)<2:continue
                status_choices={}
                # Role-compatible alternatives that keep the effect's broad
                # purpose. Distinct utility rather than blind power inflation.
                def add(names,v,why):
                    for x in names:
                        if x in legal and x not in present and not band:
                            status_choices[x]=max(status_choices.get(x,(0,"")),(v,why))
                if m.category=="STATUS":
                    if old in evade|confusion|{"MOVE_ATTRACT"}|filler:
                        if not stall or old in evade or old in confusion|{"MOVE_ATTRACT"} and len(present&confusion)>1:
                            for x,v in tact.items():status_choices[x]=v
                        if old in confusion and not present & (confusion-{old}):
                            add({"MOVE_CONFUSE_RAY"},0.085,"reliable confusion alternative")
                        if old in {"MOVE_GROWL","MOVE_CHARM","MOVE_FEATHER_DANCE"}:
                            add({"MOVE_CHARM","MOVE_FEATHER_DANCE","MOVE_REFLECT"},0.085,"physical defense role alternative")
                        if old in {"MOVE_LEER","MOVE_TAIL_WHIP","MOVE_SCREECH"}:
                            if main=="PHYSICAL":add({"MOVE_SCREECH"},0.09,"physical offense support")
                            else:add({"MOVE_METAL_SOUND","MOVE_FAKE_TEARS"},0.11,"debuff matches special attacks")
                    if old in screens:
                        if old=="MOVE_REFLECT" and sd<df:add({"MOVE_LIGHT_SCREEN"},0.105,"covers the weaker defense")
                        if old=="MOVE_LIGHT_SCREEN" and df<sd:add({"MOVE_REFLECT"},0.105,"covers the weaker defense")
                        if len(attacks)>=2 and not stall and similarity>=2:
                            add(screens-{old},0.075,"alternate screen variant")
                    if old in {"MOVE_THUNDER_WAVE","MOVE_GLARE","MOVE_STUN_SPORE"} and speed>=95 and len(attacks)>=2 and not present & ((phys_setup|spec_setup|speed_setup)):
                        if not stall and tier>=1:
                            add({"MOVE_HOWL","MOVE_MEDITATE","MOVE_BULK_UP"} if main=="PHYSICAL" else {"MOVE_GROWTH","MOVE_CALM_MIND"},0.08,"offensive setup instead of redundant speed control")
                    if old in poison|burn and len(attacks)>=2 and not stall and similarity>=2:
                        add((poison|burn)-{old},0.07,"alternate status pressure")
                    if old in {"MOVE_SAFEGUARD","MOVE_MIST","MOVE_REFRESH"} and len(support)>=2 and not present & screens:
                        add(screens,0.075,"defensive team support alternative")
                    if old in {"MOVE_ROAR","MOVE_WHIRLWIND"}:
                        add({"MOVE_TAUNT"} if speed>=75 else {"MOVE_HAZE"},0.105,"alternative anti-setup support")
                    if old in recovery and old not in {"MOVE_WISH"}:
                        if old=="MOVE_REST":
                            add(recovery-{"MOVE_REST","MOVE_WISH"},0.11,"repeatable recovery rather than unassisted Rest")
                        elif old in {"MOVE_SYNTHESIS","MOVE_MORNING_SUN","MOVE_MOONLIGHT"} and "MOVE_RAIN_DANCE" in present and s.item and s.item.endswith(("LUM_BERRY","CHESTO_BERRY")):
                            add({"MOVE_REST"},0.10,"weather-resistant berry recovery")
                    if old in def_setup:
                        if "MOVE_ROLLOUT" not in present:
                            if old in {"MOVE_HARDEN","MOVE_DEFENSE_CURL"} and tier>=1:add({"MOVE_IRON_DEFENSE","MOVE_BARRIER"},0.10,"defensive role refinement")
                            elif old=="MOVE_AMNESIA" and sd>df:add({"MOVE_IRON_DEFENSE","MOVE_BARRIER","MOVE_REFLECT"},0.085,"covers weaker defense")
                            elif old in {"MOVE_IRON_DEFENSE","MOVE_BARRIER","MOVE_ACID_ARMOR"} and df>sd:add({"MOVE_AMNESIA","MOVE_LIGHT_SCREEN"},0.085,"covers weaker defense")
                    if old in phys_setup and old!="MOVE_BELLY_DRUM" and "MOVE_BATON_PASS" not in present and tier>=1:
                        if main=="PHYSICAL":
                            if old=="MOVE_CURSE":add({"MOVE_BULK_UP"},0.11,"physical setup without speed loss")
                            if old=="MOVE_SWORDS_DANCE":add({"MOVE_DRAGON_DANCE","MOVE_BULK_UP"},0.09,"speed or defensive setup tradeoff")
                            if old in {"MOVE_HOWL","MOVE_SHARPEN","MOVE_MEDITATE"}:add({"MOVE_BULK_UP","MOVE_DRAGON_DANCE"},0.10,"adds a complementary setup axis")
                        else:add({"MOVE_GROWTH","MOVE_CALM_MIND"},0.11,"setup matches special role")
                    if old in speed_setup and tier>=1 and main=="PHYSICAL" and len(attacks)>=2:
                        add({"MOVE_DRAGON_DANCE"},0.11,"speed and offensive setup tradeoff")
                    if old in sleep and not present&{"MOVE_DREAM_EATER","MOVE_NIGHTMARE"}:
                        add({x for x in sleep if self.moves.get(x) and self.moves[x].accuracy>m.accuracy and x!="MOVE_SPORE"},0.08,"more reliable sleep alternative")
                    if old in para and "MOVE_THUNDER_WAVE" not in present:
                        add({"MOVE_THUNDER_WAVE"},0.08,"more reliable paralysis alternative")
                    # A new reliable status role is also a reasonable
                    # alternative to another already-redundant disruption.
                    if old in evade and stall:
                        if not present&screens:add({"MOVE_REFLECT" if df<=sd else "MOVE_LIGHT_SCREEN"},0.09,"deterministic defense replaces evasion")
                    if old in {"MOVE_PROTECT","MOVE_DETECT"} and not stall and (present & {"MOVE_FOCUS_PUNCH"} or s.item and s.item.endswith(("SALAC_BERRY","PETAYA_BERRY","LIECHI_BERRY"))):
                        add({"MOVE_SUBSTITUTE"},0.09,"complements offensive item or move")
                else:
                    # Marginal offensive coverage can be traded for one
                    # complementary tactical slot; protect single-attack
                    # sets, original attack category strategy, and STAB.
                    if len(attacks)>=3 and len(support)<=1 and not stall and strength(old)<max_attack*0.85:
                        for x,v in tact.items():status_choices[x]=v
                for new,(score,reason) in status_choices.items():
                    if new in present or new not in legal or self.moves[new].category!="STATUS":continue
                    if new not in ordinary and original_special:continue
                    if new in sleep and old not in sleep:continue
                    if new in evade:continue
                    if (new in infliction and old not in infliction and present&infliction):continue
                    if old in recovery and new not in recovery:continue
                    if m.category!="STATUS" and m.type in stab and not any(x!=old and self.moves[x].type==m.type and strength(x)>=0.85*strength(old) for x in attacks):continue
                    trial=s.moves[:];trial[i]=new;q,cov=quality(trial)
                    if m.category!="STATUS":
                        if q<base*(0.94 if tier==2 else 0.97) or any(x>0 and y==0 for x,y in zip(cover,cov)):continue
                    candidates.append((score- max(0,(base-q)/max(base,1)),s.domain,s.key+i,s.species,old,new,s.name,reason))
                # Alternate attack role for a set that benefits from a
                # different, comparable attack. Do not strip the only
                # useful STAB or conditional combination attack.
                if not any_damage or base<=0:continue
                if m.category=="STATUS":
                    if old not in evade|confusion|{"MOVE_ATTRACT"}|filler|phaze or stall or len(support)<2 and not band:continue
                    if old in {"MOVE_ROAR","MOVE_WHIRLWIND","MOVE_HAZE","MOVE_TAUNT","MOVE_ENCORE"} and (len(attacks)>=2 or len(attacks)==0):continue
                elif not (m.ordinary or m.effect in {"ABSORB","RECOIL","MULTI_HIT","DOUBLE_HIT","QUICK_ATTACK","RETURN","FRUSTRATION","RECHARGE","HIT","HIGH_CRITICAL","ALWAYS_HIT"}):
                    if old not in {"MOVE_FACADE","MOVE_ROLL_OUT","MOVE_ROLLOUT","MOVE_FURY_SWIPES","MOVE_PIN_MISSILE","MOVE_ARM_THRUST","MOVE_VITAL_THROW","MOVE_DOUBLE_KICK","MOVE_ROCK_SMASH","MOVE_MUD_SLAP","MOVE_ICY_WIND","MOVE_ROCK_TOMB"}:
                        continue
                if old=="MOVE_FACADE" and {"ABILITY_GUTS"}&self.species[s.species][3]:continue
                if old=="MOVE_ROLLOUT" and "MOVE_DEFENSE_CURL" in present:continue
                if old in {"MOVE_ROCK_TOMB","MOVE_ICY_WIND","MOVE_MUD_SLAP"} and len(attacks)<=1:continue
                if old=="MOVE_THUNDER" and "MOVE_RAIN_DANCE" in present:continue
                others=[x for x in attacks if x!=old]
                for new in sorted(legal):
                    c=self.moves.get(new)
                    if not c or new in present or c.category=="STATUS" or (new in protected and new not in priority):continue
                    if not (c.ordinary or c.effect in {"ABSORB","RECOIL","MULTI_HIT","DOUBLE_HIT","RETURN","FRUSTRATION"} or new in priority):continue
                    if c.accuracy not in range(75,101) and c.accuracy!=0:continue
                    if band and c.category!="PHYSICAL":continue
                    if m.category=="STATUS":
                        if c.target!="MOVE_TARGET_SELECTED" or c.power> (65 if tier==0 else 85 if tier==1 else 95):continue
                    elif c.target!=m.target:continue
                    if m.category!="STATUS" and c.power>m.power+(22 if tier==0 else 35 if tier==1 else 40) and old not in {"MOVE_RETURN","MOVE_FRUSTRATION"}:continue
                    if strength(new)>max(max_attack,max_legacy)*(1.20 if tier==2 else 1.12) and not (m.category=="STATUS" and c.type in stab and not any(self.moves[x].type in stab for x in attacks)):continue
                    if m.category!="STATUS" and strength(new)<0.70*strength(old) and new not in priority:continue
                    if m.category!="STATUS" and c.type!=m.type and m.type in stab:
                        same=any(self.moves[x].type==m.type and strength(x)>=0.82*strength(old) for x in others)
                        alt=any(self.moves[x].type in stab and strength(x)>=1.1*strength(old) for x in others)
                        if not same and not (alt and m.category!=m.old_category and strength(old)<0.8*strength(old,True)):continue
                    if c.type!=m.type and any(self.moves[x].type==c.type for x in others) and new not in priority:continue
                    if m.category!="STATUS" and m.effect=="ALWAYS_HIT" and c.effect!="ALWAYS_HIT" and c.type==m.type:continue
                    if c.effect=="ABSORB" and m.effect!="ABSORB" and len(present&(recovery|{"MOVE_LEECH_SEED","MOVE_INGRAIN"}))>=2:continue
                    # Avoid replacing reliable same-type moves with weaker
                    # clones purely to create a changed row.
                    effect_trade=(c.effect!=m.effect and (
                        c.effect in {"PARALYZE_HIT","BURN_HIT","POISON_HIT","ALWAYS_HIT","HIGH_CRITICAL","ABSORB"} or
                        new in priority or (c.effect=="FLINCH_HIT" and speed>=80)))
                    reliability=m.category!="STATUS" and c.type==m.type and c.category==m.category and c.accuracy>=m.accuracy+8
                    if m.category!="STATUS" and c.type==m.type and c.category==m.category:
                        if m.effect=="ALWAYS_HIT" and c.effect!="ALWAYS_HIT":continue
                        if m.effect=="HIGH_CRITICAL" and c.effect!="HIGH_CRITICAL" and strength(new)<1.10*strength(old):continue
                        if not effect_trade and not reliability and strength(new)<1.08*strength(old):continue
                    trial=s.moves[:];trial[i]=new;q,cov=quality(trial)
                    if q>limit or any(x>0 and y==0 for x,y in zip(cover,cov)):continue
                    if q<base*0.92:continue
                    gain=(q-base)/base
                    improvement=sum(y>1.12*x and y>0 for x,y in zip(cover,cov))
                    loss=sum(x>1.12*y and x>0 for x,y in zip(cover,cov))
                    matchup_fit=0.045 if improvement>0 and improvement>=loss else 0
                    stat_fit=0.045 if dominant and c.category==main and (m.category!=main or m.category=="STATUS") else 0
                    stab_fit=0.055 if c.type in stab and not any(self.moves[x].type==c.type for x in others) else 0
                    item_fit=0.035 if c.type==item_type and not any(self.moves[x].type==item_type for x in others) else 0
                    distinct=max((len(set(trial)&x) for x in other_peers),default=0)
                    var_fit=0.075 if similarity>=2 and distinct<similarity and q>=base*0.93 and c.type!=m.type else 0
                    tactical=0.085 if effect_trade and (strength(new)>=0.82*strength(old) or new in priority) else 0
                    reliability_fit=0.07 if reliability else 0
                    # A comparable set can make a real alternative even
                    # without increasing the average score. Preserve
                    # offensive reach and require several actual matchups
                    # to improve in a balanced coverage trade.
                    if improvement>=4 and loss<=improvement+2 and q>=base*0.93 and c.type!=m.type:
                        matchup_fit=max(matchup_fit,0.075)
                    # Side effects are useful but never justify a materially
                    # worse attacking role in an already coherent set.
                    score=gain+matchup_fit+stat_fit+stab_fit+item_fit+var_fit+tactical+reliability_fit
                    if score<0.028:continue
                    if gain<0 and not (var_fit or tactical or reliability_fit or stat_fit or item_fit or matchup_fit):continue
                    reason=("distinct comparable coverage" if var_fit else "tier-appropriate role or STAB" if stat_fit or stab_fit or item_fit else
                            "reliability or secondary-effect tradeoff" if tactical or reliability_fit else "alternative matchup coverage")
                    candidates.append((score,s.domain,s.key+i,s.species,old,new,s.name,reason))
        # One highest-ranked defensible option per template. Stop separately
        # at the requested 85% floor, and leave all remaining coherent
        # templates unmodified instead of forcing the number.
        best={}
        for row in candidates:
            k=(row[1],row[6])
            if k not in best or (row[0],-row[2],row[5])>(best[k][0],-best[k][2],best[k][5]):
                best[k]=row
        # Individually reviewed comparable variants, after the preceding
        # 700-template pass and before selecting the highest-confidence
        # remaining archetype changes. All are one-slot changes only.
        reviewed_archetypes={
            ("frontier","FRONTIER_MON_SUNKERN"): ("MOVE_MEGA_DRAIN","MOVE_GIGA_DRAIN"),
            ("frontier","FRONTIER_MON_WOOPER"): ("MOVE_WATER_PULSE","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_LOTAD"): ("MOVE_SUNNY_DAY","MOVE_PROTECT"),
            ("frontier","FRONTIER_MON_TOGEPI"): ("MOVE_RETURN","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_HOPPIP"): ("MOVE_STUN_SPORE","MOVE_AERIAL_ACE"),
            ("frontier","FRONTIER_MON_WINGULL"): ("MOVE_FLY","MOVE_GUST"),
            ("frontier","FRONTIER_MON_NIDORAN_M"): ("MOVE_POISON_STING","MOVE_PECK"),
            ("frontier","FRONTIER_MON_NIDORAN_F"): ("MOVE_FLATTER","MOVE_CHARM"),
            ("frontier","FRONTIER_MON_HORSEA"): ("MOVE_WATER_GUN","MOVE_WATER_PULSE"),
            ("frontier","FRONTIER_MON_POLIWAG"): ("MOVE_WATER_GUN","MOVE_WATER_PULSE"),
            ("frontier","FRONTIER_MON_TREECKO"): ("MOVE_DOUBLE_TEAM","MOVE_MEGA_DRAIN"),
            ("frontier","FRONTIER_MON_MUDKIP"): ("MOVE_MUD_SLAP","MOVE_WATER_PULSE"),
            ("frontier","FRONTIER_MON_CHIKORITA"): ("MOVE_BULLET_SEED","MOVE_RAZOR_LEAF"),
            ("frontier","FRONTIER_MON_EXEGGCUTE"): ("MOVE_ANCIENT_POWER","MOVE_GIGA_DRAIN"),
            ("frontier","FRONTIER_MON_NIDORINA"): ("MOVE_FLATTER","MOVE_TOXIC"),
            ("frontier","FRONTIER_MON_WAILMER_1"): ("MOVE_ROAR","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_ILLUMISE_1"): ("MOVE_SILVER_WIND","MOVE_AERIAL_ACE"),
            ("frontier","FRONTIER_MON_SEALEO_1"): ("MOVE_ICE_BALL","MOVE_AURORA_BEAM"),
            ("frontier","FRONTIER_MON_WIGGLYTUFF_1"): ("MOVE_DISABLE","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_GLIGAR_1"): ("MOVE_METAL_CLAW","MOVE_ROCK_TOMB"),
            ("frontier","FRONTIER_MON_SNEASEL_1"): ("MOVE_ICY_WIND","MOVE_ICE_PUNCH"),
            ("frontier","FRONTIER_MON_BANETTE_1"): ("MOVE_SPITE","MOVE_FAINT_ATTACK"),
            ("frontier","FRONTIER_MON_BELLOSSOM_1"): ("MOVE_SAFEGUARD","MOVE_SLUDGE_BOMB"),
            ("frontier","FRONTIER_MON_KADABRA_2"): ("MOVE_REFLECT","MOVE_SHOCK_WAVE"),
            ("frontier","FRONTIER_MON_MINUN_2"): ("MOVE_ATTRACT","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_CHIMECHO_2"): ("MOVE_HEAL_BELL","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_LAIRON_2"): ("MOVE_ROAR","MOVE_ROCK_TOMB"),
            ("frontier","FRONTIER_MON_TANGELA_2"): ("MOVE_AMNESIA","MOVE_SLUDGE_BOMB"),
            ("frontier","FRONTIER_MON_HITMONTOP_2"): ("MOVE_DOUBLE_EDGE","MOVE_BRICK_BREAK"),
            ("frontier","FRONTIER_MON_SHARPEDO_2"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_MAGNETON_2"): ("MOVE_METAL_SOUND","MOVE_TRI_ATTACK"),
            ("frontier","FRONTIER_MON_BELLOSSOM_2"): ("MOVE_ATTRACT","MOVE_SLUDGE_BOMB"),
            ("frontier","FRONTIER_MON_RELICANTH_2"): ("MOVE_AMNESIA","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_POLIWRATH_2"): ("MOVE_HYPNOSIS","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_XATU_1"): ("MOVE_NIGHT_SHADE","MOVE_PSYCHIC"),
            ("frontier","FRONTIER_MON_VICTREEBEL_1"): ("MOVE_SWEET_SCENT","MOVE_SLUDGE_BOMB"),
            ("frontier","FRONTIER_MON_ELECTRODE_1"): ("MOVE_PROTECT","MOVE_TAUNT"),
            ("frontier","FRONTIER_MON_SCIZOR_1"): ("MOVE_METAL_CLAW","MOVE_STEEL_WING"),
            ("frontier","FRONTIER_MON_STARMIE_1"): ("MOVE_CONFUSE_RAY","MOVE_SURF"),
            ("frontier","FRONTIER_MON_MEGANIUM_1"): ("MOVE_LIGHT_SCREEN","MOVE_BODY_SLAM"),
            ("frontier","FRONTIER_MON_SWAMPERT_1"): ("MOVE_COUNTER","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_MEDICHAM_2"): ("MOVE_PSYCHIC","MOVE_ICE_PUNCH"),
            ("frontier","FRONTIER_MON_BRELOOM_2"): ("MOVE_GIGA_DRAIN","MOVE_MACH_PUNCH"),
            ("frontier","FRONTIER_MON_DEWGONG_2"): ("MOVE_DOUBLE_EDGE","MOVE_SURF"),
            ("frontier","FRONTIER_MON_EXPLOUD_2"): ("MOVE_COUNTER","MOVE_BODY_SLAM"),
            ("frontier","FRONTIER_MON_SHIFTRY_2"): ("MOVE_DOUBLE_TEAM","MOVE_FAINT_ATTACK"),
            ("frontier","FRONTIER_MON_HYPNO_2"): ("MOVE_NIGHTMARE","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_ALAKAZAM_2"): ("MOVE_THUNDER_WAVE","MOVE_SHOCK_WAVE"),
            ("frontier","FRONTIER_MON_SLOWKING_2"): ("MOVE_THUNDER_WAVE","MOVE_ICE_BEAM"),
            ("frontier","FRONTIER_MON_SWAMPERT_2"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_SHIFTRY_3"): ("MOVE_SYNTHESIS","MOVE_FAINT_ATTACK"),
            ("frontier","FRONTIER_MON_ALTARIA_3"): ("MOVE_SING","MOVE_DRAGON_CLAW"),
            ("frontier","FRONTIER_MON_CRADILY_3"): ("MOVE_SUBSTITUTE","MOVE_ANCIENT_POWER"),
            ("frontier","FRONTIER_MON_BLASTOISE_3"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_SWAMPERT_3"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_KINGDRA_3"): ("MOVE_HYDRO_PUMP","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_DUGTRIO_4"): ("MOVE_DOUBLE_EDGE","MOVE_AERIAL_ACE"),
            ("frontier","FRONTIER_MON_QUAGSIRE_4"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_ENTEI_1"): ("MOVE_DOUBLE_TEAM","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_REGISTEEL_1"): ("MOVE_AMNESIA","MOVE_EARTHQUAKE"),
            ("frontier","FRONTIER_MON_GARDEVOIR_7"): ("MOVE_WILL_O_WISP","MOVE_SHADOW_BALL"),
            ("frontier","FRONTIER_MON_STARMIE_6"): ("MOVE_CONFUSE_RAY","MOVE_PSYCHIC"),
            ("frontier","FRONTIER_MON_REGICE_6"): ("MOVE_SLEEP_TALK","MOVE_THUNDER_WAVE"),
            ("frontier","FRONTIER_MON_DRAGONITE_2"): ("MOVE_DOUBLE_EDGE","MOVE_DRAGON_CLAW"),
            ("frontier","FRONTIER_MON_DRAGONITE_9"): ("MOVE_SURF","MOVE_WATERFALL"),
            ("frontier","FRONTIER_MON_TYRANITAR_3"): ("MOVE_COUNTER","MOVE_CRUNCH"),
            ("frontier","FRONTIER_MON_TYRANITAR_6"): ("MOVE_EARTHQUAKE","MOVE_CRUNCH"),
            ("frontier","FRONTIER_MON_TYRANITAR_10"): ("MOVE_DOUBLE_EDGE","MOVE_CRUNCH"),
            ("frontier","FRONTIER_MON_ARTICUNO_6"): ("MOVE_AERIAL_ACE","MOVE_WATER_PULSE"),
            ("frontier","FRONTIER_MON_RAIKOU_6"): ("MOVE_SUBSTITUTE","MOVE_SWIFT"),
            ("frontier","FRONTIER_MON_EXEGGUTOR_2"): ("MOVE_SLEEP_POWDER","MOVE_THIEF"),
            ("slateport","SLATEPORT_TENT_MON_CACNEA_1"): ("MOVE_LEER","MOVE_GIGA_DRAIN"),
            ("slateport","SLATEPORT_TENT_MON_TRAPINCH_2"): ("MOVE_FAINT_ATTACK","MOVE_ROCK_TOMB"),
            ("fallarbor","FALLARBOR_TENT_MON_NUZLEAF"): ("MOVE_SWAGGER","MOVE_GIGA_DRAIN"),
        }
        by_key={(s.domain,s.name):s for s in self.sets}
        for (d,name),(old,new) in reviewed_archetypes.items():
            if (d,name) in changed:continue
            s=by_key[d,name]
            ordinary=self.lineage_moves(s.species,s.level)
            assert old in s.moves and new not in s.moves and (new in ordinary or (
                new in self.facility_eggs(s) and all(x=="MOVE_NONE" or x in ordinary for x in s.moves))),(s.name,old,new)
            best[d,name]=(1.0,d,s.key+s.moves.index(old),s.species,old,new,name,"hand-reviewed comparable archetype")
        self.alternate_eligible=collections.Counter("frontier" if d=="frontier" else "tents" for d,n in best)
        current_frontier=sum(d=="frontier" for d,n in changed)
        current_tents=sum(d in {"slateport","verdanturf","fallarbor"} for d,n in changed)
        limits={"frontier":max(0,750-current_frontier),"tents":max(0,136-current_tents)}
        for row in sorted(best.values(),key=lambda x:(-x[0],x[1],x[2],x[5])):
            score,d,key,sp,old,new,name,reason=row
            group="frontier" if d=="frontier" else "tents"
            if limits[group]<=0:continue
            limits[group]-=1
            change=(d,key,sp,old,new,name)
            self.alternate_changes.append(change)
            self.changes.append(change)
            self.alternate_reasons.append((d,name,reason,round(score,4)))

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
                if self.role_changes and self.role_changes[-1][0]==s.domain and self.role_changes[-1][-1]==s.name:
                    row=self.role_changes[-1]
                    self.changes.append(row)
                    notes.append(f"{row[3]}->{row[4]} (role completion)")
            self.reports.append((s.domain,s.name,s.species,affected,weak,"; ".join(notes)))
        self.final_facility_review()
        if self.final_changes:
            notes={(d,n):f"{old}->{new} (final variant/role review)" for d,k,sp,old,new,n in self.final_changes}
            self.reports=[(*row[:5],("; ".join(x for x in (row[5],notes.get(row[:2],"")) if x))) for row in self.reports]
        self.alternate_archetype_review()
        if self.alternate_changes:
            notes={(d,n):f"{old}->{new} (alternate archetype)" for d,k,sp,old,new,n in self.alternate_changes}
            self.reports=[(*row[:5],("; ".join(x for x in (row[5],notes.get(row[:2],"")) if x))) for row in self.reports]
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
            "whole_set_moves":sum(c[0]==d for c in self.whole_changes),
            "role_completion_moves":sum(c[0]==d for c in self.role_changes),
            "final_review_moves":sum(c[0]==d for c in self.final_changes),
            "alternate_archetype_moves":sum(c[0]==d for c in self.alternate_changes)} for d in DOMAIN_ORDER}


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
        a.report.write_text(json.dumps({"summary":summary,"sets":audit.reports,"changes":audit.changes,"whole_set_metrics":audit.whole_metrics,"role_completion":audit.role_reasons,"final_review":audit.final_reasons,"final_eligible":audit.final_eligible,"alternate_eligible":dict(audit.alternate_eligible),"alternate_review":audit.alternate_reasons},indent=2)+"\n")


if __name__=="__main__":
    main()
