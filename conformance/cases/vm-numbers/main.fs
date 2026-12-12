\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  1e .f   1.5 .f   -2.5e-3 .f   100e .f   .5 .f   1. .f   1e+ .f   +3 .n   -0 .n   +1.5e2 .f
  0x7fffffff .n   0X10 .n   $ff .n   $DEADBEEF .n   4294967296 .n   99999999999 .n
  1e40 .f   1e-50 .f   3.4028235e38 .f   1.17549435e-38 .f   16777217e0 .f   0.1 .f ;
