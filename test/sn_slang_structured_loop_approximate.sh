#!/usr/bin/env bash
# Regression test: a range assignment whose value reads other bits of the same vector
# ("assign v[7:1] = x[0] ? v[6:0] : x;") has no bit-level cycle but is a word-level cycle
# for the structured-assignment lowering. It is rejected by default and by plain -c, and
# imported with -c -x through a combinational loop with a warning.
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

cat > dut.sv <<'EOT'
module top (input logic a, input logic [6:0] x, output logic [7:0] v);
  assign v[0] = a;
  assign v[7:1] = x[0] ? v[6:0] : x;
endmodule
EOT

if "$SN" -V -M top -o strict.sn dut.sv > strict.log 2>&1; then fail "strict mode accepted the structured cycle"; fi
grep -q 'structured-assignment cycle' strict.log || { cat strict.log; fail "strict mode did not report the cycle"; }
if "$SN" -c -V -M top -o plain.sn dut.sv > plain.log 2>&1; then fail "plain -c accepted the structured cycle"; fi
"$SN" -c -x -V -M top -o dut.sn dut.sv > x.log 2>&1 || { cat x.log; fail "-c -x failed"; }
grep -q 'combinational loop' x.log || { cat x.log; fail "missing loop warning"; }
printf '@read -M top dut.sn\n@check\n' > t.abc
"$ABC" -f t.abc > t.log 2>&1 || { cat t.log; fail "abc rejected the SN file"; }
grep -q 'consistent' t.log || { cat t.log; fail "design is not consistent"; }

# -x cuts the self-read into a LOOP pair, which @blast exposes as extra input/output pairs (the loop input
# lp stands for the bits of v being read; the loop output is v). Closing lp = v has the unique fixed point
# given by the explicitly unrolled assignment v[k+1] = x[0] ? v[k] : x[k], because bit k+1 depends only on
# bit k. The cut view must therefore match this reference, in which lp replaces the in-flight bits of v.
{
  echo 'module top (input logic a, input logic [6:0] x, input logic [7:0] lp, output logic [7:0] v, output logic [7:0] lo);'
  echo '  assign v[0] = a;'
  for k in 0 1 2 3 4 5 6; do echo "  assign v[$((k+1))] = x[0] ? lp[$k] : x[$k];"; done
  echo '  assign lo = v;'
  echo 'endmodule'
} > ref.sv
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
grep -q 'Networks are equivalent' cec.log || { cat cec.log; fail "result differs from the unrolled reference"; }

# A truly cyclic bit dependency must stay an error even with -x.
cat > cyc.sv <<'EOT'
module top (output logic [7:0] v);
  assign v[0] = 1'b0;
  assign v[7:1] = ~v[7:1];
endmodule
EOT
if "$SN" -c -x -V -M top -o cyc.sn cyc.sv > cyc.log 2>&1; then fail "-c -x accepted a bit-level cycle"; fi
cat > rot.sv <<'EOT'
module top (input logic a, output logic [7:0] v);
  assign v[0] = a;
  assign v[7:1] = {v[1], v[7:2]};
endmodule
EOT
if "$SN" -c -x -V -M top -o rot.sn rot.sv > rot.log 2>&1; then fail "-c -x accepted a rotating cycle"; fi

echo "PASS"
