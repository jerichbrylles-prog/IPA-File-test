"""Fit a symmetric win/draw/loss expectation from archived game results."""
from pathlib import Path
import sys
import numpy as np

def fit(source, dest):
    data = np.fromfile(source, dtype="<f4").reshape(-1, 43).astype(np.float64)
    x, y = data[:, :-1], data[:, -1]
    if len(x) < 10000 or not np.isin(y, [0, .5, 1]).all() or not np.isfinite(x).all():
        raise ValueError("Invalid human game observations")
    # Ridge-regularized logistic regression. No intercept, so flipping colors
    # negates the log odds. No validation moves or paired games in the fit.
    w = np.zeros(x.shape[1])
    penalty = 30.
    for _ in range(12):
        p = 1 / (1 + np.exp(-np.clip(x @ w, -30, 30)))
        h = x.T @ (x * (p*(1-p))[:, None]) + penalty * np.eye(len(w))
        step = np.linalg.solve(h, x.T @ (y-p) - penalty*w)
        w += step
        if np.max(np.abs(step)) < 1e-8:
            break
    if not np.isfinite(w).all() or w[0] <= 0:
        raise ValueError("Invalid position coefficients")
    print(len(x), "archive positions", np.round(w, 4))
    with Path(dest).open("w", encoding="ascii") as out:
        out.write("// Human game outcomes, generated with tools/bullet_positions.py\n")
        out.write("inline constexpr Vector weights={\n")
        for i in range(0, len(w), 6):
            out.write("  " + "".join(f"{z:.9e}f," for z in w[i:i+6]) + "\n")
        out.write("};\n")

if __name__ == "__main__":
    fit(*sys.argv[1:])
