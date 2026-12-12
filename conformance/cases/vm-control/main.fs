\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: sign ( n -- s ) dup 0< if drop -1 else 0> if 1 else 0 then then ;
: count-up ( -- ) 0 begin 1+ dup 5 = until .n ;
: while-loop ( -- ) 0 begin dup 3 < while 1+ repeat .n ;
: sum10 ( -- ) 0 10 0 do i + loop .n ;
: down ( -- ) 0 0 10 do i + -2 +loop .n ;
: nested ( -- ) 0 3 0 do 2 0 do i j 10 * + + loop loop .n ;
: first-big ( -- ) 100 0 do i 7 > if i .n unloop exit then loop 999 .n ;
: fact ( n -- n! ) dup 1 > if dup 1- recurse * then ;
: twice ( n xt -- n' ) dup >r execute r> execute ;
: bump ( n -- n+1 ) 1+ ;

: plus-cross ( -- ) 0 -3 3 do i + -1 +loop .n ;
: main
  -5 sign .n  0 sign .n  7 sign .n
  count-up while-loop sum10 down nested first-big
  5 fact .n  12 fact .n
  1 ['] bump twice .n
  plus-cross ;
