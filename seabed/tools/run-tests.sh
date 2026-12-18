#!/bin/bash
# Seabed: the test runner both products share. A product's tools/run-tests
# sets the names below, lists its checks with `add`, defines
# product_build (how to build its .cpp harnesses), then sources this.
#
#   PRODUCT  swell        NAME  Swell        PEER  the other product's directory name
#   R        the product directory           (tools/ is the working directory)
#
# The two runners had drifted (audit, 2026-12-18): Swell's had a timeout per
# check and caught a stale binary left by a failed build; Shoal's had neither,
# and neither linked libm, so the harnesses failed to build on Linux.
#
# Environment, all optional:
#   HARNESS_BUNDLE   the plugin binary to test (default: the one install.sh put
#                    in ~/Library)
#   HARNESS_PEER_BUNDLE  the other product's binary, for crossparams (default:
#                    the installed one; none there, that check is skipped)
#   HARNESS_ARCH     build the C harnesses for this architecture and run them
#                    under it, e.g. x86_64 under Rosetta on Apple silicon
#   HARNESS_ONLY     run only these checks (space-separated); audits skipped
#   HARNESS_NO_AUDITS=1  skip the audits (CI's Intel run: they are the same
#                    on both architectures, and some need Chrome)
#   HARNESS_SKIP     skip these checks
#   HARNESS_TIMEOUT  seconds per check (default 60; fuzz gets ten times that)

: "${PRODUCT:?}"; : "${NAME:?}"; : "${R:?}"
SEABED="$R/../seabed"
INC="$SEABED/vendor/clap/include"
B="${HARNESS_BUNDLE:-$HOME/Library/Audio/Plug-Ins/CLAP/$NAME.clap/Contents/MacOS/$NAME}"
PEERNAME="$(printf %s "${PEER:0:1}" | tr a-z A-Z)${PEER:1}"
PB="${HARNESS_PEER_BUNDLE:-$HOME/Library/Audio/Plug-Ins/CLAP/$PEERNAME.clap/Contents/MacOS/$PEERNAME}"
LIBS=""; [ "$(uname)" = Darwin ] || LIBS="-lm -ldl"
ARCHF=""; RUN=""
if [ -n "${HARNESS_ARCH:-}" ]; then ARCHF="-arch $HARNESS_ARCH"; RUN="arch -$HARNESS_ARCH"; fi
TIMEOUT="${HARNESS_TIMEOUT:-60}"
export CXXFLAGS_HARNESS="$ARCHF"

declare -f product_build >/dev/null || product_build(){ return 1; }

wanted(){
  local t=$1
  if [ -n "${HARNESS_ONLY:-}" ]; then [[ " $HARNESS_ONLY " == *" $t "* ]] || return 1; fi
  [[ " ${HARNESS_SKIP:-} " == *" $t "* ]] && return 1
  return 0
}

# ---- the audits: what the interface promises, and what the format expects.
# They run first because they are the cheap ones, and because a UI that has
# drifted from the other product is worth knowing before anything else.
AUDIT=0
if [ -z "${HARNESS_ONLY:-}" ] && [ -z "${HARNESS_NO_AUDITS:-}" ]; then
  python3 "$SEABED/tools/ui_audit.py" "$R" --peer "$R/../$PEER" || AUDIT=1
  python3 "$SEABED/tools/terms.py" "$R" || AUDIT=1   # the words in seabed/TERMS.md
  "$SEABED/tools/parity" || AUDIT=1
  # Randomize's walk: repeatable, in range, never two near-identical presses.
  if command -v node >/dev/null 2>&1; then
    if node "$SEABED/tools/randomize.js" > out.randomize 2>&1; then
      echo "  OK    Randomize: repeatable, in range, every knob moves, evenly spread"
    else echo "  FAIL  Randomize's walk (see out.randomize)"; AUDIT=1; fi
  fi
  # The shared queue every count control uses: nested, even, downbeat-safe.
  if c++ -std=c++17 -O1 -o queue "$SEABED/tools/queue.cpp" -I"$SEABED/include" 2>/dev/null; then
    ./queue > out.queue
    if [ $? = 0 ]; then echo "  OK    the shared queue: nested, even, downbeat-safe for 2..32 hits"
    else cat out.queue; AUDIT=1; fi
  else echo "  FAIL  the shared queue check did not build"; AUDIT=1; fi
  # Every note on its grid line, at five window sizes, 1x and 2x (headless Chrome).
  python3 "$SEABED/tools/align.py" "$R" || AUDIT=1
  # A control both products have (Rate, Hits, Swing...) works the same in both.
  if [ ! -e "$PB" ]; then echo "  SKIPPED  both products alike: no $PEERNAME at $PB"
  elif cc $ARCHF -o paramdump "$SEABED/tools/paramdump.c" -I"$INC" $LIBS 2>out.paramdump; then
    python3 "$SEABED/tools/crossparams.py" ./paramdump "$B" "$PB" || AUDIT=1
  else echo "  FAIL  the parameter dump did not build (see out.paramdump)"; AUDIT=1; fi
  if cc -o clap_audit clap_audit.c -I. -I"$INC" $LIBS 2>/dev/null; then ./clap_audit "$B" || AUDIT=1
  else echo "  FAIL  the CLAP audit did not build"; AUDIT=1; fi
  echo
