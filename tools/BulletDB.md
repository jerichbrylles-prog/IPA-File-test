# BulletDB practice build

Install bullet_db.bin in the app resource directory or Library/Application
Support/ChessAssistantPro under the device root or /var/jb. The code-only
Debian package does not stage this resource. L5 is compiled into the selector.
No separate BulletDB neural model is required.

## Expanded archive

The 23-player build adds Hikaru, bubeliang and Philippians46. The default
ranking considers the public top 50 with at least 10,000 games. It uses
rating plus five points per percentage point above a 50% game score after
adding 100 virtual draws. This custom ranking does not adjust for opponents.

To reproduce from a fresh leaderboard snapshot, use an empty output directory.
Keep each snapshot separate. Use the original 20-player ZIP and study files
for the other inputs. Install requests and python-chess. Run from the project
root in the Visual Studio x64 developer shell.

    python tools/bullet_archive.py ../Bullet23
    python tools/bullet_cohort.py ../Bullet23 --base ../Bullet2500/Bullet20.zip
    python tools/bullet_cohort.py ../Bullet23
    python tools/bullet_archive.py ../Bullet23 --sample-from ../BulletLearn

Bullet3.zip includes every returned standard Bullet game, including both sides
of matches between selected players. The compiler removes repeated game links
and skips invalid, nonstandard and known engine records. Study adds 640 unique
games per player to the previous 1,936. Keep raw data outside the repository.
Compile tests/bullet_learning.cpp with the previous base weights and run with
the new directory and an output .inc path to export validated weights. Use the
generated BulletProfiles.inc, BulletWeights.inc, bullet_db.bin, study.txt
and validation.txt together. The last two use a bullet_ prefix inside the IPA.

## Original archive rebuild

Use Python 3.11, python-chess, NumPy, psutil and an x64 Visual Studio developer
shell. Run the following from the project root. Copy the generated
BulletProfiles.inc to ChessAssistantPro before compiling the selector.

    python tools/build_bullet_db.py ../Bullet2500/Bullet20.zip ../BulletBuild
    cl /nologo /std:c++20 /EHsc /O2 /W4 /WX /LD /TP ChessAssistantPro/bulletdb.mm tests/bullet_audit.cpp /Fo../BulletBuild/ /Fe:../BulletBuild/audit.dll
    python tests/bullet_audit.py ../BulletBuild

## Selection

All legal moves get a cohort blend of empirical piece/destination
and piece/capture/check frequencies in three phases. Twenty-three separate rows per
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
it with the cohort and weighting transitions between successive own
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

## Human-only practice learning

The app ships a two-head neural network with an eight-unit residual layer. Its inputs describe a legal move,
piece, phase, destination, attacks and last move. Its heads learn a softmax
over legal moves and the recorded mover's eventual game score. The second
head is observational and does not predict the causal value of an unplayed move.
No live suggestions, self-play or external engine evaluations become labels.

To import new games, first verify that both sides were unaided humans.
Install python-chess, then run on the desktop

    python tools/bullet_human.py human.pgn human.txt --human-only

Transfer human.txt to Files. Open the blue Debug Log and tap Import. The app
accepts up to 2 MB per file and 10,000 imported records. Scroll to the bottom of Debug Log to follow progress. The converter accepts standard-start bullet PGNs with time control
and results and rejects known engine markers. Metadata cannot prove provenance.

While Bullet DB is active, the app journals observed boards in local app storage.
The move log labels one- and two-ply reconstructions. Missing positions start
a new segment. The optional Me setting recognizes visible English UIKit labels
in a supported username/rating format. It needs the local username to disambiguate
two players. No screen images, account credentials or API requests are used.
Ambiguous layouts, hidden results and skipped terminal boards can leave gaps.
Only confirmed board states produce board results. UI messages are separate.

Study runs on a serial utility queue. Position signatures from material and mate
risks get up to 64 batches of priority. Recorded actions are weighted by the
discounted difference between actual game score and predicted score under the
policy. The strength of this adjustment is bounded. Each trial must improve
validation loss, respect per-skill thresholds, maintain mate-in-one count and
avoid a losing paired policy test. Test games swap colors after an archived
opening and stop after 128 plies. Unresolved games are logged separately.
These tests do not measure Elo. Repeated validation can overfit.

