"""Fit a small conditional response layer from human choice sets only."""
from pathlib import Path
import sys
import numpy as np
import torch
from torch import nn


def fit(path, output):
    torch.set_num_threads(3)
    torch.manual_seed(230702)
    rng = np.random.default_rng(230702)
    raw = np.memmap(path, mode="r", dtype=np.uint8)
    cols, hidden = 88, 32
    dtype = np.dtype([("prior", "<f4"), ("x", "i1", cols)])
    groups = [[] for _ in range(65)]
    off = 0
    while off < len(raw):
        count, target = int(raw[off]), int(raw[off+1])
        if not 2 <= count <= 64 or target >= count:
            raise ValueError("Bad human move record")
        groups[count].append((off + 2, target))
        off += count * dtype.itemsize + 2
    if off != len(raw):
        raise ValueError("Truncated feature file")
    net = nn.Sequential(nn.Linear(cols, hidden), nn.ReLU(), nn.Linear(hidden, 1, bias=False))
    nn.init.zeros_(net[-1].weight)
    opt = torch.optim.AdamW(net.parameters(), lr=.004)
    # Batch positions by number of legal moves. Each human decision
    # is normalized over its own legal alternatives, with no padded moves.
    chunks = []
    for n, group in enumerate(groups):
        if not group:
            continue
        starts, targets = np.array(group, dtype=np.int64).T
        for j in range(0, len(group), 384):
            pos = starts[j:j+384]
            buff = raw[pos[:, None] + np.arange(n*dtype.itemsize)]
            mat = buff.view(dtype)
            chunks.append((torch.from_numpy(mat["x"].copy()),
                           torch.from_numpy(mat["prior"].copy()),
                           torch.from_numpy(targets[j:j+384].copy())))
    del raw, groups
    for epoch, rate in enumerate([.004, .003, .002, .001, .0004], 1):
        opt.param_groups[0]["lr"] = rate
        loss_sum = total = hits = 0
        for idx in rng.permutation(len(chunks)):
            x, prior, targets = chunks[idx]
            logits = prior + net(x.float()/120.).squeeze(-1)
            loss = nn.functional.cross_entropy(logits, targets)
            opt.zero_grad(set_to_none=True)
            loss.backward()
            opt.step()
            hits += int((logits.argmax(1) == targets).sum())
            total += len(targets)
            loss_sum += loss.item()*len(targets)
        print(epoch, total, loss_sum/total, hits/total, flush=True)
    if not all(torch.isfinite(w).all() for w in net.parameters()):
        raise ValueError("Invalid fit")
    with Path(output).open("w", encoding="ascii") as f:
        f.write("// Human response model, generated with tools/bullet_choices.py\n")
        for name, param in zip(("responseWeight", "responseBias", "responseHead"), net.parameters()):
            f.write(f"inline constexpr float {name}[]={{\n")
            for idx, v in enumerate(param.detach().flatten()):
                f.write(f"{float(v):.9e}f,")
                if idx % 8 == 7:
                    f.write("\n")
            f.write("};\n")


if __name__ == "__main__":
    fit(*sys.argv[1:])
