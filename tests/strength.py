"""Release gate. CI checks the frozen private-model replay, without the IPA."""
import csv
from hashlib import sha256
from pathlib import Path
from statistics import mean
import sys

ROOT = Path(__file__).resolve().parents[1]
HERE = ROOT / "tests"


def fingerprint():
    h = sha256()
    for name in ("CAPChessBoard.hpp", "CAPPosition.hpp", "CAPHumanMind.hpp", "CAPOpeningBook.hpp",
                 "CAPDecision.hpp", "CAPSimulation.hpp", "CAPMaiaEngine.hpp"):
        h.update((ROOT / "ChessAssistantPro" / name).read_bytes().replace(b"\r\n", b"\n"))
    for name in ("ablation.cpp", "ablation.py", "maia_mil.py", "strength.py"):
        h.update((HERE/name).read_bytes().replace(b"\r\n", b"\n"))
    return h.hexdigest()


def require(ok, label):
    if not ok:
        raise ValueError(label)


def verify(path):
    rows = list(csv.DictReader(open(path, encoding="utf8")))
    checks = {"Fried Liver": "c6a5", "Stafford": "d2d3", "Englund": "c1f4",
              "Wayward Queen": "b8c6", "Hanging queen": "c4d5", "Fork": "e5f7",
              "Pin": "e1e7", "Forced mate": "d8h4", "Mate two": "d5g8"}
    names = {r["position"] for r in rows}
    require(len(names) >= 61 and set(checks) <= names, "incomplete suite")
    for k in range(11,16):
        changes=sum(float(r[f"d{k}"])>1e-8 for r in rows)
        print("Domain",k,"changed probability-weighted move index on",changes,"rows")
        require(changes>0,"inactive simulation domain")
    for r in rows:
        for metric,limit in (("W1",5),("KS",1),("HRI",100),("SRS",100)):
            require(0<=float(r[metric])<=limit,metric)
    summary = []
    ratings=(800,1200,1400,1600,1800,2000,2200,2400,2600,2800,3200)
    require(len(rows)==len(names)*len(ratings),"rating coverage")
    for elo in ratings:
        group = [r for r in rows if int(r["elo"]) == elo]
        require(len(group) == len(names) == len({r["position"] for r in group}), "missing or duplicate row")
        values = [mean(float(r[k]) for r in group) for k in
                  ("rawEV","oldEV","newEV","tiltEV","fatigueEV","flowEV")]
        raw,old,new,tilt,fatigue,flow = values
        v30 = mean(float(r["v30EV"]) for r in group)
        previous = mean(float(r["v21EV"]) for r in group)
        stress = [mean(float(r[k]) for r in group) for k in
                  ("anxietyEV","distractionEV","revengeEV","combinedEV","boredomEV","maxStressEV")]
        changes = sum(r["tilt"] != r["fatigue"] for r in group)
        quiet = [r for r in group if r["position"].startswith("Quiet")]
        print(elo, "raw/v20/v21/v30/current/tilt/fatigue/flow/anxiety/distraction/revenge/all/boredom/max", *[round(x,6) for x in [raw,old,previous,v30,new,tilt,fatigue,flow,*stress]], "style differences",changes)
        measured=[r for r in group if r["forced"]=="0"]
        require(measured,"empty distribution sample")
        print(elo,"non-forced",len(measured),"top1/3/5",*[sum(int(r["rank"])<=k for r in measured) for k in (1,3,5)],
              "mean KL/JS",*[round(mean(float(r[k]) for r in measured),6) for k in ("KL","JS")])
        require(all(-1e-8<=float(r["JS"])<=.693147181 for r in group), "JS bounds")
        require(all(0 <= a <= 1 for a in [*values,previous,v30,*stress]), "EV bounds")
        # Preserve previous floors and apply the specified 0.002 tolerance to v3 only.
        require(new >= max(previous,old,v30-.002) and (elo>2600 or previous >= raw) and new > raw, f"EV regression at {elo}")
        require(len(quiet)>=15 and all("offer" not in r["verdict"] and "BRILL" not in r["tags"]
                                      for r in quiet), "quiet sacrifice")
        require(all(float(r["pickP"])<.99 or float(r["pickP"])<=float(r["rawP"])+.0001
                    for r in quiet), "artificial quiet confidence spike")
        if elo>=1800:
            require(changes and min(tilt,fatigue,flow,*stress)>=new-.005, "stress regression")
        tactical = []
        for r in group:
            name = r["position"]
            require(int(r["flag"])==0 and int(r["stressFlags"])==0, f"review {elo} {name}")
            if elo>=1400 and name not in ("Forced mate","Mate two","Stalemate trap"):
                require(max(int(r["stressRisk"]),int(r["risk"]))<150, f"risk {elo} {name}")
            require(r["safe"]=="1" and r["emergency"]=="0", f"unverified choice {elo} {name}")
            if r["family"]=="0" and r["forced"]=="0":
                require(-.00001<=float(r["KL"])<=float(r["limit"])+.000001, "KL bound")
            if elo>=1800:
                picks = [r[k] for k in ("pick","tilt","fatigue","flow","maxStressMove")]
                if name=="Stalemate trap":
                    require(all(m=="b2b1" for m in picks) and "SAVE" in r["tags"], "missed stalemate trap")
                elif name in ("Forced mate","Mate two"):
                    require(all(m==checks[name] for m in picks), "missed mate")
                else:
                    require(int(r["stressRisk"])<150 and int(r["risk"])<150, f"unsafe {elo} {name}")
                if name in checks:
                    tactical.append(r["pick"]==checks[name])
                if name=="Anti-stalemate":
                    tactical.append(float(r["newEV"])==1.)
                if name=="Conversion":
                    tactical.append(float(r["newEV"])>=.8)
        rate=mean(tactical) if tactical else 1.
        if elo>=2200:
            require(rate>=.95, "tactical regression")
        summary.append((elo,*values,changes,rate,previous,min(stress),v30))
    return summary


if __name__=="__main__":
    path = Path(sys.argv[1]) if len(sys.argv)>1 else HERE/"strength.csv"
    data = verify(path)
    header = "// Offline model replay. Regenerate with strength.py PATH_TO_CSV --freeze\n"
    header += "// "+fingerprint()+"\n"
    for row in data:
        header += "    {"+",".join(str(x) for x in row)+"},\n"
    target = HERE/"strength.inc"
    if sys.argv[-1]=="--freeze":
        (HERE/"strength.csv").write_bytes(path.read_bytes().replace(b"\r\n",b"\n"))
        target.write_text(header,encoding="ascii")
    else:
        require(target.read_text(encoding="ascii")==header, "stale MIL evidence, regenerate before release")
