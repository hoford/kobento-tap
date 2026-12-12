\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: div0 1 0 / ;
: mod0 1 0 mod ;
: addr 99999999 @ ;
: neg-addr -4 @ ;
: under drop ;
: rstack r> ;
: rfetch r@ ;
: badxt 12345 execute ;
: thr -5 throw ;
: thr0 0 throw 7 ;
: funder fdrop ;
: loopless i ;
: ok 7 ;
: storeout 1 16384 ! ;
: cout 1 16384 c! ;
: pickfar 1 5 pick ;
: main
  ['] div0 catch .n   ['] mod0 catch .n   ['] addr catch .n   ['] neg-addr catch .n
  ['] under catch .n   ['] rstack catch .n   ['] rfetch catch .n   ['] badxt catch .n
  ['] thr catch .n   ['] thr0 catch .n .n   ['] funder catch .n   ['] loopless catch .n
  ['] ok catch .n .n   ['] storeout catch .n   ['] cout catch .n   ['] pickfar catch .n
  depth .n ;
