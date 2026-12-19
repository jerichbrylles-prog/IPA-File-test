# BulletDB practice build

Install the tweak and place both external resources in the app resource directory
or in Library/Application Support/ChessAssistantPro under the device root or
/var/jb. Keep the mlpackage directory intact. The code-only Debian package
intentionally does not stage these files. A compiled bullet_l5.mlmodelc alongside
the database takes precedence over the mlpackage.

## Rebuild

From an x64 Visual Studio developer shell, with Python 3.11, python-chess,
NumPy, PyTorch, psutil and coremltools 9 installed, use a dedicated output folder
outside git with several GB free for temporary sort partitions.

    python tools/build_bullet_db.py ../Bullet2500/Bullet20.zip ../BulletBuild
    cl /nologo /std:c++20 /EHsc /O2 /W4 /WX /LD /TP ChessAssistantPro/bulletdb.mm tests/bullet_audit.cpp /Fo../BulletBuild/ /Fe:../BulletBuild/audit.dll
    python tests/bullet_audit.py ../BulletBuild
    python tests/bullet_export.py ../BulletBuild
    cl /nologo /std:c++20 /EHsc /O2 /W4 /WX tests/bullet_memory.cpp /Fo../BulletBuild/ /Fe:../BulletBuild/memory.exe psapi.lib

Run memory.exe from the build directory. The Python audit generates cases.txt.
The Windows export uses the coremltools ML Program graph and writes the external
weight records and manifest in Python. Validate with Apple's runtime before release.

## Scope

The ZIP has no explicit rated flag. Ingestion uses standard-start games with
valid per-side Elo and recorded post-move clocks. Handicap/setup and invalid
records are counted separately in stats.json. Each selected player has inverse
ply-volume weight. Other participants have unit weight. L1 through L3 use
minimum aggregate support per key and retain the highest weighted keys within
the size budget. Bit masks record joint Elo and clock contexts.
L4 uses destination squares, king distances and nearest friendly passed pawn
file delta. The material bucket counts pieces without centipawn values.

The audit uses in-corpus positions, so it measures retrieval and legality only.
The safety veto screens exposed destinations and immediate mate replies.
L5 uses the highest model logit if every legal option fails the veto.
Core ML and Objective-C provider creation can allocate. The C++ lookup uses
fixed storage. Windows memory checks measure a separate native process.
The 500-position audit uses PyTorch for L5.

## Integration boundary

The host Maia switch handler selects the existing prediction transport and
invalidates its cached FEN. BulletDB bypasses the original model prediction at
the verified host call site. The UI hides the native switch state while this
transport is being used for BulletDB. There is no database WDL estimator, so
the returned value logits are neutral. Last move is inferred where consecutive
captured FENs permit it. The verified hook supplies no live chess clock, so
runtime uses unknown-clock mode. Explicit callers can pass a clock, UCI and
capture metadata to Table::fromFEN.

Generation checks cover the tweak's prediction return and ponder callbacks.
The tweak does not own the native Stockfish callbacks or the arrow renderer.
Verify native cancellation, immediate redraw, rapid toggle changes, prediction
errors, memory warnings and hardware execution on iOS before deployment.
