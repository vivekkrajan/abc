#!/usr/bin/env bash
# Regression test: -c -x accepts a package or module defined identically in several files, but
# rejects differing definitions of the same name in either file order. Strict mode and plain -c
# reject both. The accepted result is compared with a reference using the constant's value.
#
# Run from the repository root; needs ABC_USE_SLANG=1 binaries (abc and sn).

set -eu

ABC=${ABC:-./abc}
case "$ABC" in /*) ;; *) ABC="$PWD/$ABC" ;; esac
SN=${SN:-$(dirname "$ABC")/sn}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
cd "$TMP"

fail() { echo "FAIL: $1" >&2; exit 1; }

if [ ! -x "$SN" ]; then
    echo "SKIP: sn frontend is not built (use ABC_USE_SLANG=1)"
    exit 0
fi

printf 'package p; localparam logic V = 1; endpackage\n' > p1.sv
printf 'package p; localparam logic V = 1; endpackage\n' > p1b.sv
printf 'package p; localparam logic V = 0; endpackage\n' > p0.sv
cat > top.sv <<'SV'
module top (input logic a, output logic y);
  assign y = a & p::V;
endmodule
SV
cat > ref.sv <<'SV'
module top (input logic a, output logic y);
  assign y = a;
endmodule
SV

if "$SN" -V -M top -o s.sn p1.sv p1b.sv top.sv > s.log 2>&1; then fail "strict mode accepted a duplicate package"; fi
if "$SN" -c -V -M top -o c.sn p1.sv p1b.sv top.sv > c.log 2>&1; then fail "plain -c accepted a duplicate package"; fi

"$SN" -c -x -V -M top -o dut.sn p1.sv p1b.sv top.sv > dut.log 2>&1 || { cat dut.log; fail "-c -x rejected identical duplicates"; }
if "$SN" -c -x -V -M top -o d1.sn p1.sv p0.sv top.sv > d1.log 2>&1; then fail "-c -x accepted differing duplicates (order 1)"; fi
grep -q "defined differently" d1.log || { cat d1.log; fail "missing diagnostic (order 1)"; }
if "$SN" -c -x -V -M top -o d2.sn p0.sv p1.sv top.sv > d2.log 2>&1; then fail "-c -x accepted differing duplicates (order 2)"; fi

"$SN" -V -M top -o ref.sn ref.sv > ref.log 2>&1 || { cat ref.log; fail "sn failed on ref.sv"; }
cat > cec.abc <<'ABCSCRIPT'
@read -M top dut.sn
@blast -f
&w dut.aig
@read -M top ref.sn
@blast -f
&w ref.aig
&r dut.aig
&cec ref.aig
ABCSCRIPT
"$ABC" -f cec.abc > cec.log 2>&1 || { cat cec.log; fail "abc failed on the equivalence check"; }
grep -q 'Networks are equivalent' cec.log || { cat cec.log; fail "result differs from the reference"; }
echo "PASS"
