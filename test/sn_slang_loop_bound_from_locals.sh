#!/usr/bin/env bash
# Regression test: a for-loop whose bound is a procedural local computed by earlier loops
# (here "length", counted by a previous halving stage) used to fail with
# "procedural for-loop condition has no supported bound". The result is compared with a
# hand-written reference by combinational equivalence checking.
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

cat > dut.sv <<'SV'
module top (input logic [7:0] d, output logic [3:0] cnt);
  int length, new_length;
  logic [3:0] stage [0:1][0:7];
  always_comb begin
    new_length = 0;
    for (int y = 0; y < 2; y++)
      for (int z = 0; z < 8; z++)
        stage[y][z] = '0;
    for (int pos = 1; pos <= 8; pos = pos + 2) begin
      stage[0][new_length] = {3'b0, d[pos-1]} + {3'b0, d[pos]};
      new_length++;
    end
    length = new_length;
    new_length = 0;
    for (int pos = 1; pos <= length; pos = pos + 2) begin
      if (pos == length) stage[1][new_length] = stage[0][pos-1];
      else               stage[1][new_length] = stage[0][pos-1] + stage[0][pos];
      new_length++;
    end
    cnt = stage[1][0];
  end
endmodule
SV

cat > ref.sv <<'SV'
module top (input logic [7:0] d, output logic [3:0] cnt);
  assign cnt = 4'(d[0]) + 4'(d[1]) + 4'(d[2]) + 4'(d[3]);
endmodule
SV

for v in dut ref; do
    "$SN" -c -V -M top -o "$v.sn" "$v.sv" > "$v.sn.log" 2>&1 || { cat "$v.sn.log"; fail "sn failed on $v.sv"; }
done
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
