# BulletDB practice build

Install bullet_db.bin in the app resource directory or Library/Application
Support/ChessAssistantPro under the device root or /var/jb. The code-only
Debian package does not stage this resource. L5 is compiled into the selector.
No separate BulletDB neural model is required.

## Rebuild

Use Python 3.11, python-chess, NumPy, psutil and an x64 Visual Studio developer
shell. Run the following from the project root. Copy the generated
BulletProfiles.inc to ChessAssistantPro before compiling the selector.

    python tools/build_bullet_db.py ../Bullet2500/Bullet20.zip ../BulletBuild
    cl /nologo /std:c++20 /EHsc /O2 /W4 /WX /LD /TP ChessAssistantPro/bulletdb.mm tests/bullet_audit.cpp /Fo../BulletBuild/ /Fe:../BulletBuild/audit.dll
    python tests/bullet_audit.py ../BulletBuild

## Selection

All legal moves get a cohort blend of empirical piece/destination
and piece/capture/check frequencies in three phases. Twenty separate rows per
phase come from the named players in moves.dat, including legal records with
missing Elo. Openings cover the first 16 plies, endgames at most 12 pieces.
L1 exact, L2 patch, L3 skeleton and L4 endgame heat add weighted evidence.
Reported level is the largest weighted contribution among those four tables.
L5 means only player frequencies support the choice. Lower levels are no
longer skipped on local matches. A frequency prior can generalize to moves
absent from the historical position. This does not reconstruct individual
identities or guarantee a human played a given move.

All candidates undergo mate checks, an immediate capture and recapture screen,
and draw checks. Endgame bonuses favor advancing passed pawns, coordinating
kings and restricting a lone king. These hand-written rules supplement the
database and do not solve all tactics or endings. The live route tracks up to 128 observed positions and penalizes repeats
when material is level or better. An unrecognized transition resets history.
The route selects one stable player profile per observed sequence, mixing
it equally with the cohort and weighting transitions between successive own
piece types. Standalone calls without history use cohort weights.
Mate in two is tested against every reply. Mate in three searches checking
lines under a shared budget, without claiming exhaustive detection.
Checking knight and pawn forks are checked for a surviving capture of a
major piece. No draw history can be inferred from a single FEN. The 500-case smoke test uses training positions.

## Native route for the verified host

Build the normal standalone tweak or use make main-image. Never load both builds.
The main-image build links the selector and the router into Chess.dylib. It loads
the original, byte-identical library via @loader_path/ChessHost.dylib. Keep that
file next to the new entry library. The existing substrate framework, original
app assets and external database are still required. A device build must
sign all nested code consistently.

Use the Objective-C prediction bridge exclusively. Never attempt a native
function patch at launch. A failed attempt can leave a signed host page
non-executable even if execution later falls back to the bridge.

BulletDB enables the host prediction transport and supplies the selected
move through the model output interface. The host owns drawing, clearing
and refresh timing. The generation check applies before returning a prediction.
It cannot cancel already queued native drawing. Verify launch, toggles, the
next board change and visible arrows on a signed device.
