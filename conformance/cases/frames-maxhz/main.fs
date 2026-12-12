\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
variable k
: emit ( -- ) k @ 1+ dup k ! #n n>field commit ;
: main emit ['] emit 50 every drop ;
