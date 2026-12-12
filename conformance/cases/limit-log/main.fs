\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: more ( -- ) 10 0 do i 100 + .n loop ;
: main 10 0 do i .n loop ['] more 1500 after drop ;
