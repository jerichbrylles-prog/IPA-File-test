"""Generate the equation source index. Runtime tests are separate from source coverage."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
sources = {}
for file in sorted((root / "ChessAssistantPro").glob("*.hpp")):
    for line, code in enumerate(file.read_text(encoding="utf8").splitlines(), 1):
        key = re.search(r"(?:/[/\*]).*?\bE(\d{3})\b", code)
        node = re.search(r"record\((\d{3}),(.+)\); // (.+)$",code)
        if not (node or key):
            continue
        i = int((node or key)[1])
        if i==15 and i in sources and "Project only" in code:
            continue
        if i in sources:
            raise ValueError(f"Duplicate E{i:03}")
        sources[i] = (file.name,line,node[3] if node else "",node[2] if node else code.split("//")[0].strip())

if set(sources)!=set(range(1,301)):
    raise ValueError(sorted(set(sources)^set(range(1,301))))
print("300 unique source IDs. Check engine_pipeline and study for numerical interventions.")
if len(sys.argv)==1:
    sys.exit(0)

names = {}
if len(sys.argv)>2:
    brief=Path(sys.argv[2]).read_text(encoding="utf8")
    for i,name,expression in re.findall(r"^- \*\*E(\d{3}) \((.*?)\):\*\* (.+)$",brief,re.M):
        if int(i)<=184:
            names[int(i)]=(name,expression)
    names[164]=("Opponent Tilt / Erraticism Estimator",names[164][1])

tail=["Low prior","Quiet retreat","Speculative offer","Missed salient alternative",
      "Repeated hash","Discontinuous plan","Rank tail","Entropy concentration",
      "Composite outlier","Safe filtering","Entropy response","HRI heuristic",
      "Observed rank histogram","Observed rescue minus break","Session outlier invariant","Conditional draw"]
notes={
    2:"The utility is split between bounded feature scoring and the later evidence race.",
    4:"The subsequent host argmax projection differs from the sampling distribution.",
    11:"Existing tactical exclusions and a narrower uniqueness test take precedence.",
    15:"The blend is conditional on preserving the chosen move.",
    16:"The interval is a retry criterion. Zero raw entropy uses the neutral value one. A final retry can still miss the interval.",
    19:"The fallback is constrained to the previously screened legal pool.",
    34:"Previous forecasts substitute for an unavailable counterfactual opponent evaluation.",
    48:"Criticality uses the lead over second and the current refutation signal.",
    88:"At most two evaluated replies are available. Residual mass uses the candidate estimate.",
    137:"The implementation uses an exchange-risk approximation for pinned defenders.",
    148:"Recent families are downweighted. The immediate repeat check is separate.",
    159:"The phase proxy uses piece count.",
    164:"Surprise is observed. An independent opponent value trajectory is unavailable.",
    181:"Uses a bounded exact OU step.",
    192:"The early entropy test is on the candidate distribution. The post-projection check is separate.",
    198:"The live count scores observed moves. Only the offline count table has separate observations.",
    199:"Measured by replay. Coverage alone is insufficient to establish a universal invariant.",
    200:"The draw precedes the strength and argmax checks.",
}
limits={201:3,202:24,209:18,221:8,241:60,242:60,243:1296,244:144,245:300,246:305,247:8}
limits.update(dict(enumerate([25,25,1,600,360000,1,1,600,600,1,5,1,.694,1,1,100,1,1,1,100],281)))
lines=["# Simulation equation ledger",
       "Source presence and causal verification are separate. LIVE means the selector or its observation path references this expression. It does not imply every branch executes on every position.",
       "E001 through E200 list requested expressions where supplied. These terms have integration tests, but lack independent per-term proofs of exact equivalence. They remain open for exact certification.",
       "E201 through E300 give the executable expressions. PASS requires both study.cpp (512 fixtures per ID) and engine_pipeline.cpp (single-term interventions on candidate bonuses). The model replay checks five domain-level interventions on actual output probabilities.",
       "The numerical limits describe the test domain. Clipping and sigmoid bound unit terms. Products and convex means preserve these bounds. Nonnegative delays produce exponential decay at most one. Smoothed denominators stay positive. Capped loss is at most 600 and truncated ranks span zero to five, so W1 is at most five. KS is at most one and JS at most ln(2). These are model diagnostics, not validated probabilities of human origin.",""]
for i in range(1,301):
    file,line,name,expr=sources[i]
    if i<=184:
        name,expr=names.get(i,("Selector expression",expr))
    elif i<=200:
        name=tail[i-185]
    lines.extend([f"### E{i:03} {name}",f"LIVE = YES · {file} L{line}",""])
    if expr:
        lines.extend([expr if expr.startswith("$") else "    "+expr,""])
    if i<=200:
        lines.append("Exact certificate OPEN. "+notes.get(i,"See the source for implementation details."))
    else:
        hi=limits.get(i,1)
        lo=-hi if i in (221,241,247,276,281,283,286) else 0
        lines.append(f"Test interval [{lo}, {hi}]. See the paired numerical and live intervention test results.")
    lines.append("")
Path(sys.argv[1]).write_text("\n".join(lines),encoding="utf8")