fi

printf "%-8s %-52s %s\n" "TEST" "WHAT IT CHECKS" "RESULT"
printf '%.0s-' {1..76}; echo
pass=0; fail=0; failed=""
result(){   # name desc outcome
  printf "%-8s %-52s %s\n" "$1" "$2" "$3"
  if [ "$3" = pass ]; then pass=$((pass+1)); else fail=$((fail+1)); failed="$failed $1"; fi
}
for i in "${!NAMES[@]}"; do
  t="${NAMES[$i]}"; d="${DESCS[$i]}"
  wanted "$t" || continue
  # Which source this check is built from, so a failed compile can be told
  # apart from a stale binary left over from the last run.
  src="$t.c"; [ -f "$t.cpp" ] && src="$t.cpp"; [ -f "$t.py" ] && src="$t.py"
  if [ -f "$t.py" ]; then
    ( python3 "$t.py" >"out.$t" 2>&1; echo $? >"rc.$t" )
    rc=$(cat "rc.$t"); [ "$rc" = 0 ] && result "$t" "$d" pass || result "$t" "$d" "FAIL ($rc)"
    continue
  fi
  rm -f "$t"
  if [ -f "$t.cpp" ]; then
    product_build "$t" || c++ -std=c++17 -O1 $ARCHF -o "$t" "$t.cpp" -I"$R/include" \
        -I"$SEABED/include" -I"$INC" $LIBS 2>"out.$t"
  elif [ -f "$t.c" ]; then
    cc $ARCHF -o "$t" "$t.c" -I"$INC" -I"$SEABED/include" $LIBS 2>"out.$t"
  else
    # Silently skipping a missing harness once let the suite report "0 passed,
    # 0 failed" and look like a clean run. Say so instead.
    result "$t" "$d" MISSING; continue
  fi
  if [ ! -x "$t" ] || [ ! "$t" -nt "$src" ]; then result "$t" "$d" "BUILD FAIL"; continue; fi
  limit=$TIMEOUT; [ "$t" = fuzz ] && limit=$((TIMEOUT * 10))
  rm -f "rc.$t"
  ( $RUN ./"$t" "$B" >"out.$t" 2>&1; echo $? >"rc.$t" ) & Q=$!
  for n in $(seq 1 "$limit"); do kill -0 $Q 2>/dev/null || break; sleep 1; done
  if kill -0 $Q 2>/dev/null; then pkill -9 -P $Q 2>/dev/null; kill -9 $Q 2>/dev/null; fi
  wait $Q 2>/dev/null
  rc=$(cat "rc.$t" 2>/dev/null || echo TIMEOUT)
  [ "$rc" = 0 ] && result "$t" "$d" pass || result "$t" "$d" "FAIL ($rc)"
done
# What a failed check said, so CI's log shows why and not just that.
for t in $failed; do [ -f "out.$t" ] && { echo; echo "== $t"; grep -v "^  ok " "out.$t" | head -40; }; done
printf '%.0s-' {1..76}; echo
echo "$pass passed, $fail failed${failed:+ :$failed}"
# Non-zero on any failure, audits included, so CI can tell.
[ "$fail" -eq 0 ] && [ "$AUDIT" -eq 0 ]