The app checkpoints training, partial validation, review context and policy
tests locally. An upgrade from the legacy model preserves its accepted weights
and restarts incomplete trials. Thermal pressure and Low Power Mode pause
study. A short iOS background grant can finish up to 32 study steps. Once
suspended or terminated the app uses no CPU. Removing the app can erase its
local data. The app never trains on advice, inferred winners or generated moves.

For the original build, convert Bullet20.zip with --sample 8000 --human-only.
Compile tools/bullet_fit.cpp as C++20 and run it in a separate output folder
with human.txt as argument. Place BulletWeights.inc alongside BulletLearn.hpp,
and bundle study.txt and validation.txt as bullet_study.txt and
bullet_validation.txt. The first 6000 records fit the base model. Do not
commit private games. The standalone .deb does not include the study files.

## 23-player build measurements

The leaderboard and profile numbers came from separate public API responses.
Win/draw/loss fields differ, so the archive column counts downloaded records.

| Player | Rating | Leaderboard W/D/L | Profile W/D/L | Months | Standard Bullet |
|---|---:|---|---|---:|---:|
| Hikaru | 3409 | 17715/1209/2623 | 17641/1208/2612 | 156 | 21343 |
| bubeliang | 3503 | 15543/1634/8229 | 14238/1470/7648 | 107 | 24905 |
| Philippians46 | 3405 | 17918/1282/7234 | 17162/1164/6767 | 33 | 26374 |

There were 72,405 unique game URLs, of which 72,082 were new. Combined
ingest accepted 324,189 games with 26,528,928 plies. It excluded 1,046
setups, 338 invalid records and three with engine markers. The 32,851,624
byte table has SHA-256
`da0232da20ab66c69d4dbfdbf0d024ad9d26e4548ea887523a29fdae0e2a6ea2`.

Desktop replay with the audit DLL at 2600 on the same 100 recorded games
as da209d7 matched 4,048 vs 4,035 of 10,216 moves. All replies were legal.
Recorded selector allocations fell from 827 to zero. This replay uses a fixed
seed, no identity and no session learning. It is not a head-to-head rating test.
Both versions solved 28/28 immediate mates and 119/119 two-move fixtures
with tactical screening. Isolated policy mate accuracy remained 7/18.

The offline fit accepted 8 of 61 batches on 3,856 human records. The 64-game
validation loss sum fell from 10,782.4 to 10,742.9. Paired trials scored
3 wins, 14 draws and 3 losses. These gates cannot guarantee stronger play.
The released fresh-install model includes the accepted updates.

## BulletDB 23 Plus

The policy now learns a 40-coefficient residual from the human archive. The
same legal candidate features feed training, validation, paired policy games
and selection. They cover mating replies, checks, double attacks, exposure,
development, activity and pawn races. The existing network takes smaller
steps. Recent risk contexts increase the emphasis on human examples in
the affected phase. Neither predicted moves nor self-test results supply
training labels. The tactical screen now checks legal recaptures and adds a
bounded check-response screen. Incomplete lines cannot prove a forced mate.

Fresh installs start with the 608 floats from the final accepted model.
Its little-endian SHA-256 is
`a9f46739d3ecd122dee766a56bc28ec18c5436ad5fe89118369e9fbcf9d88dc7`.
Legacy checkpoints preserve the user's learned network and receive the new
pattern coefficients. Old partial validation runs restart. The app saves
remaining post-game review steps and no longer clears them on a new board.
Review still depends on observing the game and on available iOS execution time.

### Offline 1+0 comparison

Each row used 50 seed pairs (230062 through 230111) with colors reversed
against the fixed 20-player build at `da209d7`. Both sides began at the
standard position. The nominal setting was 2600. Each side had 60 seconds
of decision time and no increment. No game reached the clock limit.

| BulletDB 23 configuration | Wins | Draws | Losses | Points |
| --- | ---: | ---: | ---: | ---: |
| Previous learning run at `16cef55` | 35 | 19 | 46 | 44.5 |
| New code with initial weights held fixed | 51 | 23 | 26 | 62.5 |
| New code with one study trial after each game | 58 | 12 | 30 | 64.0 |
| New code with final weights held fixed | 58 | 17 | 25 | 66.5 |

The desktop learner reviewed both sides and attempted one 64-record batch
after each game. It accepted 21 trials over 523,418 archive plies, counting
repeat study. The fixed 64-game validation loss fell from 10,742.86 to
10,472.34. Unaided policy mate choices improved from 7/18 to 17/18. The
selector with its rules enabled solved all 28 immediate and 119 two-move
mate fixtures. Across a separate 100-game human replay it matched 4,130 of
10,216 recorded moves with no illegal choices.

