\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  2 3 + 4 * .n   7 2 mod .n   -7 2 mod .n   -7 2 / .n   7 -2 / .n
  -7 abs 3 max .n   -7 3 min .n   0x10 $10 + .n   $FFFFFFFF .n   4294967295 .n
  2147483647 1+ .n   -2147483648 -1 / .n   -2147483648 -1 mod .n   -2147483648 negate .n
  1 31 lshift .n   -1 1 rshift .n   1 32 lshift .n   5 -1 lshift .n   -8 2 rshift .n
  6 3 and .n   6 3 or .n   6 3 xor .n   0 invert .n   5 negate .n   -2147483648 abs .n
  3 4 < .n   3 4 > .n   4 4 <= .n   4 4 >= .n   3 4 = .n   3 4 <> .n
  0 0= .n   -1 0< .n   1 0> .n   0 0> .n
  3 1- .n   3 1+ .n   3 cells .n   65536 65536 * .n   100000 100000 * .n ;
