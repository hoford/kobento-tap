\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  1 2 3 rot .n .n .n   1 2 3 -rot .n .n .n   1 2 nip .n   1 2 tuck .n .n .n
  10 20 30 2 pick .n drop drop drop   5 6 2dup .n .n .n .n   7 8 2drop depth .n
  0 ?dup .n   9 ?dup .n .n   11 >r r@ .n r> .n   depth .n
  1 2 3 depth .n drop drop drop ;