The same-seed final versus initial difference was +4 points per 100
(approximate 95% paired bootstrap interval −7.5 to +15.5). Directly pitting
the two weight sets against one another on seeds 596203 through 596252,
with identical profiles and reversed colors, yielded 49 wins, 17 draws
and 34 losses for the final model (57.5 points, interval 48 to 67). The
results support a stronger overall release. They do not establish a
guaranteed improvement from training or a particular Elo. Desktop training
was accelerated between games. Phone scheduling and latency can differ.

## BulletDB 23 Pro

In the 23 Plus reference match, opponents promoted in 15 of the 25 losses.
The new position model uses 42 board features including pawn races, support
and blockades, mobility, king safety and material. A separate 88-input,
32-hidden-unit network adjusts the archived move prior. It learned from
477,136 sampled human decisions and their legal alternatives. The result
model learned from 319,729 sampled positions and game outcomes. Neither
model used Stockfish or Maia as a teacher.

The selector combines this evidence with legal counterplay. It looks at
responses to a candidate, extends exchanges and check evasions, and uses
the last fully scored pass if interrupted. The added work is limited to
4,400 nodes or 6,800 with at most 12 pieces, with periodic clock checks
against a 20 ms budget (3 ms on the UI thread). These are additional
budgets, not hard limits on total time. The selector can find a move that
never occurred in that position in the table.

The on-device learner adds eight bounded corrections for forks, escapes
and mating moves. A live move can prioritize similar examples. The actual
labels come from the human study archive. Smaller steps for overlapping
signals keep routine tactics from displacing the archive policy in one
batch. Acceptance still requires lower validation loss, skill checks,
preserved mate coverage and a paired policy check. Older accepted weights
load with zero corrections. Incomplete older trials restart.

### Reproducing the archive checks

Use local copies of the player-folder ZIPs. Run from the repository root
with Python, python-chess, NumPy, PyTorch CPU and a C++20 compiler.
Keep generated data outside the repository. The two split files exclude
the original study and validation move sequences. Broader table coverage
can overlap the sampled games.

```sh
python3 tools/bullet_samples.py ../sample ../study.txt ../validation.txt ../Bullet3.zip ../Bullet20.zip
c++ -std=c++20 -O2 tools/bullet_positions.cpp -o ../sample/positions
c++ -std=c++20 -O2 tools/bullet_choices.cpp -o ../sample/choices
../sample/positions ../sample/train.txt ../sample/features.bin
../sample/choices ../sample/train.txt ../sample/choices.bin
python3 tools/bullet_positions.py ../sample/features.bin ../sample/BulletOutcomes.inc
python3 tools/bullet_choices.py ../sample/choices.bin ../sample/BulletResponses.inc
c++ -std=c++20 -O2 tests/bullet_recognition.cpp -o ../sample/check
../sample/check ../bullet_db.bin ../validation.txt ../sample/test.txt - ../sample/labels.txt
python3 tests/bullet_labels.py ../sample/test.txt ../sample/labels.txt
```

The audit compiles the checked-in coefficients. Pass a saved Net in place
of the dash to check an accepted model. The original split used 1,020
training games and 80 test games per player. On 150,900 test plies the
four annotations agreed with python-chess. A direct fork attacks at
least two opposing non-pawns with the moved piece. A defensive move
answers a check or moves an attacked piece to an unattacked square.
An ending has at most 12 pieces before the move. Detection measures
classification of recorded moves. Choosing a move is a separate test.

| Test | 23 Plus policy | Pro initial policy |
|---|---:|---:|
| Mate in one, any mating move | 96/100 | 97/100 |
| Human fork move | 258/500 | 255/500 |
| Human defense | 2,374/5,000 | 2,553/5,000 |
| Human ending | 1,874/5,000 | 2,024/5,000 |

With the tactical rules enabled the selector found 100/100 mates.
The fixed Pro match against BulletDB 20 used the same 50 profile pairs
and reversed colors as the 23 Plus comparison, with 60 seconds per side
and no increment. It finished 97 wins, 1 draw and 2 losses, compared
with 58 wins, 17 draws and 25 losses. The fixed match predates the
zero-initialized correction layer. Desktop clocks, different opponents
and the timing of study can all affect results.
